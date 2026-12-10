# SPDX-License-Identifier: GPL-3.0-or-later
# 5.5 for luaL_openselectedlibs and the seeded lua_newstate. No older version is tested.
pkg_check_modules(LUA REQUIRED IMPORTED_TARGET lua>=5.5)

lectern_add_module(plugins
    SOURCES host.h host.cpp script_p.h script.cpp guarded_p.h pattern.cpp table.cpp
    DEPS lectern_base
    TESTS tests/tst_host.cpp
)
target_link_libraries(lectern_plugins PRIVATE PkgConfig::LUA)

if(TARGET plugins_tst_host)
    target_compile_definitions(plugins_tst_host PRIVATE
        LECTERN_PLUGINS_DIR="${CMAKE_SOURCE_DIR}/plugins"
        LECTERN_PATTERN_CASES="${CMAKE_CURRENT_SOURCE_DIR}/tests/pattern_cases.lua"
        LECTERN_TABLE_CASES="${CMAKE_CURRENT_SOURCE_DIR}/tests/table_cases.lua")
    # Stock Lua is the oracle that the guarded library functions are compared against.
    target_link_libraries(plugins_tst_host PRIVATE PkgConfig::LUA)
endif()
