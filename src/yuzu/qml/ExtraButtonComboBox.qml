// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts

SettingsComboBox {
    options: [
        { text: qsTr("Default") },
        { text: qsTr("A") },
        { text: qsTr("B") },
        { text: qsTr("X") },
        { text: qsTr("Y") },
        { text: qsTr("L") },
        { text: qsTr("R") },
        { text: qsTr("ZL") },
        { text: qsTr("ZR") },
        { text: qsTr("Plus (+)") },
        { text: qsTr("Minus (-)") },
        { text: qsTr("Left stick click") },
        { text: qsTr("Right stick click") },
        { text: qsTr("D-pad up") },
        { text: qsTr("D-pad down") },
        { text: qsTr("D-pad left") },
        { text: qsTr("D-pad right") },
        { text: qsTr("SL") },
        { text: qsTr("SR") },
        { text: qsTr("Custom chord") },
        { text: qsTr("Toggle both Joy-Con motion") },
        { text: qsTr("Cycle mouse sensitivity") },
        { text: qsTr("Right Joy-Con mouse mode") },
        { text: qsTr("Switch mouse hand") }
    ]
}
