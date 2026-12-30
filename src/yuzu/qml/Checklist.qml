// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

Rectangle {
    id: root

    implicitWidth: 480
    implicitHeight: 320
    color: theme.window
    focus: true

    Keys.onEscapePressed: dialog.reject()
    Keys.onReturnPressed: dialog.accept()
    Keys.onEnterPressed: dialog.accept()

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: theme.contentPadding
        spacing: theme.spacing

        DialogLabel {
            text: dialog.prompt
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            radius: theme.controlRadius
            color: theme.base
            border.width: 1
            border.color: theme.border

            ListView {
                id: list
                objectName: "checklist"
                anchors.fill: parent
                anchors.margins: 6
                clip: true
                model: dialog.items
                spacing: 2
                boundsBehavior: Flickable.StopAtBounds
                C.ScrollBar.vertical: C.ScrollBar {}

                delegate: SettingsCheckBox {
                    required property var modelData
                    required property int index
                    width: list.width
                    height: 26
                    text: modelData.text
                    checked: modelData.checked
                    onToggled: dialog.setChecked(index, checked)
                }
            }
        }

        DialogActions {
            targetDialog: dialog
            acceptName: "acceptButton"
            acceptText: dialog.acceptText
        }
    }
}
