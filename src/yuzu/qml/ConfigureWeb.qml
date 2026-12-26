// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts

SettingsPage {
    id: webRoot

    spacing: 12

    SettingsCard {
        enabled: page.webConfigEnabled
        opacity: page.webConfigEnabled ? 1 : 0.6
        title: qsTr("Eglantine Web Service")

        RowLayout {
            width: parent.width
            spacing: 8

            Text {
                Layout.preferredWidth: 90
                Layout.alignment: Qt.AlignVCenter
                text: qsTr("Username:")
                color: theme.text
                font.pixelSize: theme.fontSize
            }

            SettingsTextField {
                id: usernameField
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                maximumLength: 20
                text: page.username
                onTextEdited: page.username = text
                validator: RegularExpressionValidator {
                    regularExpression: /^.{0,20}$/
                }
            }

            Item {
                id: usernameStatus
                Layout.preferredWidth: 24
                Layout.preferredHeight: 24
                Layout.alignment: Qt.AlignVCenter

                Text {
                    anchors.centerIn: parent
                    text: page.usernameValid ? "\u2713" : "\u2717"
                    color: page.usernameValid ? theme.highlight : theme.text
                    font.pixelSize: 16
                    font.bold: true
                }

                HoverHandler {
                    id: usernameHover
                }

                SettingsToolTip {
                    host: webRoot
                    anchorItem: usernameStatus
                    active: usernameHover.hovered
                    text: page.usernameValid ? qsTr("All Good")
                                             : qsTr("Must be between 4-20 characters")
                }
            }
        }

        RowLayout {
            width: parent.width
            spacing: 8

            Text {
                Layout.preferredWidth: 90
                Layout.alignment: Qt.AlignVCenter
                text: qsTr("Token:")
                color: theme.text
                font.pixelSize: theme.fontSize
            }

            SettingsTextField {
                id: tokenField
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                maximumLength: 48
                inputMethodHints: Qt.ImhLowercaseOnly
                text: page.token
                onTextEdited: page.token = text
                validator: RegularExpressionValidator {
                    regularExpression: /^[a-z]*$/
                }
            }

            Item {
                id: tokenStatus
                Layout.preferredWidth: 24
                Layout.preferredHeight: 24
                Layout.alignment: Qt.AlignVCenter

                Text {
                    anchors.centerIn: parent
                    text: page.tokenValid ? "\u2713" : "\u2717"
                    color: page.tokenValid ? theme.highlight : theme.text
                    font.pixelSize: 16
                    font.bold: true
                }

                HoverHandler {
                    id: tokenHover
                }

                SettingsToolTip {
                    host: webRoot
                    anchorItem: tokenStatus
                    active: tokenHover.hovered
                    text: page.tokenValid ? qsTr("All Good")
                                          : qsTr("Must be 48 characters, and lowercase a-z")
                }
            }
        }

        RowLayout {
            width: parent.width
            spacing: 8

            Item {
                Layout.fillWidth: true
            }

            SettingsButton {
                text: qsTr("Generate")
                onClicked: page.generateToken()
            }

            Item {
                Layout.preferredWidth: 24
            }
        }
    }

    Text {
        visible: !page.webConfigEnabled
        width: parent.width
        text: qsTr("Web Service configuration can only be changed when a public room isn't being hosted.")
        color: theme.disabledText
        font.pixelSize: theme.fontSize
        wrapMode: Text.WordWrap
    }

    SettingsCard {
        visible: page.discordAvailable
        title: qsTr("Discord Presence")

        SettingsCheckBox {
            width: parent.width
            text: qsTr("Show Current Game in your Discord Status")
            checked: page.discordPresence
            onToggled: page.discordPresence = checked
        }
    }

    SettingsCard {
        title: qsTr("SteamGridDB")

        Text {
            width: parent.width
            text: qsTr("Used to find game banners and icons. Create a free key on the <a href=\"https://www.steamgriddb.com/profile/preferences/api\">SteamGridDB API preferences</a> page.")
            textFormat: Text.RichText
            color: theme.text
            linkColor: theme.highlight
            font.pixelSize: theme.fontSize
            wrapMode: Text.WordWrap
            onLinkActivated: function(link) {
                Qt.openUrlExternally(link);
            }
        }

        RowLayout {
            width: parent.width
            spacing: 8

            Text {
                Layout.preferredWidth: 90
                Layout.alignment: Qt.AlignVCenter
                text: qsTr("API key:")
                color: theme.text
                font.pixelSize: theme.fontSize
            }

            SettingsTextField {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                echoMode: TextInput.Password
                text: page.steamgriddbKey
                onTextEdited: page.steamgriddbKey = text
            }
        }
    }

    Item {
        width: 1
        height: 12
    }
}
