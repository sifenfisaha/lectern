# SPDX-License-Identifier: GPL-3.0-or-later
pkg_check_modules(POPPLER_QT6 REQUIRED IMPORTED_TARGET poppler-qt6)

lectern_add_module(pdf
    SOURCES document.h document.cpp
    DEPS lectern_base PkgConfig::POPPLER_QT6
    TESTS tests/tst_document.cpp
)
