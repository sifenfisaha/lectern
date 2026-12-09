find_package(Qt6 REQUIRED COMPONENTS TextToSpeech)

lectern_add_module(speech
    SOURCES speech.h read_along.cpp system_engine.cpp
    DEPS lectern_base Qt6::TextToSpeech
    TESTS tests/tst_read_along.cpp tests/tst_system_engine.cpp
)
