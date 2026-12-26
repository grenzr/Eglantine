// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

Item {
    id: debugRoot

    Row {
        id: tabBar

        x: 12
        y: 12
        spacing: 4

        Repeater {
            model: page.mcpAvailable
                   ? [qsTr("Debug"), qsTr("CPU"), qsTr("MCP")]
                   : [qsTr("Debug"), qsTr("CPU")]

            delegate: C.Button {
                id: tabButton

                required property string modelData
                required property int index

                implicitWidth: Math.max(76, contentItem.implicitWidth + 28)
                implicitHeight: 30
                padding: 0
                hoverEnabled: true
                text: modelData

                onClicked: page.currentTab = index

                background: Rectangle {
                    radius: 6
                    color: page.currentTab === tabButton.index
                           ? theme.highlight
                           : (tabButton.hovered ? theme.alternateBase : theme.button)
                    border.width: 1
                    border.color: page.currentTab === tabButton.index
                                  ? theme.highlight : theme.mid
                }

                contentItem: Text {
                    text: tabButton.text
                    color: page.currentTab === tabButton.index
                           ? theme.highlightedText : theme.buttonText
                    font.pixelSize: theme.fontSize
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }
        }
    }

    SettingsPage {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: tabBar.bottom
        anchors.bottom: parent.bottom

        spacing: 12

    SettingsCard {
        spacing: 8
        visible: page.currentTab === 0
        title: qsTr("Debugger")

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
                Layout.preferredWidth: 140
                Layout.maximumWidth: 140
                Layout.alignment: Qt.AlignVCenter
                text: qsTr("Port:")
                color: theme.text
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
    }

    SettingsCard {
        spacing: 8
        visible: page.currentTab === 0
        title: qsTr("Logging")

        RowLayout {
            width: parent.width
            spacing: 8

            Text {
                Layout.preferredWidth: 140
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
                Layout.preferredWidth: 140
                Layout.alignment: Qt.AlignVCenter
                text: qsTr("GPU Logging/Level")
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
        visible: page.currentTab === 0
        title: qsTr("Homebrew")

        RowLayout {
            width: parent.width
            spacing: 8

            Text {
                Layout.preferredWidth: 140
                Layout.alignment: Qt.AlignVCenter
                text: qsTr("Arguments String")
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
        visible: page.currentTab === 0
        title: qsTr("Graphics")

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
        visible: page.currentTab === 0
        title: qsTr("Advanced")

        Repeater {
            model: page.advancedRows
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
        visible: page.currentTab === 0
        title: qsTr("Debugging")

        RowLayout {
            width: parent.width
            spacing: 8

            Text {
                Layout.preferredWidth: 140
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
                Layout.preferredWidth: 140
                Layout.maximumWidth: 140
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
                Layout.preferredWidth: 140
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

        Repeater {
            model: page.debuggingRows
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
            visible: page.showResetRenHdrum
            enabled: page.resetRenHdrumEnabled
            text: qsTr("Reset RenHDrum warning")
            toolTip: qsTr("Resets the no-controller warning's escalation streak: the next time the HD Rumble dialog warns about a missing compatible controller, its acknowledgement button counts down 10 s again instead of being instantly clickable.")
            tooltipHost: debugRoot
            onClicked: page.resetRenHdrumWarning()
        }
    }

    Text {
        visible: page.currentTab === 0
        width: parent ? parent.width : 0
        text: qsTr("**This will be reset automatically when Eglantine closes.")
        color: theme.text
        font.pixelSize: theme.fontSize
        wrapMode: Text.WordWrap
    }

    SettingsCard {
        spacing: 8
        visible: page.currentTab === 1
        title: qsTr("Toggle CPU Optimizations")

        Text {
            width: parent.width
            text: qsTr("<b>For debugging only.</b><br/>If you're not sure what these do, keep all of these enabled.<br/>These settings, when disabled, only take effect when CPU Debugging is enabled.")
            textFormat: Text.RichText
            color: theme.text
            font.pixelSize: theme.fontSize
            wrapMode: Text.WordWrap
        }

        Repeater {
            model: page.cpuRows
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

    Text {
        visible: page.currentTab === 1
        width: parent ? parent.width : 0
        text: qsTr("CPU settings are available only when game is not running.")
        color: theme.text
        font.pixelSize: theme.fontSize
        wrapMode: Text.WordWrap
    }

    SettingsCard {
        spacing: 8
        visible: page.currentTab === 2
        title: qsTr("MCP Server")

        Text {
            width: parent.width
            text: qsTr("A local server that lets AI agents and scripts drive and inspect the emulator (Model Context Protocol). The default listen address, 127.0.0.1, accepts programs on this computer only; 0.0.0.0 accepts connections from other devices on your network. With 0.0.0.0, set a Token unless you trust everyone on the network.")
            color: theme.text
            font.pixelSize: theme.fontSize
            wrapMode: Text.WordWrap
        }

        SettingsCheckBox {
            width: parent.width
            text: qsTr("Enable MCP Server")
            checked: page.mcpEnabled
            onToggled: page.mcpEnabled = checked
        }

        ColumnLayout {
            width: parent.width
            enabled: page.mcpEnabled
            spacing: 8

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Text {
                    Layout.preferredWidth: 130
                    Layout.alignment: Qt.AlignVCenter
                    text: qsTr("Listen address:")
                    color: page.mcpEnabled ? theme.text : theme.disabledText
                    font.pixelSize: theme.fontSize
                }

                SettingsTextField {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    placeholderText: "127.0.0.1"
                    text: page.mcpBindAddress
                    toolTip: qsTr("Address the MCP server listens on. 127.0.0.1 (default) accepts this computer only; 0.0.0.0 accepts other devices on your network; a specific local IP accepts only that interface.")
                    tooltipHost: debugRoot
                    onTextEdited: page.mcpBindAddress = text
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Text {
                    Layout.preferredWidth: 130
                    Layout.maximumWidth: 130
                    Layout.alignment: Qt.AlignVCenter
                    text: qsTr("Port:")
                    color: page.mcpEnabled ? theme.text : theme.disabledText
                    font.pixelSize: theme.fontSize
                }

                SettingsSpinBox {
                    Layout.preferredWidth: 160
                    Layout.maximumWidth: 160
                    from: 1
                    to: 65535
                    value: page.mcpPort
                    onValueModified: function(value) {
                        page.mcpPort = value;
                    }
                }

                Item {
                    Layout.fillWidth: true
                }
            }

            SettingsCheckBox {
                Layout.fillWidth: true
                text: qsTr("Allow Writes (input, memory writes, settings)")
                checked: page.mcpAllowWrites
                onToggled: page.mcpAllowWrites = checked
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Text {
                    Layout.preferredWidth: 130
                    Layout.alignment: Qt.AlignVCenter
                    text: qsTr("Token:")
                    color: page.mcpEnabled ? theme.text : theme.disabledText
                    font.pixelSize: theme.fontSize
                }

                SettingsTextField {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    echoMode: TextInput.Password
                    placeholderText: qsTr("Optional: clients must send it as a bearer token")
                    text: page.mcpToken
                    onTextEdited: page.mcpToken = text
                }
            }
        }

        Text {
            width: parent.width
            text: qsTr("Without Allow Writes, agents can look at the emulator and boot, pause or stop games, but not send input or change memory and settings. Changes apply when you press OK.")
            color: theme.text
            font.pixelSize: theme.fontSize
            wrapMode: Text.WordWrap
        }
    }

    SettingsCard {
        spacing: 8
        visible: page.currentTab === 2
        title: qsTr("NX2 Debug Server")

        Text {
            width: parent.width
            text: qsTr("Starts the live debug server (screenshots, log tail, frame captures, shader rejects, memory reads and input; adapter tools/nx2/debug_mcp.py) on the address and port below each time a game starts. 127.0.0.1 accepts this computer only; 0.0.0.0 accepts other devices on your network. EDEN_NX2_DEBUG_SERVER, when set, takes precedence. Applies at the next game start.")
            color: theme.text
            font.pixelSize: theme.fontSize
            wrapMode: Text.WordWrap
        }

        SettingsCheckBox {
            width: parent.width
            text: qsTr("Start Debug Session Automatically")
            checked: page.mcpDebugServer
            onToggled: page.mcpDebugServer = checked
        }

        ColumnLayout {
            width: parent.width
            enabled: page.mcpDebugServer
            spacing: 8

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Text {
                    Layout.preferredWidth: 130
                    Layout.alignment: Qt.AlignVCenter
                    text: qsTr("Listen address:")
                    color: page.mcpDebugServer ? theme.text : theme.disabledText
                    font.pixelSize: theme.fontSize
                }

                SettingsTextField {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    placeholderText: "127.0.0.1"
                    text: page.mcpDebugServerBindAddress
                    toolTip: qsTr("Address the debug server listens on. 127.0.0.1 (default) accepts this computer only; 0.0.0.0 accepts other devices on your network; a specific local IP accepts only that interface.")
                    tooltipHost: debugRoot
                    onTextEdited: page.mcpDebugServerBindAddress = text
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Text {
                    Layout.preferredWidth: 130
                    Layout.maximumWidth: 130
                    Layout.alignment: Qt.AlignVCenter
                    text: qsTr("Debug server port:")
                    color: page.mcpDebugServer ? theme.text : theme.disabledText
                    font.pixelSize: theme.fontSize
                }

                SettingsSpinBox {
                    Layout.preferredWidth: 160
                    Layout.maximumWidth: 160
                    from: 1
                    to: 65535
                    value: page.mcpDebugServerPort
                    onValueModified: function(value) {
                        page.mcpDebugServerPort = value;
                    }
                }

                Item {
                    Layout.fillWidth: true
                }
            }
        }
    }

    Item {
        width: 1
        height: 12
    }
    }
}
