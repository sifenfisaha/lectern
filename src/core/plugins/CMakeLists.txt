# SPDX-License-Identifier: GPL-3.0-or-later
# 5.5 for luaL_openselectedlibs and the seeded lua_newstate. No older version is tested.
pkg_check_modules(LUA REQUIRED IMPORTED_TARGET lua>=5.5)

lectern_add_module(plugins
    SOURCES host.h host.cpp script_p.h script.cpp guarded_p.h pattern.cpp table.cpp panel.h panel.cpp
    DEPS lectern_base
    TESTS tests/tst_host.cpp tests/tst_fallback.cpp tests/tst_panel.cpp
)
target_link_libraries(lectern_plugins PRIVATE PkgConfig::LUA)

if(TARGET plugins_tst_host)
    target_compile_definitions(plugins_tst_host PRIVATE
        LECTERN_PLUGINS_DIR="${CMAKE_SOURCE_DIR}/plugins"
        LECTERN_PATTERN_CASES="${CMAKE_CURRENT_SOURCE_DIR}/tests/pattern_cases.lua"
        LECTERN_TABLE_CASES="${CMAKE_CURRENT_SOURCE_DIR}/tests/table_cases.lua")
    # Stock Lua is the oracle that the guarded library functions are compared against.
    target_link_libraries(plugins_tst_host PRIVATE PkgConfig::LUA)

    # Two tests need a locale that sorts by dictionary and one that writes numbers with a comma.
    # Few machines have both installed, so the build compiles its own where localedef can.
    # Without them those tests skip.
    find_program(LECTERN_LOCALEDEF localedef)
    if(LECTERN_LOCALEDEF)
        set(test_locales "${CMAKE_CURRENT_BINARY_DIR}/locales")
        file(MAKE_DIRECTORY "${test_locales}")
        foreach(locale en_US de_DE)
            if(NOT EXISTS "${test_locales}/${locale}.UTF-8/LC_COLLATE")
                execute_process(COMMAND "${LECTERN_LOCALEDEF}" -i ${locale} -f UTF-8 "${test_locales}/${locale}.UTF-8"
                                OUTPUT_QUIET ERROR_QUIET)
            endif()
        endforeach()
        if(EXISTS "${test_locales}/en_US.UTF-8/LC_COLLATE" AND EXISTS "${test_locales}/de_DE.UTF-8/LC_NUMERIC")
            target_compile_definitions(plugins_tst_host PRIVATE LECTERN_TEST_LOCALES="${test_locales}")
        endif()
    endif()
endif()
