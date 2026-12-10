# SPDX-License-Identifier: GPL-3.0-or-later
lectern_add_module(text
    SOURCES page_text.h page_text.cpp
    DEPS lectern_base
    TESTS tests/tst_page_text.cpp
)
# The library stays engine-free; only the tests read the fixture PDFs.
if(TARGET text_tst_page_text)
    target_link_libraries(text_tst_page_text PRIVATE lectern_pdf)
endif()
