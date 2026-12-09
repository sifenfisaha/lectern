# SPDX-License-Identifier: GPL-3.0-or-later
pkg_check_modules(TESSERACT REQUIRED IMPORTED_TARGET tesseract)
pkg_get_variable(TESSERACT_PREFIX tesseract prefix)

lectern_add_module(ocr
    SOURCES ocr.h ocr.cpp
    DEPS lectern_base lectern_pdf PkgConfig::TESSERACT
    TESTS tests/tst_ocr.cpp
)
target_compile_definitions(lectern_ocr PRIVATE LECTERN_TESSERACT_PREFIX="${TESSERACT_PREFIX}")
