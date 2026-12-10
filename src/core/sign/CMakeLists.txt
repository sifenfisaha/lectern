# SPDX-License-Identifier: GPL-3.0-or-later
pkg_check_modules(SIGN_DEPS REQUIRED IMPORTED_TARGET poppler-qt6 nss)

lectern_add_module(sign
    SOURCES signatures.h signatures.cpp identity_store.cpp nss_p.h
    DEPS lectern_base PkgConfig::SIGN_DEPS
    TESTS tests/tst_identity_store.cpp tests/tst_signatures.cpp tests/tst_independent_signer.cpp
)
# NSS names a struct member `slots`, which Qt's keyword macro would rewrite.
target_compile_definitions(lectern_sign PRIVATE QT_NO_KEYWORDS)

if(TARGET sign_tst_signatures)
    target_link_libraries(sign_tst_signatures PRIVATE lectern_pdf)
endif()
