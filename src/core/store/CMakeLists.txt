# SPDX-License-Identifier: GPL-3.0-or-later
# GLOBAL: the app target in another folder links this module and must see Qt6::Sql too.
find_package(Qt6 REQUIRED COMPONENTS Sql GLOBAL)

lectern_add_module(store
    SOURCES store.h store.cpp scheduler.h scheduler.cpp
    DEPS lectern_base Qt6::Sql
    TESTS tests/tst_scheduler.cpp tests/tst_store.cpp tests/tst_store_scale.cpp
)
