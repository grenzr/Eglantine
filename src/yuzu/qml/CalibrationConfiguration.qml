// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts

Rectangle {
    id: root

    implicitWidth: 300
    implicitHeight: 110
    color: theme.window
    focus: true

    Keys.onEscapePressed: calibration.finish()

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 10

        Text {
            objectName: "statusLabel"
            Layout.fillWidth: true
            Layout.fillHeight: true
            text: calibration.statusText
            textFormat: Text.StyledText
            color: theme.text
            font.pixelSize: theme.fontSize
            wrapMode: Text.WordWrap
        }

        SettingsButton {
            objectName: "finishButton"
            Layout.fillWidth: true
            text: calibration.buttonText
            onClicked: calibration.finish()
        }
    }
}
