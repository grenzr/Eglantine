// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts

SettingsPage {
    id: mcpRoot

    spacing: 12

    SettingsCard {
        spacing: 8
        title: qsTr("MCP Server")
        subtitle: qsTr("A local server that lets AI agents and scripts drive and inspect the emulator (Model Context Protocol). 127.0.0.1 accepts this computer only; 0.0.0.0 accepts connections from other devices on your network (set a Token if exposed).")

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
                    Layout.preferredWidth: 140
                    Layout.maximumWidth: 140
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
                    tooltipHost: mcpRoot
                    onTextEdited: page.mcpBindAddress = text
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Text {
                    Layout.preferredWidth: 140
                    Layout.maximumWidth: 140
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
                    Layout.preferredWidth: 140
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
            color: theme.disabledText
            font.pixelSize: Math.max(11, theme.fontSize - 1)
            wrapMode: Text.WordWrap
        }
    }

    SettingsCard {
        spacing: 8
        title: qsTr("NX2 Debug Server")
        subtitle: qsTr("Starts the live debug server (screenshots, log tail, frame captures, shader rejects, memory reads and input; adapter tools/nx2/debug_mcp.py) each time a game starts. EDEN_NX2_DEBUG_SERVER, when set, takes precedence.")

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
                    Layout.preferredWidth: 140
                    Layout.maximumWidth: 140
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
                    tooltipHost: mcpRoot
                    onTextEdited: page.mcpDebugServerBindAddress = text
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Text {
                    Layout.preferredWidth: 140
                    Layout.maximumWidth: 140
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
