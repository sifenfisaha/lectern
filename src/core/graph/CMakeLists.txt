# SPDX-License-Identifier: GPL-3.0-or-later
lectern_add_module(graph
    SOURCES library_graph.h library_graph.cpp force_layout.cpp
    DEPS lectern_base
    TESTS tests/tst_library_graph.cpp tests/tst_force_layout.cpp
)

# Only the test that reads the fixture library opens PDFs; the module itself never does.
if(TARGET graph_tst_library_graph)
    target_link_libraries(graph_tst_library_graph PRIVATE lectern_pdf)
endif()
