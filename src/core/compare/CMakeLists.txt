# SPDX-License-Identifier: GPL-3.0-or-later
lectern_add_module(compare
    SOURCES diff.h diff.cpp
    DEPS lectern_base
    TESTS tests/tst_diff.cpp
)
