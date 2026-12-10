// SPDX-License-Identifier: GPL-3.0-or-later
#include "plugins/host.h"

#include "plugins/script_p.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>

#include <algorithm>
#include <vector>

namespace lectern::plugins {
namespace {

/// What survives a restart.
struct SavedState {
    QSet<QString> disabled;
    QHash<QString, QHash<QString, QString>> storage; // Plugin id to key to value.
};

// A missing or corrupt file, or a malformed part of one, reads as empty: losing a preference is
// better than a reader that will not start.
SavedState readState(const QString &path)
{
    SavedState state;
    QFile file(path);
    if (path.isEmpty() || !file.open(QIODevice::ReadOnly))
        return state;
    const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
    for (const QJsonValue &id : root.value(QLatin1StringView("disabled")).toArray()) {
        if (id.isString())
            state.disabled.insert(id.toString());
    }
    const QJsonObject storage = root.value(QLatin1StringView("storage")).toObject();
    for (auto plugin = storage.constBegin(); plugin != storage.constEnd(); ++plugin) {
        const QJsonObject values = plugin.value().toObject();
        for (auto value = values.constBegin(); value != values.constEnd(); ++value) {
            if (value.value().isString())
                state.storage[plugin.key()].insert(value.key(), value.value().toString());
        }
    }
    return state;
}

std::expected<void, QString> writeState(const QString &path, const SavedState &state)
{
    QStringList disabled(state.disabled.cbegin(), state.disabled.cend());
    disabled.sort();
    QJsonObject storage;
    for (auto plugin = state.storage.cbegin(); plugin != state.storage.cend(); ++plugin) {
        // QJsonObject keeps its keys sorted. Inserted in order, each key goes at the end instead
        // of moving the ones after it: 100,000 keys took 4 s in hash order.
        QStringList keys = plugin->keys();
        keys.sort();
        QJsonObject values;
        for (const QString &key : std::as_const(keys))
            values.insert(key, plugin->value(key));
        storage.insert(plugin.key(), values);
    }
    const QJsonObject root{{QStringLiteral("disabled"), QJsonArray::fromStringList(disabled)},
                           {QStringLiteral("storage"), storage}};

    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(QJsonDocument(root).toJson()) < 0 || !file.commit())
        return std::unexpected(file.errorString());
    return {};
}

struct Plugin {
    PluginInfo info;                // `enabled` is filled in by Host::plugins().
    std::unique_ptr<Script> script; // Null when the plugin failed to load or was stopped.
};

} // namespace

struct Host::Impl {
    Host *q;
    HostApi *api;
    QString stateFile;
    SavedState state;
    std::vector<Plugin> plugins;
    QList<std::function<void()>> pending;
    bool busy = false;

    bool active(const Plugin &plugin) const { return plugin.script && !state.disabled.contains(plugin.info.id); }

    void changed()
    {
        emit q->pluginsChanged();
        emit q->commandsChanged();
    }

    // A HostApi call can make the app call back synchronously: go_to_page makes it emit
    // page_changed. Running that at once would nest Lua calls, and a nested failure would close
    // the lua_State its caller still runs on. So a request made during another one waits for it.
    void submit(std::function<void()> request)
    {
        pending.append(std::move(request));
        if (busy)
            return;
        busy = true;
        while (!pending.isEmpty())
            pending.takeFirst()();
        busy = false;
    }

    void save()
    {
        if (stateFile.isEmpty())
            return;
        if (const auto saved = writeState(stateFile, state); !saved)
            emit q->logged({}, QStringLiteral("Cannot save plugin state to %1: %2").arg(stateFile, saved.error()));
    }

    /// Bytes of a plugin's stored keys and values as UTF-8, leaving out the entry under `except`.
    qsizetype storedBytes(const QString &id, const QString &except) const
    {
        qsizetype bytes = 0;
        const QHash<QString, QString> values = state.storage.value(id);
        for (auto it = values.cbegin(); it != values.cend(); ++it) {
            if (it.key() != except)
                bytes += it.key().toUtf8().size() + it.value().toUtf8().size();
        }
        return bytes;
    }

    Services services(const QString &id)
    {
        return {
            .api = api,
            .log = [this, id](const QString &message) { emit q->logged(id, message); },
            .value = [this, id](const QString &key) -> std::optional<QString> {
                const auto values = state.storage.constFind(id);
                if (values == state.storage.cend() || !values->contains(key))
                    return std::nullopt;
                return values->value(key);
            },
            .setValue =
                [this, id](const QString &key, const std::optional<QString> &value) {
                    if (value) {
                        const QHash<QString, QString> stored = state.storage.value(id);
                        if (!stored.contains(key) && stored.size() >= kStorageKeyLimit)
                            return false;
                        if (storedBytes(id, key) + key.toUtf8().size() + value->toUtf8().size() > kStorageLimit)
                            return false;
                        state.storage[id].insert(key, *value);
                    } else if (auto values = state.storage.find(id); values != state.storage.end()) {
                        values->remove(key);
                        if (values->isEmpty())
                            state.storage.erase(values);
                    }
                    save();
                    return true;
                },
        };
    }

