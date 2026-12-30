// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts

Rectangle {
    id: root

    property alias iconAction: iconEditor.extraText
    property alias iconActionVisible: iconEditor.extraVisible
    property alias iconActionEnabled: iconEditor.extraEnabled
    property alias nameActions: nameRow.data
    property alias localizedEditor: localized.sourceComponent
    property bool localizedShown: false
    property alias versionControls: grid.data
    property alias pathName: pathLabel.objectName
    property alias pathText: pathLabel.text
    property alias showDivider: divider.visible
    default property alias footer: column.data
    signal iconActionClicked()

    implicitWidth: 560
    implicitHeight: column.implicitHeight + 36
    color: theme.window
    focus: true

    Keys.onEscapePressed: dialog.reject()
    Keys.onReturnPressed: dialog.accept()
    Keys.onEnterPressed: dialog.accept()

    ColumnLayout {
        id: column
        anchors.fill: parent
        anchors.leftMargin: 20
        anchors.rightMargin: 20
        anchors.topMargin: 20
        anchors.bottomMargin: 16
        spacing: 14

        GridLayout {
            id: grid
            Layout.fillWidth: true
            columns: 2
            columnSpacing: 16
            rowSpacing: 14

            FormLabel {
                Layout.alignment: Qt.AlignLeft | Qt.AlignTop
                text: qsTr("Icon")
            }

            NupIconEditor {
                id: iconEditor
                Layout.fillWidth: true
                tooltipHost: root
                onExtraClicked: root.iconActionClicked()
            }

            FormLabel {
                text: qsTr("Name")
            }

            RowLayout {
                id: nameRow
                Layout.fillWidth: true
                spacing: theme.controlSpacing

                MetadataField {
                    metadata: dialog
                    field: "name"
                    placeholderText: qsTr("Name shown in the game list")
                    focus: true
                }
            }

            Item {
                visible: root.localizedShown
                implicitWidth: 1
            }

            Loader {
                id: localized
                Layout.fillWidth: true
                visible: root.localizedShown
            }

            FormLabel {
                text: qsTr("Publisher")
            }

            MetadataField {
                metadata: dialog
                field: "publisher"
                placeholderText: qsTr("Publisher shown in the game list")
            }
        }

        Rectangle {
            id: divider
            visible: false
            Layout.fillWidth: true
            implicitHeight: 1
            color: theme.mid
        }

        TextEdit {
            id: pathLabel
            Layout.fillWidth: true
            readOnly: true
            selectByMouse: true
            textFormat: TextEdit.RichText
            wrapMode: TextEdit.Wrap
            color: theme.text
            selectionColor: theme.highlight
            selectedTextColor: theme.highlightedText
            font.pixelSize: theme.fontSize
        }
    }
}
