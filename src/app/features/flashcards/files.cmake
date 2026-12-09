# SPDX-License-Identifier: GPL-3.0-or-later
# Flashcards: the card editor that opens on selected text, and the page to study and browse cards.
list(APPEND LECTERN_APP_SOURCES
    features/flashcards/flashcards.h features/flashcards/flashcards.cpp
    features/flashcards/flashcards_list.h features/flashcards/flashcards_list.cpp
    features/flashcards/flashcards_review.h features/flashcards/flashcards_review.cpp
)
list(APPEND LECTERN_APP_QML
    features/flashcards/CardComposer.qml
    features/flashcards/FlashcardsPage.qml
    features/flashcards/FlashcardsDeckView.qml
    features/flashcards/FlashcardsBrowseView.qml
    features/flashcards/FlashcardsStudyView.qml
)
list(APPEND LECTERN_APP_INCLUDES "${CMAKE_CURRENT_LIST_DIR}")
