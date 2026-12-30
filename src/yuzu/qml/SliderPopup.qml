// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick

Rectangle {
    id: root

    implicitWidth: 200
    implicitHeight: 40
    color: theme.base
    border.width: 1
    border.color: theme.border
    radius: theme.compactRadius
    focus: true

    Keys.onEscapePressed: slider.close()

    SettingsSlider {
        objectName: "volumeSlider"
        anchors.fill: parent
        anchors.margins: 8
        from: 0
        to: slider.maximum
        stepSize: 1
        value: slider.value
        focus: true
        onMoved: slider.userSetValue(Math.round(value))
    }
}