    Plugin open(const QString &id, const QString &folder)
    {
        Plugin plugin{.info = {.id = id, .name = id, .directory = folder}};
        QFile file(folder + QStringLiteral("/plugin.lua"));
        QString unreadable;
        if (!file.open(QIODevice::ReadOnly))
            unreadable = QStringLiteral("Cannot read plugin.lua: %1").arg(file.errorString());
        else if (file.size() > kSourceLimit) // Before reading: the file can be any size.
            unreadable = QStringLiteral("plugin.lua is larger than %1 MiB").arg(kSourceLimit >> 20);
        if (!unreadable.isEmpty()) {
            plugin.info.error = unreadable;
            plugin.info.stop = Stop::Error;
            emit q->logged(id, plugin.info.error);
            return plugin;
        }
        auto script = Script::load(id, file.readAll(), services(id));
        if (!script) {
            plugin.info.error = script.error().message;
            plugin.info.stop = script.error().stop;
            emit q->logged(id, script.error().detail);
            return plugin;
        }
        const Script::Manifest &manifest = (*script)->manifest();
        if (!manifest.name.isEmpty())
            plugin.info.name = manifest.name;
        plugin.info.version = manifest.version;
        plugin.info.description = manifest.description;
        plugin.info.author = manifest.author;
        plugin.script = std::move(*script);
        return plugin;
    }

    void load(const QStringList &directories)
    {
        plugins.clear();
        for (const QString &directory : directories) {
            const QDir dir(directory);
            for (const QString &id : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
                const QString folder = dir.absoluteFilePath(id);
                if (!QFileInfo(folder + QStringLiteral("/plugin.lua")).isFile())
                    continue;
                const auto same = std::ranges::find(plugins, id, [](const Plugin &p) { return p.info.id; });
                if (same != plugins.end()) {
                    emit q->logged(id, QStringLiteral("Skipped %1: the plugin in %2 has the same name")
                                           .arg(folder, same->info.directory));
                    continue;
                }
                plugins.push_back(open(id, folder));
            }
        }
        changed();
    }

    // Any failure stops the plugin. Its state is closed, so nothing it left half done runs again.
    void settle(Plugin &plugin, const std::expected<void, Failure> &result)
    {
        if (result)
            return;
        plugin.script.reset();
        plugin.info.error = result.error().message;
        plugin.info.stop = result.error().stop;
        emit q->logged(plugin.info.id, result.error().detail);
        changed();
    }

    void run(const QString &commandId)
    {
        for (Plugin &plugin : plugins) {
            if (!active(plugin))
                continue;
            const QVector<Script::Command> &commands = plugin.script->manifest().commands;
            for (qsizetype i = 0; i < commands.size(); ++i) {
                if (commandId == plugin.info.id + u'.' + commands.at(i).id) {
                    settle(plugin, plugin.script->run(i));
                    return;
                }
            }
        }
        emit q->logged({}, QStringLiteral("No command named %1").arg(commandId));
    }

    void emitEvent(const QString &name, const QVariantMap &payload)
    {
        for (Plugin &plugin : plugins) {
            if (active(plugin))
                settle(plugin, plugin.script->handle(name, payload));
        }
    }
};

Host::Host(HostApi *api, const QString &stateFile, QObject *parent)
    : QObject(parent)
    , d(new Impl{.q = this, .api = api, .stateFile = stateFile, .state = readState(stateFile)})
{
}

Host::~Host() = default;

void Host::load(const QStringList &directories)
{
    d->submit([this, directories] { d->load(directories); });
}

QVector<PluginInfo> Host::plugins() const
{
    QVector<PluginInfo> infos;
    infos.reserve(qsizetype(d->plugins.size()));
    for (const Plugin &plugin : d->plugins) {
        PluginInfo info = plugin.info;
        info.enabled = !d->state.disabled.contains(info.id);
        infos.append(info);
    }
    return infos;
}

void Host::setEnabled(const QString &pluginId, bool enabled)
{
    if (enabled == !d->state.disabled.contains(pluginId))
        return;
    if (enabled)
        d->state.disabled.remove(pluginId);
    else
        d->state.disabled.insert(pluginId);
    d->save();
    d->changed();
}

QVector<Command> Host::commands() const
{
    QVector<Command> commands;
    for (const Plugin &plugin : d->plugins) {
        if (!d->active(plugin))
            continue;
        for (const Script::Command &command : plugin.script->manifest().commands)
            commands.append({plugin.info.id + u'.' + command.id, plugin.info.id, command.title, command.shortcut});
    }
    return commands;
}

void Host::run(const QString &commandId)
{
    d->submit([this, commandId] { d->run(commandId); });
}

void Host::emitEvent(const QString &name, const QVariantMap &payload)
{
    d->submit([this, name, payload] { d->emitEvent(name, payload); });
}

} // namespace lectern::plugins
