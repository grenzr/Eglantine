// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts

Rectangle {
    id: root

    readonly property var players: controllers.players
    readonly property int visiblePlayers: {
        let count = 0;
        for (let i = 0; i < players.length; ++i) {
            if (players[i].visible) {
                ++count;
            }
        }
        return count;
    }

    implicitWidth: Math.max(760, content.implicitWidth + 24)
    implicitHeight: content.implicitHeight + 24
    color: theme.window

    readonly property var playerLabels: [
        qsTranslate("QtControllerSelectorDialog", "P1"),
        qsTranslate("QtControllerSelectorDialog", "P2"),
        qsTranslate("QtControllerSelectorDialog", "P3"),
        qsTranslate("QtControllerSelectorDialog", "P4"),
        qsTranslate("QtControllerSelectorDialog", "P5"),
        qsTranslate("QtControllerSelectorDialog", "P6"),
        qsTranslate("QtControllerSelectorDialog", "P7"),
        qsTranslate("QtControllerSelectorDialog", "P8")
    ]

    component GroupFrame: Rectangle {
        id: frame

        property string title
        property bool checkable: false
        property bool checked: true
        default property alias content: frameRow.data

        signal toggled(bool checked)

        implicitWidth: Math.max(frameRow.implicitWidth, header.implicitWidth) + 20
        implicitHeight: header.implicitHeight + frameRow.implicitHeight + 24
        radius: theme.controlRadius
        color: theme.window
        border.width: 1
        border.color: theme.border

        SettingsCheckBox {
            id: header
            x: 10
            y: 8
            visible: frame.checkable
            text: frame.title
            checked: frame.checked
            onToggled: frame.toggled(checked)
        }

        Text {
            x: 10
            y: 8
            visible: !frame.checkable
            text: frame.title
            color: theme.text
            font.pixelSize: theme.fontSize
            font.bold: true
        }

        RowLayout {
            id: frameRow
            x: 10
            y: header.y + header.implicitHeight + 8
            width: frame.width - 20
            spacing: 8
        }
    }

    ColumnLayout {
        id: content
        anchors.fill: parent
        anchors.margins: 12
        spacing: 16

        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            spacing: 6

            Text {
                Layout.preferredWidth: 70
                Layout.preferredHeight: 70
                text: qsTranslate("QtControllerSelectorDialog", "Supported Controller Types:")
                color: theme.text
                font.pixelSize: theme.fontSize
                wrapMode: Text.WordWrap
                verticalAlignment: Text.AlignVCenter
            }

            Repeater {
                model: controllers.supportedIcons

                delegate: Image {
                    required property string modelData
                    Layout.preferredWidth: 70
                    Layout.preferredHeight: 70
                    source: modelData
                    fillMode: Image.PreserveAspectFit
                    smooth: true
                }
            }

            ColumnLayout {
                Layout.preferredWidth: 70
                Layout.preferredHeight: 70
                spacing: 2

                Text {
                    Layout.alignment: Qt.AlignHCenter
                    text: qsTranslate("QtControllerSelectorDialog", "Players:")
                    color: theme.text
                    font.pixelSize: theme.fontSize
                }

                Text {
                    objectName: "playersSupportedLabel"
                    Layout.alignment: Qt.AlignHCenter
                    text: controllers.playersSupported
                    color: theme.text
                    font.pixelSize: theme.fontSize + 6
                    font.bold: true
                }
            }
        }

        GridLayout {
            Layout.alignment: Qt.AlignHCenter
            columns: Math.min(4, Math.max(1, root.visiblePlayers))
            columnSpacing: 25
            rowSpacing: 25

            Repeater {
                model: 8

                delegate: ColumnLayout {
                    id: playerColumn

                    required property int index
                    readonly property var player: root.players[index]

                    visible: player.visible
                    enabled: player.enabled
                    spacing: 5
                    Layout.alignment: Qt.AlignTop

                    Rectangle {
                        objectName: "player" + (playerColumn.index + 1) + "Frame"
                        Layout.preferredWidth: 100
                        Layout.preferredHeight: 100
                        Layout.alignment: Qt.AlignHCenter
                        radius: theme.controlRadius
                        color: playerMouse.containsMouse ? theme.alternateBase : theme.base
                        opacity: playerColumn.enabled ? 1 : theme.disabledOpacity
                        border.width: playerColumn.player.connected ? 2 : 1
                        border.color: playerColumn.player.connected
                                          ? (playerColumn.player.hasBorder
                                             ? playerColumn.player.border : theme.highlight)
                                          : theme.border

                        Text {
                            x: 6
                            y: 4
                            text: playerColumn.player.connected ? "\u2713" : ""
                            color: theme.highlight
                            font.pixelSize: theme.fontSize
                            font.bold: true
                        }

                        Image {
                            anchors.fill: parent
                            anchors.margins: 14
                            anchors.bottomMargin: 22
                            visible: playerColumn.player.icon.length > 0
                            source: playerColumn.player.icon
                            fillMode: Image.PreserveAspectFit
                            smooth: true
                        }

                        Text {
                            anchors.centerIn: parent
                            anchors.verticalCenterOffset: -6
                            visible: playerColumn.player.icon.length === 0
                            text: root.playerLabels[playerColumn.index]
                            color: theme.text
                            font.pixelSize: theme.fontSize + 8
                            font.bold: true
                        }

                        Row {
                            anchors.horizontalCenter: parent.horizontalCenter
                            anchors.bottom: parent.bottom
                            anchors.bottomMargin: 8
                            spacing: 6

                            Repeater {
                                model: playerColumn.player.leds

                                delegate: Rectangle {
                                    required property bool modelData
                                    width: 10
                                    height: 10
                                    radius: 2
                                    color: modelData ? theme.highlight : "transparent"
                                    border.width: 1
                                    border.color: theme.border
                                }
                            }
                        }

                        MouseArea {
                            id: playerMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: controllers.togglePlayer(playerColumn.index,
                                                                !playerColumn.player.connected)
                        }
                    }

                    Text {
                        Layout.maximumWidth: 150
                        Layout.alignment: Qt.AlignHCenter
                        visible: text.length > 0
                        text: playerColumn.player.explain
                        color: theme.text
                        font.pixelSize: theme.fontSize
                        wrapMode: Text.WordWrap
                        horizontalAlignment: Text.AlignHCenter
                    }

                    SettingsComboBox {
                        objectName: "player" + (playerColumn.index + 1) + "Emulated"
                        Layout.preferredWidth: 150
                        options: playerColumn.player.emulatedNames.map(function(name) {
                            return { text: name };
                        })
                        currentIndex: playerColumn.player.emulatedIndex
                        onActivated: function(index) {
                            controllers.setEmulatedIndex(playerColumn.index, index);
                        }
                    }

                    SettingsComboBox {
                        Layout.preferredWidth: 150
                        options: [{ text: qsTranslate("QtControllerSelectorDialog", "Use Current Config") }]
                        currentIndex: 0
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 10

            GroupFrame {
                Layout.alignment: Qt.AlignBottom
                title: qsTranslate("QtControllerSelectorDialog", "Console Mode")

                SettingsRadioButton {
                    objectName: "dockedRadio"
                    text: qsTranslate("QtControllerSelectorDialog", "Docked")
                    enabled: controllers.dockedEnabled
                    checked: controllers.docked
                    onClicked: controllers.docked = true
                }

                SettingsRadioButton {
                    objectName: "handheldRadio"
                    text: qsTranslate("QtControllerSelectorDialog", "Handheld")
                    enabled: controllers.dockedEnabled
                    checked: !controllers.docked
                    onClicked: controllers.docked = false
                }
            }

            GroupFrame {
                objectName: "vibrationGroup"
                Layout.alignment: Qt.AlignBottom
                title: qsTranslate("QtControllerSelectorDialog", "Vibration")
                checkable: true
                checked: controllers.vibrationEnabled
                onToggled: function(checked) { controllers.vibrationEnabled = checked; }

                SettingsButton {
                    enabled: controllers.vibrationEnabled
                    text: qsTranslate("QtControllerSelectorDialog", "Configure")
                    onClicked: controllers.configureVibration()
                }
            }

            GroupFrame {
                objectName: "motionGroup"
                Layout.alignment: Qt.AlignBottom
                title: qsTranslate("QtControllerSelectorDialog", "Motion")
                checkable: true
                checked: controllers.motionEnabled
                onToggled: function(checked) { controllers.motionEnabled = checked; }

                SettingsButton {
                    enabled: controllers.motionEnabled
                    text: qsTranslate("QtControllerSelectorDialog", "Configure")
                    onClicked: controllers.configureMotionTouch()
                }
            }

            GroupFrame {
                Layout.alignment: Qt.AlignBottom
                title: qsTranslate("QtControllerSelectorDialog", "Profiles")

                SettingsButton {
                    text: qsTranslate("QtControllerSelectorDialog", "Create")
                    onClicked: controllers.configureInputProfiles()
                }
            }

            GridLayout {
                Layout.alignment: Qt.AlignBottom
                columns: 9
                rowSpacing: 4
                columnSpacing: 6

                Text {
                    text: qsTranslate("QtControllerSelectorDialog", "Controllers")
                    color: theme.text
                    font.pixelSize: theme.fontSize
                }

                Repeater {
                    model: 8

                    delegate: Text {
                        required property int index
                        Layout.alignment: Qt.AlignHCenter
                        visible: root.players[index].connectedBoxVisible
                        text: index + 1
                        color: theme.text
                        font.pixelSize: theme.fontSize
                    }
                }

                Text {
                    text: qsTranslate("QtControllerSelectorDialog", "Connected")
                    color: theme.text
                    font.pixelSize: theme.fontSize
                }

                Repeater {
                    model: 8

                    delegate: SettingsCheckBox {
                        required property int index
                        objectName: "player" + (index + 1) + "Connected"
                        Layout.alignment: Qt.AlignHCenter
                        visible: root.players[index].connectedBoxVisible
                        enabled: root.players[index].enabled
                        checked: root.players[index].connected
                        onClicked: {
                            controllers.togglePlayer(index, checked);
                            checked = Qt.binding(function() {
                                return root.players[index].connected;
                            });
                        }
                    }
                }
            }

            Item {
                Layout.fillWidth: true
            }

            ColumnLayout {
                Layout.alignment: Qt.AlignBottom
                spacing: 6

                Text {
                    objectName: "errorLabel"
                    Layout.alignment: Qt.AlignRight
                    opacity: controllers.errorVisible ? 1 : 0
                    text: qsTranslate("QtControllerSelectorDialog", "Not enough controllers")
                    color: theme.error
                    font.pixelSize: theme.fontSize
                }

                RowLayout {
                    spacing: 8

                    SettingsButton {
                        objectName: "okButton"
                        text: qsTr("OK")
                        enabled: controllers.parametersMet
                        onClicked: controllers.acceptConfiguration()
                    }

                    SettingsButton {
                        objectName: "cancelButton"
                        text: qsTr("Cancel")
                        onClicked: dialog.reject()
                    }
                }
            }
        }
    }
}
