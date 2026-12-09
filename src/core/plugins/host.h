// SPDX-License-Identifier: GPL-3.0-or-later
// Plugins: Lua scripts that add commands and react to what happens in the reader.
//
// A plugin is a folder with a plugin.lua that returns a table:
//
//     return {
//       name = "Word count", version = "1.0", description = "Counts the words on a page",
//       commands = {
//         { id = "count", title = "Count words on this page", shortcut = "Ctrl+Alt+W",
//           run = function() lectern.notify(#lectern.page_text(lectern.current_page()) .. " characters") end },
//       },
//       on = { page_changed = function(event) end },
//     }
//
// Scripts run sandboxed: no file, process or network access except through `lectern`, and a
// script that runs too long is stopped. Pages are numbered from 1 in Lua.
//
// The `lectern` table offers:
//     document_path(), document_title(), page_count(), current_page(), page_text(n),
//     selection(), annotations()  -> list of { kind, page, text, quote, color }
//     go_to_page(n), notify(text), set_clipboard(text), show_panel(title, text),
//     save_text(suggested_name, text), log(text),
//     storage.get(key), storage.set(key, value)   -- strings kept per plugin between runs
#pragma once

#include "base/types.h"

#include <QObject>
#include <QVariantMap>

#include <memory>

namespace lectern::plugins {

/// An annotation as plugins see it.
struct MarkedText {
    Annotation annotation;
    QString quote;
};

/// What plugins may ask of the application. The app implements it; tests use a fake.
class HostApi {
public:
    virtual ~HostApi() = default;

    virtual QString documentPath() const = 0; ///< Empty when no document is open.
    virtual QString documentTitle() const = 0;
    virtual int pageCount() const = 0;
    virtual PageIndex currentPage() const = 0;
    virtual QString pageText(PageIndex page) const = 0;
    virtual QString selectedText() const = 0;
    virtual QVector<MarkedText> annotations() const = 0;

    virtual void goToPage(PageIndex page) = 0;
    virtual void notify(const QString &message) = 0;
    virtual void setClipboard(const QString &text) = 0;
    /// Shows text in a side panel. The text may use Markdown.
    virtual void showPanel(const QString &title, const QString &text) = 0;
    /// Lets the user save `text` to a file of their choice.
    virtual void saveText(const QString &suggestedName, const QString &text) = 0;
};

/// Why a plugin is not running. The app gives each kind its own message and advice.
enum class Stop {
    None,        ///< Healthy, or switched off by the reader.
    Error,       ///< Its script could not be loaded or raised an error.
    RanTooLong,  ///< It ran past the time or instruction limit.
    OutOfMemory, ///< It asked for more memory than a plugin may use.
};

struct PluginInfo {
    QString id; ///< The folder name.
    QString name;
    QString version;
    QString description;
    QString author;
    QString directory;
    bool enabled = true;
    QString error; ///< Why the plugin failed to load or was stopped. Empty when healthy.
    Stop stop = Stop::None; ///< The kind of failure `error` describes.
};

struct Command {
    QString id; ///< "<plugin id>.<command id>".
    QString pluginId;
    QString title;
    QString shortcut;
};

/// Calls that arrive while a script runs (from a HostApi method that makes the app emit an event,
/// for example) wait until the script returns, then run in order.
class Host : public QObject {
    Q_OBJECT

public:
    /// `api` must outlive the host. `stateFile` stores which plugins are disabled and each
    /// plugin's storage; an empty path keeps that in memory only.
    explicit Host(HostApi *api, const QString &stateFile = {}, QObject *parent = nullptr);
    ~Host() override;

    /// Loads every plugin folder found in `directories`, replacing what was loaded before.
    void load(const QStringList &directories);
    QVector<PluginInfo> plugins() const;
    void setEnabled(const QString &pluginId, bool enabled);

    /// The commands of the enabled, healthy plugins.
    QVector<Command> commands() const;
    /// Runs a command. An error in the script is reported through logged() and the plugin's
    /// `error`, never thrown.
    void run(const QString &commandId);

    /// Tells the plugins that something happened. Events: "document_opened", "document_closed",
    /// "page_changed", "selection_changed", "annotation_added". The payload becomes the Lua
    /// table passed to the handler; a "page" entry is converted to Lua's 1-based numbering.
    void emitEvent(const QString &name, const QVariantMap &payload = {});

signals:
    void pluginsChanged();
    void commandsChanged();
    void logged(const QString &pluginId, const QString &message);

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};

} // namespace lectern::plugins
