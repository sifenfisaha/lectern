# SPDX-License-Identifier: GPL-3.0-or-later
lectern_add_module(mindmap
    SOURCES mindmap.h mindmap.cpp
    DEPS lectern_base
    TESTS tests/tst_mindmap.cpp
)
