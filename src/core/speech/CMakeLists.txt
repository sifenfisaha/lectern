# SPDX-License-Identifier: GPL-3.0-or-later
# GLOBAL: the app target in another folder links this module and must see Qt6::TextToSpeech too.
find_package(Qt6 REQUIRED COMPONENTS TextToSpeech GLOBAL)

lectern_add_module(speech
    SOURCES speech.h read_along.cpp system_engine.cpp
    DEPS lectern_base Qt6::TextToSpeech
    TESTS tests/tst_read_along.cpp tests/tst_system_engine.cpp
)
