// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts

SettingsPage {
    id: debugRoot

    spacing: 12

    SettingsCard {
        spacing: 8
        title: qsTr("Logging")
        subtitle: qsTr("Options marked (session only) reset automatically when Eglantine closes.")

        RowLayout {
            width: parent.width
            spacing: 8

            Text {
                Layout.preferredWidth: 150
                Layout.alignment: Qt.AlignVCenter
                text: qsTr("Global Log Filter")
                color: theme.text
                font.pixelSize: theme.fontSize
            }

            SettingsTextField {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                text: page.logFilter
                onTextEdited: page.logFilter = text
            }
        }

        RowLayout {
            width: parent.width
            spacing: 8

            Text {
                Layout.preferredWidth: 150
                Layout.alignment: Qt.AlignVCenter
                text: qsTr("GPU Logging Level")
                color: page.runtimeLock ? theme.text : theme.disabledText
                font.pixelSize: theme.fontSize
            }

            SettingsComboBox {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                enabled: page.runtimeLock
                options: [
                    { text: qsTr("Off") },
                    { text: qsTr("Errors") },
                    { text: qsTr("Standard") },
                    { text: qsTr("Verbose") },
                    { text: qsTr("All") }
                ]
                currentIndex: page.gpuLogLevel
                toolTip: qsTr("Detail level for GPU logs. Off disables logging entirely.")
                tooltipHost: debugRoot
                onActivated: function(index) {
                    page.gpuLogLevel = index;
                }
            }
        }

        Repeater {
            model: page.loggingRows
            delegate: SettingsCheckBox {
                required property var modelData

                width: parent ? parent.width : 0
                text: modelData.label
                toolTip: modelData.toolTip
                tooltipHost: debugRoot
                checked: modelData.checked
                enabled: modelData.enabled
                visible: modelData.visible
                onToggled: modelData.checked = checked
            }
        }

        SettingsButton {
            text: qsTr("Open Log Location")
            onClicked: page.openLogLocation()
        }
    }

    SettingsCard {
        spacing: 8
        title: qsTr("Debugger & Homebrew")

        Repeater {
            model: page.debuggerRows
            delegate: SettingsCheckBox {
                required property var modelData

                width: parent ? parent.width : 0
                text: modelData.label
                toolTip: modelData.toolTip
                tooltipHost: debugRoot
                checked: modelData.checked
                enabled: modelData.enabled
                visible: modelData.visible
                onToggled: modelData.checked = checked
            }
        }

        RowLayout {
            width: parent.width
            spacing: 8

            Text {
                Layout.preferredWidth: 150
                Layout.maximumWidth: 150
                Layout.alignment: Qt.AlignVCenter
                text: qsTr("GDB Stub Port:")
                color: page.gdbStubRow !== null && page.gdbStubRow.checked
                       ? theme.text : theme.disabledText
                font.pixelSize: theme.fontSize
            }

            SettingsSpinBox {
                Layout.preferredWidth: 160
                Layout.maximumWidth: 160
                from: 1024
                to: 65535
                value: page.gdbPort
                enabled: page.gdbStubRow !== null && page.gdbStubRow.checked
                onValueModified: function(value) {
                    page.gdbPort = value;
                }
            }

            Item {
                Layout.fillWidth: true
            }
        }

        RowLayout {
            width: parent.width
            spacing: 8

            Text {
                Layout.preferredWidth: 150
                Layout.alignment: Qt.AlignVCenter
                text: qsTr("Homebrew Arguments:")
                color: page.runtimeLock ? theme.text : theme.disabledText
                font.pixelSize: theme.fontSize
            }

            SettingsTextField {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                enabled: page.runtimeLock
                text: page.programArgs
                onTextEdited: page.programArgs = text
            }
        }
    }

    SettingsCard {
        spacing: 8
        title: qsTr("Graphics Debugging")

        Repeater {
            model: page.graphicsRows
            delegate: SettingsCheckBox {
                required property var modelData

                width: parent ? parent.width : 0
                text: modelData.label
                toolTip: modelData.toolTip
                tooltipHost: debugRoot
                checked: modelData.checked
                enabled: modelData.enabled
                visible: modelData.visible
                onToggled: modelData.checked = checked
            }
        }
    }

    SettingsCard {
        spacing: 8
        title: qsTr("Emulation & Hardware")

        Repeater {
            model: page.emulationRows
            delegate: SettingsCheckBox {
                required property var modelData

                width: parent ? parent.width : 0
                text: modelData.label
                toolTip: modelData.toolTip
                tooltipHost: debugRoot
                checked: modelData.checked
                enabled: modelData.enabled
                visible: modelData.visible
                onToggled: modelData.checked = checked
            }
        }

        RowLayout {
            width: parent.width
            spacing: 8

            Text {
                Layout.preferredWidth: 150
                Layout.maximumWidth: 150
                Layout.alignment: Qt.AlignVCenter
                text: qsTr("Debug Knobs:")
                color: theme.text
                font.pixelSize: theme.fontSize
            }

            SettingsSpinBox {
                Layout.preferredWidth: 160
                Layout.maximumWidth: 160
                from: 0
                to: 65535
                value: page.debugKnobs
                toolTip: qsTr("Bitmask for quick development toggles")
                tooltipHost: debugRoot
                onValueModified: function(value) {
                    page.debugKnobs = value;
                }
            }

            Item {
                Layout.fillWidth: true
            }
        }

        RowLayout {
            width: parent.width
            spacing: 8

            Text {
                Layout.preferredWidth: 150
                Layout.alignment: Qt.AlignVCenter
                text: qsTr("Battery Serial:")
                color: theme.text
                font.pixelSize: theme.fontSize
            }

            SettingsTextField {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                text: page.serialBattery
                onTextEdited: page.serialBattery = text
            }
        }

        RowLayout {
            width: parent.width
            spacing: 8

            Text {
                Layout.preferredWidth: 150
                Layout.alignment: Qt.AlignVCenter
                text: qsTr("Unit Serial:")
                color: theme.text
                font.pixelSize: theme.fontSize
            }

            SettingsTextField {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                text: page.serialUnit
                onTextEdited: page.serialUnit = text
            }
        }

        SettingsButton {
            visible: page.showResetRenHdrum
            enabled: page.resetRenHdrumEnabled
            text: qsTr("Reset RenHDrum warning")
            toolTip: qsTr("Resets the no-controller warning's escalation streak: the next time the HD Rumble dialog warns about a missing compatible controller, its acknowledgement button counts down 10 s again instead of being instantly clickable.")
            tooltipHost: debugRoot
            onClicked: page.resetRenHdrumWarning()
        }
    }

    Item {
        width: 1
        height: 12
    }
}
