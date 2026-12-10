// SPDX-License-Identifier: GPL-3.0-or-later
// Lua library functions whose loops can be stopped. Private to the plugins module.
//
// A plugin's time limit is checked by a count hook, which fires between Lua instructions only. A
// library function written in C runs as one instruction, however long it loops. These copies of
// Lua 5.5.1's own functions count their work instead, and call `checkpoint` every so often. The
// checkpoint ends the call by raising an error.
#pragma once

#include <lua.hpp>

namespace lectern::plugins {

/// Replaces find, match, gmatch and gsub in the table on top of the stack. Leaves the table there.
void replacePatternFunctions(lua_State *L, lua_CFunction checkpoint);

/// Replaces concat, insert, move, remove and sort in the table on top of the stack. Leaves the
/// table there.
void replaceTableFunctions(lua_State *L, lua_CFunction checkpoint);

} // namespace lectern::plugins
