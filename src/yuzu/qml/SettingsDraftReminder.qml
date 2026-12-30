// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts

Rectangle {
    id: root
    implicitWidth: actions.implicitWidth + 24
    implicitHeight: actions.height + 16
    radius: theme.panelRadius
    color: theme.alternateBase
    border.width: 1
    border.color: theme.border

    RowLayout {
        id: actions
        x: 12
        y: 8
        width: root.width - 24
        spacing: theme.spacing

        Text {
            Layout.fillWidth: true
            text: qsTr("Don't forget to save your changes!")
            color: theme.text
            font.pixelSize: theme.fontSize
            wrapMode: Text.WordWrap
            Accessible.role: Accessible.AlertMessage
        }

        SettingsButton {
            objectName: "resetSettingsDraft"
            text: qsTr("Reset")
            onClicked: frame.resetDraft()
        }

        SettingsButton {
            objectName: "applySettingsDraft"
            text: qsTr("Apply")
            highlighted: true
            onClicked: frame.apply()
        }
    }
}
