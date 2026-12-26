// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts

SettingsPage {
    id: gpuRoot

    spacing: 12

    SettingsCard {
        title: qsTr("GPU Vendor")

        RowLayout {
            id: vendorRow
            width: parent.width
            spacing: 12

            Text {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                Layout.alignment: Qt.AlignVCenter
                text: qsTr("Show recommendations for:")
                color: theme.text
                font.pixelSize: theme.fontSize
                wrapMode: Text.WordWrap
            }

            SettingsComboBox {
                id: vendorCombo
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                options: page.vendorOptions
                currentIndex: page.currentVendorIndex
                onActivated: function(index) {
                    page.currentVendorIndex = index;
                }
            }

            HoverHandler {
                id: vendorHover
            }

            SettingsToolTip {
                host: gpuRoot
                anchorItem: vendorRow
                active: vendorHover.hovered
                text: qsTr("Pick another vendor to compare its flags. Ticked flags of every vendor are saved together.")
            }
        }
    }

    Repeater {
        model: page.pages
        delegate: PerformanceVendorPage {
            required property var modelData
            required property int index
            width: parent.width
            vendorPage: modelData
            openSwitchesToolTip: page.openSwitchesToolTip
            visible: index === page.currentVendorIndex
            onOpenSwitchesRequested: page.openSwitchesFile()
        }
    }

    Item {
        width: 1
        height: 12
    }
}
