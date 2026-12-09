# SPDX-License-Identifier: GPL-3.0-or-later
# Attached files and digital signatures, two panels of the document sidebar.
list(APPEND LECTERN_APP_SOURCES
    features/docpanels/docpanels_files.h features/docpanels/docpanels_files.cpp
    features/docpanels/docpanels_certificates.h features/docpanels/docpanels_certificates.cpp
    features/docpanels/docpanels_attachments.h features/docpanels/docpanels_attachments.cpp
    features/docpanels/docpanels_signatures.h features/docpanels/docpanels_signatures.cpp
)
list(APPEND LECTERN_APP_QML
    features/docpanels/AttachmentsPanel.qml
    features/docpanels/AttachmentPreviewDialog.qml
    features/docpanels/AttachmentTile.qml
    features/docpanels/SignaturesPanel.qml
    features/docpanels/SignDialog.qml
    features/docpanels/DocPanelMessage.qml
)
list(APPEND LECTERN_APP_LIBS lectern_sign)
list(APPEND LECTERN_APP_INCLUDES "${CMAKE_CURRENT_LIST_DIR}")
