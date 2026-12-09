# SPDX-License-Identifier: GPL-3.0-or-later
# base and pdf are the shared foundation. Every other module depends only on them, so a module
# can be configured and built alone with -DLECTERN_ONLY=<module> (or a ;-separated list).
add_subdirectory(base)
add_subdirectory(pdf)

set(LECTERN_FEATURE_MODULES text search compare recolor store graph mindmap speech ocr sign plugins)
foreach(module IN LISTS LECTERN_FEATURE_MODULES)
    if(LECTERN_ONLY AND NOT module IN_LIST LECTERN_ONLY)
        continue()
    endif()
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${module}/CMakeLists.txt")
        add_subdirectory(${module})
    endif()
endforeach()
