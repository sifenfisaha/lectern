# SPDX-License-Identifier: GPL-3.0-or-later
list(APPEND LECTERN_APP_SOURCES
    features/mindmap/mindmap_model.h features/mindmap/mindmap_model.cpp
    features/mindmap/mindmap_edges.h features/mindmap/mindmap_edges.cpp
)
list(APPEND LECTERN_APP_QML
    features/mindmap/MindMapPage.qml
    features/mindmap/MindMapNode.qml
    features/mindmap/MindMapCard.qml
)
list(APPEND LECTERN_APP_LIBS lectern_mindmap)
list(APPEND LECTERN_APP_INCLUDES "${CMAKE_CURRENT_LIST_DIR}")
