// SPDX-License-Identifier: GPL-3.0-or-later
#include "plugins/script_p.h"

#include "plugins/guarded_p.h"

#include <lua.hpp>

#include <array>
#include <cmath>
#include <cstdlib>

#ifdef Q_OS_LINUX
#include <cerrno>
#include <csignal>
#include <ctime>
#include <sys/syscall.h>
#include <unistd.h>
#endif

// Lua reports errors with longjmp, which skips C++ destructors. Every lua_CFunction here follows
// one rule: no object with a destructor is alive in its frame when it calls something that can
// raise (luaL_check*, lua_push*, lua_set*, luaL_error). Text reaches Lua through stash() and
// pushStash() for that reason. Code outside a lua_CFunction calls only API functions that cannot
// raise, and runs everything else through lua_pcall.

namespace lectern::plugins {
namespace {

using Clock = std::chrono::steady_clock;

constexpr std::size_t kMemoryLimit = std::size_t{64} << 20;
// Instructions between two checks of the limits.
constexpr int kHookInterval = 1000;
// About 0.3 s of plain Lua on a busy desktop. Commands that answer a click use a tiny part.
constexpr std::int64_t kInstructionBudget = 100'000'000;
// Catches what the count misses: calls are costlier than loop steps, and HostApi calls run
// outside Lua. Well under a second, so a stopped script never freezes the reader for that long.
constexpr auto kTimeLimit = std::chrono::milliseconds(500);
// os.date runs strftime once per conversion and cannot be stopped. A format this long costs at
// most about 0.1 ms; real formats are a few dozen bytes.
constexpr int kDateFormatLimit = 1024;

constexpr std::array<const char *, 6> kKindNames = {"highlight", "underline", "strikeout",
                                                     "squiggly",  "ink",       "note"};
static_assert(kKindNames.size() == std::size_t(AnnotationKind::Note) + 1);

constexpr char kRanTooLong[] = "stopped because it ran too long";

/// A string argument. Trivially destructible, so it may be held while Lua raises.
struct Text {
    const char *data = nullptr;
    std::size_t size = 0;

    QString toQString() const { return QString::fromUtf8(data, qsizetype(size)); }
};

} // namespace

struct Script::Lua {
    static Script &self(lua_State *L) { return **static_cast<Script **>(lua_getextraspace(L)); }
    static HostApi &api(lua_State *L) { return *self(L).m_services.api; }

    static void *allocate(void *ud, void *block, std::size_t oldSize, std::size_t newSize)
    {
        auto &script = *static_cast<Script *>(ud);
        const std::size_t old = block ? oldSize : 0; // Without a block, oldSize names a type.
        if (newSize == 0) {
            std::free(block);
            script.m_memoryUsed -= old;
            return nullptr;
        }
        if (newSize > old && script.m_memoryUsed - old + newSize > kMemoryLimit)
            return nullptr;
        void *resized = std::realloc(block, newSize);
        if (resized)
            script.m_memoryUsed = script.m_memoryUsed - old + newSize;
        return resized;
    }

#ifdef Q_OS_LINUX
    // The hook sees the clock between instructions and at calls only, and one instruction can
    // run as long as a slow library call: comparing two long strings, or hashing one as a table
    // key. A thousand of those fit between two counts, which held the window for 17 s. So a
    // timer signals the thread at the deadline, and the handler has Lua run the hook before its
    // next instruction. The stock interpreter stops on Ctrl-C the same way: lua_sethook is the
    // one call Lua allows in a signal handler.
    //
    // A script has one Lua thread, so the handler knows which one runs. That is why plugins get
    // no coroutines: each would be a thread with hooks of its own.
    static inline thread_local Script *t_timed = nullptr;

    static void deadlinePassed(int)
    {
        const int error = errno;
        // A signal left over from an earlier call finds no script, or one still within its time.
        if (Script *script = t_timed; script && Clock::now() >= script->m_deadline)
            lua_sethook(script->m_lua, hook, LUA_MASKCOUNT, 1);
        errno = error;
    }

    /// The signal the timers send, or -1 when something else in the program already uses it.
    static int deadlineSignal()
    {
        static const int claimed = [] {
            const int signal = SIGRTMIN + 6;
            struct sigaction current {};
            if (signal > SIGRTMAX || sigaction(signal, nullptr, &current) != 0 || current.sa_handler != SIG_DFL)
                return -1;
            struct sigaction action {};
            action.sa_handler = deadlinePassed;
            action.sa_flags = SA_RESTART;
            sigemptyset(&action.sa_mask);
            return sigaction(signal, &action, nullptr) == 0 ? signal : -1;
        }();
        return claimed;
    }

