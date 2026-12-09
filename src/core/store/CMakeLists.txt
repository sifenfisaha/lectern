find_package(Qt6 REQUIRED COMPONENTS Sql)

lectern_add_module(store
    SOURCES store.h store.cpp scheduler.h scheduler.cpp
    DEPS lectern_base Qt6::Sql
    TESTS tests/tst_scheduler.cpp tests/tst_store.cpp tests/tst_store_scale.cpp
)
