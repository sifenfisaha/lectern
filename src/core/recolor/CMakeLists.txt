# SPDX-License-Identifier: GPL-3.0-or-later
lectern_add_module(recolor
    SOURCES recolor.h recolor.cpp
    DEPS lectern_base lectern_pdf
    TESTS tests/tst_recolor.cpp
)