    /// A timer that signals the thread it was made on. Without one, the hooks alone keep time.
    struct Timer {
        timer_t id {};
        bool made = false;

        Timer()
        {
            const int signal = deadlineSignal();
            if (signal < 0)
                return;
            sigevent event {};
            event.sigev_notify = SIGEV_THREAD_ID;
            event.sigev_signo = signal;
#ifdef sigev_notify_thread_id
            event.sigev_notify_thread_id = pid_t(syscall(SYS_gettid));
#else
            event._sigev_un._tid = pid_t(syscall(SYS_gettid));
#endif
            made = timer_create(CLOCK_MONOTONIC, &event, &id) == 0;
        }
        ~Timer()
        {
            if (made)
                timer_delete(id);
        }
        Q_DISABLE_COPY_MOVE(Timer)

        /// Fires once, `after` from now. Zero cancels.
        void set(std::chrono::nanoseconds after) const
        {
            if (!made)
                return;
            itimerspec spec {};
            spec.it_value.tv_sec = time_t(after.count() / 1'000'000'000);
            spec.it_value.tv_nsec = long(after.count() % 1'000'000'000);
            timer_settime(id, 0, &spec, nullptr);
        }
    };

    static const Timer &timer()
    {
        static thread_local const Timer timer;
        return timer;
    }

    static void startTimer(Script *script)
    {
        t_timed = script;
        timer().set(kTimeLimit);
    }

    static void stopTimer()
    {
        t_timed = nullptr;
        timer().set(std::chrono::nanoseconds(0));
    }
#else
    static void startTimer(Script *) {}
    static void stopTimer() {}
#endif

    /// Runs every kHookInterval instructions and at every function call. One instruction can call
    /// a library function that runs for milliseconds, so a loop could make hundreds of such calls
    /// between two counts.
    static void hook(lua_State *L, lua_Debug *ar)
    {
        Script &script = self(L);
        if (ar->event == LUA_HOOKCOUNT) {
            script.m_instructions += kHookInterval;
            if (script.m_instructions <= kInstructionBudget && Clock::now() <= script.m_deadline)
                return;
            stop(L, 0);
        }
        if (Clock::now() <= script.m_deadline)
            return;
        // Only at calls made by Lua code, and not of the message handler. Lua itself calls the
        // handler, and __close metamethods while an error unwinds the stack: an error raised
        // there would replace the one being reported. The guarded library functions check the
        // clock between the calls they make.
        lua_Debug caller;
        if (!lua_getstack(L, 1, &caller) || !lua_getinfo(L, "S", &caller) || caller.what[0] == 'C')
            return;
        lua_getinfo(L, "f", ar);
        const bool handler = lua_tocfunction(L, -1) == traceback;
        lua_pop(L, 1);
        if (!handler)
            stop(L, 1);
    }

    /// The guarded library functions call this every few thousand steps, so one slow call is
    /// stopped like a slow loop.
    static int checkpoint(lua_State *L)
    {
        if (Clock::now() > self(L).m_deadline)
            stop(L, 1);
        return 0;
    }

    /// Raises the time-limit error at the line of the first Lua function `level` or more frames up
    /// the stack. Library functions in between, such as a pcall, have no line.
    static void stop(lua_State *L, int level)
    {
        self(L).m_overrun = true;
        // From now on raise on every instruction, so a pcall in the script cannot keep it going.
        lua_sethook(L, hook, LUA_MASKCOUNT, 1);
        lua_Debug frame;
        while (lua_getstack(L, level, &frame) && lua_getinfo(L, "l", &frame) && frame.currentline <= 0)
            ++level;
        luaL_where(L, level);
        lua_pushstring(L, kRanTooLong);
        lua_concat(L, 2);
        lua_error(L);
    }

    static int traceback(lua_State *L)
    {
        const char *message = lua_type(L, 1) == LUA_TSTRING
            ? lua_tostring(L, 1)
            : lua_pushfstring(L, "(error object is a %s value)", luaL_typename(L, 1));
        luaL_traceback(L, L, message, 1);
        return 1;
    }

    // Text goes to Lua in two steps: stash() converts it into the script's scratch buffer, then
    // pushStash() copies it into Lua. The conversion's temporaries are gone before the push,
    // which can raise a memory error.
    static void stash(lua_State *L, const QString &text) { self(L).m_scratch = text.toUtf8(); }

    static int pushStash(lua_State *L)
    {
        const QByteArray &text = self(L).m_scratch;
        lua_pushlstring(L, text.constData(), std::size_t(text.size()));
        return 1;
    }

    /// Absent things (no document, no selection) read as nil rather than "".
    static int pushStashOrNil(lua_State *L)
    {
        if (self(L).m_scratch.isEmpty()) {
            lua_pushnil(L);
            return 1;
        }
        return pushStash(L);
    }

    // The one place where page numbers change base: HostApi counts from 0, Lua from 1.
    static void pushPage(lua_State *L, PageIndex page)
    {
        if (page < 0)
            lua_pushnil(L);
        else
            lua_pushinteger(L, lua_Integer(page) + 1);
    }

    static PageIndex checkPage(lua_State *L, int arg)
    {
        const lua_Integer page = luaL_checkinteger(L, arg);
        const int count = api(L).pageCount();
        if (page < 1 || page > count) {
            luaL_argerror(L, arg,
                          count == 0 ? "no document is open"
                                     : lua_pushfstring(L, "page %I is not between 1 and %d",
                                                         static_cast<LUAI_UACINT>(page), count));
        }
        return PageIndex(page - 1);
    }

    static Text checkText(lua_State *L, int arg)
    {
        Text text;
        text.data = luaL_checklstring(L, arg, &text.size);
        return text;
    }

    // A temporary argument would be alive while the push raises, so only lvalues are accepted.
    static void pushValue(lua_State *L, const QString &text)
    {
        stash(L, text);
        pushStash(L);
    }
    static void pushValue(lua_State *, QString &&) = delete;
    static void pushValue(lua_State *, QVariant &&) = delete;

    static void pushNumber(lua_State *L, double number)
    {
        // QML hands every number over as a double. Whole ones read better as Lua integers.
        if (std::trunc(number) == number && std::fabs(number) < 0x1p53)
            lua_pushinteger(L, lua_Integer(number));
        else
            lua_pushnumber(L, number);
    }

    template <typename List>
    static void pushList(lua_State *L, const List &list)
    {
        luaL_checkstack(L, 3, "event payload nests too deeply");
        lua_createtable(L, int(list.size()), 0);
        for (qsizetype i = 0; i < list.size(); ++i) {
            pushValue(L, list.at(i));
            lua_rawseti(L, -2, lua_Integer(i) + 1);
        }
    }

    // Every "page" entry is a page number, nested ones too (an annotation inside a payload).
    template <typename Map>
    static void pushMap(lua_State *L, const Map &map)
    {
        luaL_checkstack(L, 3, "event payload nests too deeply");
        lua_createtable(L, 0, int(map.size()));
        for (auto it = map.cbegin(); it != map.cend(); ++it) {
            pushValue(L, it.key());
            if (it.key() == QLatin1StringView("page"))
                pushPageValue(L, it.value());
            else
                pushValue(L, it.value());
            lua_rawset(L, -3);
        }
    }

    static void pushPageValue(lua_State *L, const QVariant &value)
    {
        bool ok = false;
        const int page = value.toInt(&ok);
        if (ok)
            pushPage(L, page);
        else
            pushValue(L, value);
    }

    static void pushValue(lua_State *L, const QVariant &value)
    {
        switch (value.typeId()) {
        case QMetaType::UnknownType:
        case QMetaType::Nullptr:
            lua_pushnil(L);
            return;
        case QMetaType::Bool:
            lua_pushboolean(L, value.toBool());
            return;
        case QMetaType::Short:
        case QMetaType::UShort:
        case QMetaType::Int:
        case QMetaType::UInt:
        case QMetaType::Long:
        case QMetaType::ULong:
        case QMetaType::LongLong:
        case QMetaType::ULongLong:
            lua_pushinteger(L, value.toLongLong());
            return;
        case QMetaType::Float:
        case QMetaType::Double:
            pushNumber(L, value.toDouble());
            return;
        case QMetaType::QStringList:
            pushList(L, *static_cast<const QStringList *>(value.constData()));
            return;
        case QMetaType::QVariantList:
            pushList(L, *static_cast<const QVariantList *>(value.constData()));
            return;
        case QMetaType::QVariantMap:
            pushMap(L, *static_cast<const QVariantMap *>(value.constData()));
            return;
        case QMetaType::QVariantHash:
            pushMap(L, *static_cast<const QVariantHash *>(value.constData()));
            return;
        default:
            stash(L, value.toString());
            pushStash(L);
            return;
        }
    }

    static int pushPayload(lua_State *L)
    {
        pushMap(L, *static_cast<const QVariantMap *>(lua_touserdata(L, 1)));
        return 1;
    }

    static int documentPath(lua_State *L)
    {
        stash(L, api(L).documentPath());
        return pushStashOrNil(L);
    }

    static int documentTitle(lua_State *L)
    {
        stash(L, api(L).documentTitle());
        return pushStashOrNil(L);
    }

    static int pageCount(lua_State *L)
    {
        lua_pushinteger(L, api(L).pageCount());
        return 1;
    }

    static int currentPage(lua_State *L)
    {
        pushPage(L, api(L).pageCount() > 0 ? api(L).currentPage() : -1);
        return 1;
    }

    static int pageText(lua_State *L)
    {
        const PageIndex page = checkPage(L, 1);
        stash(L, api(L).pageText(page));
        return pushStash(L);
    }

    static int selection(lua_State *L)
    {
        stash(L, api(L).selectedText());
        return pushStashOrNil(L);
    }

    static int annotations(lua_State *L)
    {
        Script &script = self(L);
        script.m_marks = api(L).annotations();
        lua_createtable(L, int(script.m_marks.size()), 0);
        for (qsizetype i = 0; i < script.m_marks.size(); ++i) {
            const MarkedText &mark = script.m_marks.at(i);
            lua_createtable(L, 0, 5);
            lua_pushstring(L, kKindNames[std::size_t(mark.annotation.kind)]);
            lua_setfield(L, -2, "kind");
            pushPage(L, mark.annotation.page);
            lua_setfield(L, -2, "page");
            pushValue(L, mark.annotation.text);
            lua_setfield(L, -2, "text");
            pushValue(L, mark.quote);
            lua_setfield(L, -2, "quote");
            if (mark.annotation.color.isValid()) {
                stash(L, mark.annotation.color.name(QColor::HexRgb));
                pushStash(L);
                lua_setfield(L, -2, "color");
            }
            lua_rawseti(L, -2, lua_Integer(i) + 1);
        }
        script.m_marks.clear();
        return 1;
    }

    static int goToPage(lua_State *L)
    {
        api(L).goToPage(checkPage(L, 1));
        return 0;
    }

    static int notify(lua_State *L)
    {
        const Text message = checkText(L, 1);
        api(L).notify(message.toQString());
        return 0;
    }

    static int setClipboard(lua_State *L)
    {
        const Text text = checkText(L, 1);
        api(L).setClipboard(text.toQString());
        return 0;
    }

    static int showPanel(lua_State *L)
    {
        const Text title = checkText(L, 1);
        const Text text = checkText(L, 2);
        api(L).showPanel(title.toQString(), text.toQString());
        return 0;
    }

    static int saveText(lua_State *L)
    {
        const Text name = checkText(L, 1);
        const Text text = checkText(L, 2);
        api(L).saveText(name.toQString(), text.toQString());
        return 0;
    }

    /// lectern.log and print: every argument through tostring, separated by tabs.
    static int log(lua_State *L)
    {
        const int count = lua_gettop(L);
        luaL_Buffer buffer;
        luaL_buffinit(L, &buffer);
        for (int i = 1; i <= count; ++i) {
            if (i > 1)
                luaL_addchar(&buffer, '\t');
            luaL_tolstring(L, i, nullptr);
            luaL_addvalue(&buffer);
        }
        luaL_pushresult(&buffer);
        Text message;
        message.data = lua_tolstring(L, -1, &message.size);
        self(L).m_services.log(message.toQString());
        return 0;
    }

    static bool stashStored(lua_State *L, Text key)
    {
        const std::optional<QString> value = self(L).m_services.value(key.toQString());
        if (value)
            stash(L, *value);
        return value.has_value();
    }

    static int storageGet(lua_State *L)
    {
        const Text key = checkText(L, 1);
        if (!stashStored(L, key)) {
            lua_pushnil(L);
            return 1;
        }
        return pushStash(L);
    }

    static int storageSet(lua_State *L)
    {
        const Text key = checkText(L, 1);
        if (lua_isnoneornil(L, 2)) {
            self(L).m_services.setValue(key.toQString(), std::nullopt);
            return 0;
        }
        const Text value = checkText(L, 2);
        if (!self(L).m_services.setValue(key.toQString(), value.toQString()))
            return luaL_error(L, "storage is full: a plugin may store %d MiB of keys and values, in at most %d keys",
                              int(kStorageLimit >> 20), int(kStorageKeyLimit));
        return 0;
    }

    /// os.date with a bounded format. Calls Lua's own on the same stack, so its errors read alike.
    static int date(lua_State *L)
    {
        std::size_t length = 0;
        luaL_optlstring(L, 1, "%c", &length);
        if (length > std::size_t(kDateFormatLimit))
            return luaL_argerror(L, 1, lua_pushfstring(L, "format is longer than %d bytes", kDateFormatLimit));
        return lua_tocfunction(L, lua_upvalueindex(1))(L);
    }

    /// setmetatable without __gc: finalizers run with hooks off, so a looping one could not be stopped.
    static int setMetatable(lua_State *L)
    {
        if (lua_type(L, 2) == LUA_TTABLE) {
            lua_pushliteral(L, "__gc");
            if (lua_rawget(L, 2) != LUA_TNIL)
                return luaL_error(L, "__gc metamethods are not allowed in plugins");
            lua_pop(L, 1);
        }
        lua_pushvalue(L, lua_upvalueindex(1));
        lua_insert(L, 1);
        lua_call(L, lua_gettop(L) - 1, 1);
        return 1;
    }

    static int openSandbox(lua_State *L)
    {
        static const luaL_Reg functions[] = {
            {"document_path", documentPath},
            {"document_title", documentTitle},
            {"page_count", pageCount},
            {"current_page", currentPage},
            {"page_text", pageText},
            {"selection", selection},
            {"annotations", annotations},
            {"go_to_page", goToPage},
            {"notify", notify},
            {"set_clipboard", setClipboard},
            {"show_panel", showPanel},
            {"save_text", saveText},
            {"log", log},
            {nullptr, nullptr},
        };
        static const luaL_Reg storageFunctions[] = {{"get", storageGet}, {"set", storageSet}, {nullptr, nullptr}};

        // No coroutine library: see the timer above.
        luaL_openselectedlibs(L, LUA_GLIBK | LUA_TABLIBK | LUA_STRLIBK | LUA_MATHLIBK | LUA_UTF8LIBK, 0);
        // The string metatable's __index is this same table, so s:find() is replaced too.
        lua_getglobal(L, "string");
        replacePatternFunctions(L, checkpoint);
        lua_getglobal(L, "table");
        replaceTableFunctions(L, checkpoint);
        lua_pop(L, 2);
        for (const char *name : {"dofile", "loadfile", "load", "require"}) {
            lua_pushnil(L);
            lua_setglobal(L, name);
        }
        lua_pushcfunction(L, log);
        lua_setglobal(L, "print");
        lua_getglobal(L, "setmetatable");
        lua_pushcclosure(L, setMetatable, 1);
        lua_setglobal(L, "setmetatable");

        // os keeps only its clock, and date with a bounded format. The full library is opened
        // unregistered to borrow from it.
        lua_pushcfunction(L, luaopen_os);
        lua_call(L, 0, 1);
        lua_createtable(L, 0, 3);
        for (const char *name : {"time", "clock"}) {
            lua_getfield(L, -2, name);
            lua_setfield(L, -2, name);
        }
        lua_getfield(L, -2, "date");
        lua_pushcclosure(L, date, 1);
        lua_setfield(L, -2, "date");
        lua_setglobal(L, "os");
        lua_pop(L, 1);

        luaL_newlib(L, functions);
        luaL_newlib(L, storageFunctions);
        lua_setfield(L, -2, "storage");
        lua_setglobal(L, "lectern");
        return 0;
    }

    /// Pushes t[key] without metamethods and returns its type. `t` must be an absolute index.
    static int rawField(lua_State *L, int t, const char *key)
    {
        lua_pushstring(L, key);
        return lua_rawget(L, t);
    }

    /// t[key] as text, or nullptr when it is nil. Leaves the value on the stack, which keeps the
    /// pointer valid. `where` prefixes the error message.
    static const char *optionalText(lua_State *L, int t, const char *key, const char *where)
    {
        const int type = rawField(L, t, key);
        if (type == LUA_TNIL)
            return nullptr;
        if (type != LUA_TSTRING)
            luaL_error(L, "%s%s must be a string, not %s", where, key, lua_typename(L, type));
        return lua_tostring(L, -1);
    }

    static bool declared(const Script &script, const char *id)
    {
        const QString name = QString::fromUtf8(id);
        for (const Command &command : script.m_manifest.commands) {
            if (command.id == name)
                return true;
        }
        return false;
    }

    static void readCommands(lua_State *L, Script &script)
    {
        const int type = rawField(L, 1, "commands");
        if (type == LUA_TNIL)
            return;
        if (type != LUA_TTABLE)
            luaL_error(L, "commands must be a list of tables, not %s", lua_typename(L, type));
        const int commands = lua_gettop(L);
        const lua_Unsigned count = lua_rawlen(L, commands);
        for (lua_Unsigned i = 1; i <= count; ++i) {
            const int top = lua_gettop(L);
            if (lua_rawgeti(L, commands, lua_Integer(i)) != LUA_TTABLE)
                luaL_error(L, "commands[%d] must be a table, not %s", int(i), luaL_typename(L, -1));
            const int command = lua_gettop(L);
            const char *id = optionalText(L, command, "id", lua_pushfstring(L, "commands[%d].", int(i)));
            if (!id || !*id)
                luaL_error(L, "commands[%d] needs an id", int(i));
            const char *where = lua_pushfstring(L, "command '%s': ", id);
            const char *title = optionalText(L, command, "title", where);
            const char *shortcut = optionalText(L, command, "shortcut", where);
            const int run = rawField(L, command, "run");
            if (run == LUA_TNIL)
                luaL_error(L, "command '%s' has no run function", id);
            if (run != LUA_TFUNCTION)
                luaL_error(L, "%srun must be a function, not %s", where, lua_typename(L, run));
            if (declared(script, id))
                luaL_error(L, "command '%s' is declared twice", id);
            const int ref = luaL_ref(L, LUA_REGISTRYINDEX);
            script.m_manifest.commands.append(
                {QString::fromUtf8(id), QString::fromUtf8(title ? title : id), QString::fromUtf8(shortcut)});
            script.m_runRefs.append(ref);
            lua_settop(L, top);
        }
    }

    static void readHandlers(lua_State *L, Script &script)
    {
        const int type = rawField(L, 1, "on");
        if (type == LUA_TNIL)
            return;
        if (type != LUA_TTABLE)
            luaL_error(L, "on must be a table of event handlers, not %s", lua_typename(L, type));
        const int on = lua_gettop(L);
        lua_pushnil(L);
        while (lua_next(L, on)) {
            if (lua_type(L, -2) != LUA_TSTRING)
                luaL_error(L, "on: event names must be strings, not %s", luaL_typename(L, -2));
            if (lua_type(L, -1) != LUA_TFUNCTION)
                luaL_error(L, "on.%s must be a function, not %s", lua_tostring(L, -2), luaL_typename(L, -1));
            const int ref = luaL_ref(L, LUA_REGISTRYINDEX);
            script.m_handlerRefs.insert(QString::fromUtf8(lua_tostring(L, -1)), ref);
        }
    }

    static int readManifest(lua_State *L)
    {
        Script &script = self(L);
        if (!lua_istable(L, 1))
            return luaL_error(L, "plugin.lua must return a table, not %s", luaL_typename(L, 1));
        const char *name = optionalText(L, 1, "name", "");
        const char *version = optionalText(L, 1, "version", "");
        const char *description = optionalText(L, 1, "description", "");
        const char *author = optionalText(L, 1, "author", "");
        script.m_manifest.name = QString::fromUtf8(name);
        script.m_manifest.version = QString::fromUtf8(version);
        script.m_manifest.description = QString::fromUtf8(description);
        script.m_manifest.author = QString::fromUtf8(author);
        readCommands(L, script);
        readHandlers(L, script);
        return 0;
    }
};

Script::Script(Services services)
    : m_services(std::move(services))
{
}

Script::~Script()
{
    // Close here, while the counters the allocator updates still exist.
    if (m_lua)
        lua_close(m_lua);
}

std::expected<std::unique_ptr<Script>, Failure> Script::load(const QString &id, const QByteArray &source,
                                                            Services services)
{
    std::unique_ptr<Script> script(new Script(std::move(services)));
    lua_State *L = lua_newstate(Lua::allocate, script.get(), luaL_makeseed(nullptr));
    if (!L) {
        const QString message = QStringLiteral("could not create a Lua state");
        return std::unexpected(Failure{message, message});
    }
    script->m_lua = L;
    *static_cast<Script **>(lua_getextraspace(L)) = script.get();

    lua_pushcfunction(L, Lua::openSandbox);
    if (const int status = lua_pcall(L, 0, 0, 0); status != LUA_OK)
        return std::unexpected(script->takeError(status));

    const QByteArray chunkName = '@' + id.toUtf8() + "/plugin.lua";
    if (const int status = luaL_loadbufferx(L, source.constData(), std::size_t(source.size()),
                                            chunkName.constData(), "t");
        status != LUA_OK) {
        return std::unexpected(script->takeError(status));
    }
    if (auto ran = script->call(0, 1); !ran)
        return std::unexpected(ran.error());

    lua_pushcfunction(L, Lua::readManifest);
    lua_insert(L, -2);
    if (const int status = lua_pcall(L, 1, 0, 0); status != LUA_OK)
        return std::unexpected(script->takeError(status));
    return script;
}

std::expected<void, Failure> Script::run(qsizetype index)
{
    lua_rawgeti(m_lua, LUA_REGISTRYINDEX, m_runRefs.at(index));
    return call(0, 0);
}

std::expected<void, Failure> Script::handle(const QString &event, const QVariantMap &payload)
{
    const auto handler = m_handlerRefs.constFind(event);
    if (handler == m_handlerRefs.cend())
        return {};
    lua_pushcfunction(m_lua, Lua::pushPayload);
    lua_pushlightuserdata(m_lua, const_cast<QVariantMap *>(&payload));
    if (const int status = lua_pcall(m_lua, 1, 1, 0); status != LUA_OK)
        return std::unexpected(takeError(status));
    lua_rawgeti(m_lua, LUA_REGISTRYINDEX, *handler);
    lua_insert(m_lua, -2);
    return call(1, 0);
}

/// Calls the function below the top `nargs` values under the limits, with a traceback handler.
std::expected<void, Failure> Script::call(int nargs, int nresults)
{
    const int function = lua_gettop(m_lua) - nargs;
    lua_pushcfunction(m_lua, Lua::traceback);
    lua_insert(m_lua, function);
    m_instructions = 0;
    m_overrun = false;
    m_deadline = Clock::now() + kTimeLimit;
    lua_sethook(m_lua, Lua::hook, LUA_MASKCOUNT | LUA_MASKCALL, kHookInterval);
    Lua::startTimer(this);

    const int status = lua_pcall(m_lua, nargs, nresults, function);
    Lua::stopTimer();
    // Off between calls: the deadline is stale by then, and the host runs C functions of its own.
    lua_sethook(m_lua, nullptr, 0, 0);
    lua_remove(m_lua, function);
    if (status != LUA_OK)
        return std::unexpected(takeError(status));
    if (m_overrun) { // The script caught the error in a pcall and returned.
        lua_pop(m_lua, nresults);
        const QString message = QString::fromLatin1(kRanTooLong);
        return std::unexpected(Failure{message, message, Stop::RanTooLong});
    }
    return {};
}

/// Pops the error object of a failed call.
Failure Script::takeError(int status)
{
    QString detail;
    if (status == LUA_ERRMEM)
        detail = QStringLiteral("stopped because it used more than %1 MiB of memory").arg(kMemoryLimit >> 20);
    else if (lua_type(m_lua, -1) == LUA_TSTRING)
        detail = QString::fromUtf8(lua_tostring(m_lua, -1));
    else
        detail = QStringLiteral("unknown error");
    lua_pop(m_lua, 1);
    const Stop stop = status == LUA_ERRMEM ? Stop::OutOfMemory : m_overrun ? Stop::RanTooLong : Stop::Error;
    const qsizetype traceback = detail.indexOf(QLatin1StringView("\nstack traceback:"));
    return {traceback < 0 ? detail : detail.left(traceback), detail, stop};
}

} // namespace lectern::plugins
