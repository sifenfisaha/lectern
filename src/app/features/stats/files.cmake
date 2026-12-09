# SPDX-License-Identifier: GPL-3.0-or-later
# Reading stats: the "Reading stats" tab and the model that queries the library for it.
list(APPEND LECTERN_APP_SOURCES features/stats/stats_model.h features/stats/stats_model.cpp)
list(APPEND LECTERN_APP_QML
    features/stats/StatsPage.qml
    features/stats/StatsTile.qml
    features/stats/StatsTimeChart.qml
    features/stats/StatsPageChart.qml
    features/stats/StatsChartTip.qml
)
list(APPEND LECTERN_APP_INCLUDES "${CMAKE_CURRENT_LIST_DIR}")

# Interface scenarios fill a library with a believable month of reading through this program.
if(LECTERN_BUILD_TESTS)
    add_executable(lectern-stats-seed "${CMAKE_SOURCE_DIR}/tests/ui/tools/stats_seed.cpp")
    target_link_libraries(lectern-stats-seed PRIVATE lectern_store)
endif()
