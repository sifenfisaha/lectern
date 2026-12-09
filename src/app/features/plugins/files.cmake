# SPDX-License-Identifier: GPL-3.0-or-later
list(APPEND LECTERN_APP_SOURCES
    features/plugins/plugins_manager.h features/plugins/plugins_manager.cpp)
list(APPEND LECTERN_APP_QML
    features/plugins/PluginService.qml features/plugins/PluginsPage.qml)
list(APPEND LECTERN_APP_LIBS lectern_plugins)
list(APPEND LECTERN_APP_INCLUDES "${CMAKE_CURRENT_LIST_DIR}")
