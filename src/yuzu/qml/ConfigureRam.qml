// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts

SettingsPage {
    id: ramRoot

    spacing: 12

    SettingsCard {
        title: qsTr("General")

        Repeater {
            model: page.generalRows
            delegate: SettingRow {
                required property var modelData
                row: modelData
            }
        }
    }

    SettingsCard {
        visible: page.canConfigureJit
        title: qsTr("Cache")

        RowLayout {
            id: presetRow
            width: parent.width
            spacing: 12

            Text {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                Layout.alignment: Qt.AlignVCenter
                text: qsTr("JIT code cache size per core")
                color: theme.text
                font.pixelSize: theme.fontSize
                wrapMode: Text.WordWrap
            }

            SettingsComboBox {
                id: presetCombo
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                enabled: page.jitEditable
                options: page.jitPresetOptions
                currentIndex: page.jitPresetIndex
                onActivated: function(index) {
                    page.jitPresetIndex = index;
                }
            }

            HoverHandler {
                id: presetHover
            }

            SettingsToolTip {
                host: ramRoot
                anchorItem: presetRow
                active: presetHover.hovered
                text: page.jitPresetToolTip
            }
        }

        RowLayout {
            id: customRow
            visible: page.jitCustomVisible
            width: parent.width
            spacing: 12

            Text {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                Layout.alignment: Qt.AlignVCenter
                text: qsTr("Custom size per core")
                color: theme.text
                font.pixelSize: theme.fontSize
                wrapMode: Text.WordWrap
            }

            SettingsSpinBox {
                id: customSize
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                enabled: page.jitEditable
                from: page.jitCustomMinimum
                to: page.jitCustomMaximum
                value: page.jitCustomSize
                suffix: qsTr(" MiB")
                onValueModified: function(value) {
                    page.jitCustomSize = value;
                }
            }
        }

        RowLayout {
            id: budgetRow
            width: parent.width
            spacing: 12

            Text {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                Layout.alignment: Qt.AlignVCenter
                text: qsTr("JIT code cache budget")
                color: theme.text
                font.pixelSize: theme.fontSize
                wrapMode: Text.WordWrap
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                implicitHeight: 30
                radius: 8
                color: theme.window
                border.width: 1
                border.color: theme.midlight

                Text {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    text: page.jitBudgetText
                    color: theme.disabledText
                    font.pixelSize: theme.fontSize
                    elide: Text.ElideRight
                }
            }

            HoverHandler {
                id: budgetHover
            }

            SettingsToolTip {
                host: ramRoot
                anchorItem: budgetRow
                active: budgetHover.hovered
                text: page.jitBudgetToolTip
            }
        }
    }

    Item {
        width: 1
        height: 12
    }
}
