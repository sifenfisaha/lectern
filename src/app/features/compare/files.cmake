# SPDX-License-Identifier: GPL-3.0-or-later
list(APPEND LECTERN_APP_SOURCES
    features/compare/compare_result.h features/compare/compare_result.cpp
    features/compare/compare_controller.h features/compare/compare_controller.cpp
)
list(APPEND LECTERN_APP_QML
    features/compare/ComparePage.qml
    features/compare/CompareBar.qml
    features/compare/ComparePane.qml
    features/compare/CompareChangeList.qml
)
list(APPEND LECTERN_APP_LIBS lectern_compare)
list(APPEND LECTERN_APP_INCLUDES "${CMAKE_CURRENT_LIST_DIR}")
