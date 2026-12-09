# SPDX-License-Identifier: GPL-3.0-or-later
lectern_add_module(search
    SOURCES search.h search.cpp
    DEPS lectern_base
    TESTS tests/tst_search.cpp
)
