# SPDX-License-Identifier: GPL-3.0-or-later
# The library graph: every PDF of the library as a node, joined by links, mentions and likeness.
list(APPEND LECTERN_APP_SOURCES
    features/graph/graph_controller.h features/graph/graph_controller.cpp
    features/graph/graph_view.h features/graph/graph_view.cpp
)
list(APPEND LECTERN_APP_QML
    features/graph/GraphPage.qml
    features/graph/GraphDetails.qml
    features/graph/GraphEdgeToggle.qml
)
list(APPEND LECTERN_APP_LIBS lectern_graph)
list(APPEND LECTERN_APP_INCLUDES "${CMAKE_CURRENT_LIST_DIR}")
