// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

Rectangle {
    id: root

    implicitWidth: 560
    implicitHeight: Math.min(600, 130 + modList.count * 30)
    color: theme.window
    focus: true

    Keys.onEscapePressed: dialog.reject()
    Keys.onReturnPressed: dialog.accept()
    Keys.onEnterPressed: dialog.accept()

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 10

        Text {
            Layout.fillWidth: true
            text: qsTr("The specified folder or archive contains the following mods. Select which ones to install.")
            color: theme.text
            font.pixelSize: theme.fontSize
            wrapMode: Text.WordWrap
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            radius: theme.compactRadius
            color: theme.base
            border.width: 1
            border.color: theme.border

            ListView {
                id: modList
                objectName: "modList"
                anchors.fill: parent
                anchors.margins: 4
                clip: true
                spacing: 2
                model: modSelect.mods
                boundsBehavior: Flickable.StopAtBounds
                C.ScrollBar.vertical: C.ScrollBar {}

                delegate: Rectangle {
                    id: modRow

                    required property var modelData
                    required property int index

                    width: modList.width
                    height: 28
                    radius: theme.smallRadius
                    color: index % 2 === 1 ? theme.alternateBase : "transparent"

                    SettingsCheckBox {
                        objectName: "modCheck" + modRow.index
                        anchors.left: parent.left
                        anchors.leftMargin: 6
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        text: modRow.modelData.name
                        toolTip: modRow.modelData.path
                        tooltipHost: root
                        checked: modRow.modelData.checked
                        onToggled: modSelect.setChecked(modRow.index, checked)
                    }
                }
            }
        }

        DialogActions {
            targetDialog: dialog
            highlighted: true
        }
    }
}
