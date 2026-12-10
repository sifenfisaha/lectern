# SPDX-License-Identifier: GPL-3.0-or-later
# The Lectern application: one executable, one QML module.
#
# The shell lives in core/ and qml/. Each folder under features/ adds one feature through a
# files.cmake that appends to the LECTERN_APP_* lists below. LECTERN_FEATURES limits the build to
# the named feature folders, which lets one feature be built and run without the others.
find_package(Qt6 6.9 REQUIRED COMPONENTS Quick QuickControls2 Qml Network ShaderTools Svg)

qt_policy(SET QTP0001 NEW)
if(QT_KNOWN_POLICY_QTP0004)
    qt_policy(SET QTP0004 NEW)
endif()

set(LECTERN_FEATURES "" CACHE STRING "Feature folders to build. Empty builds every feature.")

set(LECTERN_APP_SOURCES
    core/app.h core/app.cpp
    core/document_session.h core/document_session.cpp
    core/driver.h core/driver.cpp
    core/offline.h core/offline.cpp
    core/materials.h core/materials.cpp
    core/models.h core/models.cpp
    core/page_layout.h core/page_layout.cpp
    core/pdf_view.h core/pdf_view.cpp core/pdf_view_input.cpp core/pdf_view_nodes.cpp
    core/read_aloud.h core/read_aloud.cpp
    core/reading_tracker.h core/reading_tracker.cpp
    core/render_service.h core/render_service.cpp
    core/search_controller.h core/search_controller.cpp
    core/text_index.h core/text_index.cpp
    core/thumbnails.h core/thumbnails.cpp
)
file(GLOB shell_qml RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/qml/*.qml" "${CMAKE_CURRENT_SOURCE_DIR}/qml/kit/*.qml")
set(LECTERN_APP_QML ${shell_qml})
set(LECTERN_APP_SINGLETONS qml/Theme.qml)
set(LECTERN_APP_LIBS)
# The generated type registration includes headers by file name, so their folders are listed.
set(LECTERN_APP_INCLUDES "${CMAKE_CURRENT_SOURCE_DIR}/core")

file(GLOB feature_lists CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/features/*/files.cmake")
foreach(feature_list IN LISTS feature_lists)
    get_filename_component(feature_dir "${feature_list}" DIRECTORY)
    get_filename_component(feature "${feature_dir}" NAME)
    if(LECTERN_FEATURES AND NOT feature IN_LIST LECTERN_FEATURES)
        continue()
    endif()
    include("${feature_list}")
endforeach()

foreach(singleton IN LISTS LECTERN_APP_SINGLETONS)
    set_source_files_properties(${singleton} PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
endforeach()

qt_add_executable(lectern main.cpp)
qt_add_qml_module(lectern
    URI Lectern
    VERSION 1.0
    SOURCES ${LECTERN_APP_SOURCES}
    QML_FILES ${LECTERN_APP_QML}
)
qt_add_shaders(lectern "lectern_shaders"
    BATCHABLE
    PRECOMPILE
    PREFIX "/"
    FILES shaders/tile.vert shaders/tile.frag shaders/flat.vert shaders/flat.frag
)
qt_add_resources(lectern "lectern_fonts"
    PREFIX "/fonts"
    BASE "${CMAKE_SOURCE_DIR}/third_party/fonts"
    FILES
        "${CMAKE_SOURCE_DIR}/third_party/fonts/inter/InterVariable.ttf"
        "${CMAKE_SOURCE_DIR}/third_party/fonts/phosphor/Phosphor.ttf"
        "${CMAKE_SOURCE_DIR}/third_party/fonts/phosphor/Phosphor-Fill.ttf"
        "${CMAKE_SOURCE_DIR}/third_party/fonts/phosphor/regular.css"
)

qt_add_resources(lectern "lectern_icon"
    PREFIX "/"
    BASE "${CMAKE_SOURCE_DIR}/data"
    FILES "${CMAKE_SOURCE_DIR}/data/lectern.svg"
)

target_include_directories(lectern PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_SOURCE_DIR}/src/core"
    ${LECTERN_APP_INCLUDES}
)
target_compile_definitions(lectern PRIVATE
    LECTERN_VERSION="${PROJECT_VERSION}"
    LECTERN_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
target_link_libraries(lectern PRIVATE
    Qt6::Quick Qt6::QuickControls2 Qt6::Qml Qt6::Network Qt6::Concurrent Qt6::Svg
    lectern_base lectern_pdf lectern_text lectern_recolor lectern_ocr lectern_store lectern_search lectern_speech
    ${LECTERN_APP_LIBS}
)

if(LECTERN_BUILD_TESTS)
    # A check of the QML sources, not a program. The script states the rule.
    add_test(NAME app.text_format COMMAND sh "${CMAKE_SOURCE_DIR}/scripts/check-text-format.sh")
endif()

# Installed layout: bin/lectern, share/lectern/plugins (the bundled plugins the app looks for
# next to its binary), and the desktop entry and icon that put Lectern in the app menu.
include(GNUInstallDirs)
install(TARGETS lectern RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
install(DIRECTORY "${CMAKE_SOURCE_DIR}/plugins/" DESTINATION "${CMAKE_INSTALL_DATADIR}/lectern/plugins")
install(FILES "${CMAKE_SOURCE_DIR}/data/lectern.desktop" DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
install(FILES "${CMAKE_SOURCE_DIR}/data/lectern.svg" DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps")
install(FILES "${CMAKE_SOURCE_DIR}/LICENSE" DESTINATION "${CMAKE_INSTALL_DATADIR}/licenses/lectern")
