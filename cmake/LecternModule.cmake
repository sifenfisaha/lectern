# SPDX-License-Identifier: GPL-3.0-or-later
# lectern_add_module(<name> SOURCES <files...> [DEPS <targets...>] [TESTS <test sources...>])
#
# Declares the static library lectern_<name> from src/core/<name>. Headers are included
# as "<name>/<header>.h". Each file in TESTS becomes one QtTest executable and one ctest entry
# named <name>.<file stem>.
function(lectern_add_module name)
    cmake_parse_arguments(M "" "" "SOURCES;DEPS;TESTS" ${ARGN})

    add_library(lectern_${name} STATIC ${M_SOURCES})
    target_include_directories(lectern_${name} PUBLIC "${CMAKE_SOURCE_DIR}/src/core")
    target_link_libraries(lectern_${name} PUBLIC Qt6::Core Qt6::Gui ${M_DEPS})

    if(LECTERN_BUILD_TESTS)
        foreach(test_source IN LISTS M_TESTS)
            get_filename_component(stem "${test_source}" NAME_WE)
            set(test_target "${name}_${stem}")
            add_executable(${test_target} "${test_source}")
            target_link_libraries(${test_target} PRIVATE lectern_${name} Qt6::Test)
            target_compile_definitions(${test_target} PRIVATE
                LECTERN_FIXTURES_DIR="${CMAKE_SOURCE_DIR}/tests/fixtures")
            add_test(NAME "${name}.${stem}" COMMAND ${test_target})
            set_tests_properties("${name}.${stem}" PROPERTIES
                ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_FORCE_STDERR_LOGGING=1")
        endforeach()
    endif()
endfunction()
