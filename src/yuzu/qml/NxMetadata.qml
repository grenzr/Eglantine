// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts

Rectangle {
    id: root

    implicitWidth: 520
    implicitHeight: column.implicitHeight + 24
    color: theme.window
    focus: true

    Keys.onEscapePressed: dialog.reject()
    Keys.onReturnPressed: dialog.accept()
    Keys.onEnterPressed: dialog.accept()

    ColumnLayout {
        id: column
        anchors.fill: parent
        anchors.margins: 12
        spacing: 10

        GridLayout {
            Layout.fillWidth: true
            columns: 2
            columnSpacing: 12
            rowSpacing: 8

            FormLabel {
                text: qsTr("Title:")
            }

            MetadataField {
                metadata: dialog
                field: "name"
                objectName: "titleField"
                focus: true
            }

            FormLabel {
                text: qsTr("Publisher:")
            }

            MetadataField {
                metadata: dialog
                field: "publisher"
            }

            FormLabel {
                Layout.alignment: Qt.AlignLeft | Qt.AlignTop
                text: qsTr("Icon:")
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                IconDropZone {
                    objectName: "iconDropZone"
                    Layout.alignment: Qt.AlignTop
                    Layout.preferredWidth: 128
                    Layout.preferredHeight: 128
                    hasIcon: dialog.hasIcon
                    source: "image://nxicon/icon?r=" + dialog.iconRevision
                    tooltipHost: root
                    resolveDrop: function(urls) { return dialog.droppedImage(urls); }
                    onClicked: dialog.browse()
                    onFileDropped: function(path) { dialog.useImage(path); }
                }

                ColumnLayout {
                    Layout.alignment: Qt.AlignTop
                    spacing: 6

                    SettingsButton {
                        objectName: "chooseImageButton"
                        Layout.fillWidth: true
                        text: qsTr("Choose Image...")
                        onClicked: dialog.browse()
                    }

                    SettingsComboBox {
                        objectName: "iconSizeCombo"
                        Layout.fillWidth: true
                        Layout.preferredWidth: 180
                        options: dialog.sizes
                        currentIndex: dialog.sizeIndex
                        enabled: dialog.sizeEnabled
                        toolTip: qsTr("Size of the icon stored in the archive")
                        tooltipHost: root
                        onActivated: function(index) {
                            dialog.sizeIndex = index;
                        }
                    }

                    SettingsButton {
                        objectName: "restoreOriginalButton"
                        Layout.fillWidth: true
                        visible: dialog.hasOriginal
                        text: qsTr("Restore Original Image")
                        onClicked: dialog.restoreOriginal()
                    }
                }

                Item {
                    Layout.fillWidth: true
                }
            }
        }

        Text {
            Layout.fillWidth: true
            text: qsTr("The new title and icon are shown in every language. The game itself is not changed.")
            color: theme.text
            font.pixelSize: theme.fontSize
            wrapMode: Text.WordWrap
        }

        DialogActions {
            targetDialog: dialog
            acceptName: "saveButton"
            acceptText: qsTr("Save")
        }
    }
}
