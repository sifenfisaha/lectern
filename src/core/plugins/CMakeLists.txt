# SPDX-License-Identifier: GPL-3.0-or-later
pkg_check_modules(LUA REQUIRED IMPORTED_TARGET lua)

lectern_add_module(plugins
    SOURCES host.h host.cpp script_p.h script.cpp
    DEPS lectern_base
    TESTS tests/tst_host.cpp
)
target_link_libraries(lectern_plugins PRIVATE PkgConfig::LUA)

if(TARGET plugins_tst_host)
    target_compile_definitions(plugins_tst_host PRIVATE
        LECTERN_PLUGINS_DIR="${CMAKE_SOURCE_DIR}/plugins")
endif()
