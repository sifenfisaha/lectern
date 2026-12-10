// SPDX-License-Identifier: GPL-3.0-or-later
// One plugin's sandboxed Lua state. Private to the plugins module.
#pragma once

#include "plugins/host.h"

#include <QHash>

#include <chrono>
#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <optional>

struct lua_State;

namespace lectern::plugins {

/// Why a script failed: `message` is one line for PluginInfo::error, `detail` adds the Lua
/// traceback for the log.
struct Failure {
    QString message;
    QString detail;
    Stop stop = Stop::Error;
};

/// The most bytes of keys and values, as UTF-8, and the most keys, that one plugin may keep in
/// storage. Storage is meant for settings and small state, and every change rewrites the whole
/// state file on the interface thread: a plugin at both limits takes up to 20 ms to save.
constexpr qsizetype kStorageLimit = qsizetype{1} << 20;
constexpr qsizetype kStorageKeyLimit = 10'000;

/// What a plugin may hand to the app, in UTF-8 bytes unless it is a count. The app draws most of
/// it, and drawing has no time limit: a 4 MiB log line took the app past 3 GB.
///
/// What plugin.lua declares is checked when it loads, and a field over its limit fails the load.
/// Text for the reader's eyes is cut at kShownLimit, because a long notice is no reason to stop
/// a plugin. Text the reader keeps fails the call over kDataLimit, because cutting it would copy
/// or save something the plugin did not make.
constexpr qsizetype kSourceLimit = qsizetype{1} << 20;    ///< plugin.lua itself.
constexpr int kCommandLimit = 100;
constexpr int kHandlerLimit = 32;
constexpr std::size_t kNameLimit = 200;                   ///< Every declared string but the description.
constexpr std::size_t kDescriptionLimit = 2000;
constexpr std::size_t kShownLimit = 4096;                 ///< A notice, a log line, an error message, a panel's title.
constexpr std::size_t kDataLimit = std::size_t{16} << 20; ///< A panel's text, the clipboard, a saved file.
constexpr std::size_t kFileNameLimit = 255;

/// What a script reaches outside its own state besides HostApi.
struct Services {
    HostApi *api = nullptr;
    std::function<void(const QString &message)> log;
    std::function<std::optional<QString>(const QString &key)> value;
    /// Stores or, with nullopt, removes a value. Returns false, and changes nothing, when the
    /// plugin's storage would pass kStorageLimit.
    std::function<bool(const QString &key, const std::optional<QString> &value)> setValue;
};

class Script {
public:
    struct Command {
        QString id;
        QString title;
        QString shortcut;
    };
    /// The table plugin.lua returned, after its types were checked.
    struct Manifest {
        QString name;
        QString version;
        QString description;
        QString author;
        QVector<Command> commands;
    };

    /// Runs `source` in a fresh sandbox and reads the table it returns. `id` names the chunk in
    /// error messages ("<id>/plugin.lua:3: ...").
    static std::expected<std::unique_ptr<Script>, Failure> load(const QString &id, const QByteArray &source,
                                                               Services services);
    ~Script();
    Q_DISABLE_COPY_MOVE(Script)

    const Manifest &manifest() const { return m_manifest; }
    /// Runs the command at `index` in manifest().commands.
    std::expected<void, Failure> run(qsizetype index);
    /// Calls the handler for `event` with the payload as a table. Does nothing without a handler.
    std::expected<void, Failure> handle(const QString &event, const QVariantMap &payload);

private:
    struct Lua; // The lua_CFunctions, defined in script.cpp.

    explicit Script(Services services);
    std::expected<void, Failure> call(int nargs, int nresults);
    Failure takeError(int status);

    Services m_services;
    Manifest m_manifest;
    QVector<int> m_runRefs;            // Registry references, parallel to m_manifest.commands.
    QHash<QString, int> m_handlerRefs; // Event name to registry reference.

    // Limits of the call in progress, checked by the allocator and the instruction hook.
    std::size_t m_memoryUsed = 0;
    std::int64_t m_instructions = 0;
    std::chrono::steady_clock::time_point m_deadline;
    bool m_overrun = false;

    // Data on its way into Lua. It lives here rather than on the C stack, so no C++ object is
    // alive in a frame that a Lua error longjmps over.
    QByteArray m_scratch;
    QVector<MarkedText> m_marks;

    lua_State *m_lua = nullptr;
};

} // namespace lectern::plugins
