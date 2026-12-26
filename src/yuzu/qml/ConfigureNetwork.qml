// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts

SettingsPage {
    spacing: 12

    SettingsCard {
        title: qsTr("General")

        RowLayout {
            width: parent.width
            spacing: 8

            Text {
                Layout.preferredWidth: 120
                Layout.alignment: Qt.AlignVCenter
                text: qsTr("Network Interface")
                color: theme.text
                font.pixelSize: theme.fontSize
            }

            SettingsComboBox {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                enabled: page.interfaceEnabled
                options: page.interfaces
                currentIndex: page.currentInterfaceIndex
                onActivated: function(index) {
                    page.currentInterfaceIndex = index;
                }
            }
        }

        SettingsCheckBox {
            width: parent.width
            text: qsTr("Enable Airplane Mode")
            checked: page.airplaneMode
            onToggled: page.airplaneMode = checked
        }
    }

    Item {
        width: 1
        height: 12
    }
}
