// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts

Rectangle {
    id: root

    readonly property var groups: {
        const result = [];
        const fields = panning.values;
        for (let i = 0; i < fields.length; ++i) {
            const last = result.length > 0 ? result[result.length - 1] : null;
            if (last && last.title === fields[i].group) {
                last.fields.push(i);
            } else {
                result.push({ title: fields[i].group, toolTip: fields[i].groupToolTip, fields: [i] });
            }
        }
        return result;
    }

    implicitWidth: 560
    implicitHeight: 360
    color: theme.window
    focus: true

    Keys.onEscapePressed: dialog.reject()
    Keys.onReturnPressed: panning.confirm()
    Keys.onEnterPressed: panning.confirm()

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 10

        SettingsCheckBox {
            objectName: "enableCheckBox"
            Layout.fillWidth: true
            text: qsTr("Enable mouse panning")
            toolTip: qsTr("Can be toggled via a hotkey. Default hotkey is Ctrl + F9")
            tooltipHost: root
            checked: panning.panningEnabled
            onToggled: panning.panningEnabled = checked
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Repeater {
                model: root.groups

                delegate: SettingsCard {
                    id: groupCard

                    required property var modelData

                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignTop
                    title: modelData.title

                    HoverHandler {
                        id: groupHover
                    }

                    SettingsToolTip {
                        host: root
                        anchorItem: groupCard
                        active: groupHover.hovered && groupCard.modelData.toolTip.length > 0
                        text: groupCard.modelData.toolTip
                    }

                    Repeater {
                        model: groupCard.modelData.fields

                        delegate: ColumnLayout {
                            id: fieldColumn

                            required property int modelData
                            readonly property var field: panning.values[modelData]

                            width: parent ? parent.width : 0
                            spacing: 4

                            Text {
                                text: fieldColumn.field.label
                                color: theme.text
                                font.pixelSize: theme.fontSize
                            }

                            SettingsSpinBox {
                                Layout.fillWidth: true
                                from: fieldColumn.field.minimum
                                to: fieldColumn.field.maximum
                                value: fieldColumn.field.value
                                suffix: qsTr("%")
                                onValueModified: function(value) {
                                    panning.setValue(fieldColumn.modelData, value);
                                }
                            }
                        }
                    }
                }
            }
        }

        Text {
            objectName: "warningLabel"
            Layout.fillWidth: true
            visible: panning.warning.length > 0
            text: panning.warning
            color: theme.text
            font.pixelSize: theme.fontSize
            wrapMode: Text.WordWrap
        }

        Item {
            Layout.fillHeight: true
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            SettingsButton {
                objectName: "defaultButton"
                text: qsTr("Default")
                onClicked: panning.restoreDefaults()
            }

            Item {
                Layout.fillWidth: true
            }

            SettingsButton {
                objectName: "okButton"
                text: qsTr("OK")
                onClicked: panning.confirm()
            }

            SettingsButton {
                objectName: "cancelButton"
                text: qsTr("Cancel")
                onClicked: dialog.reject()
            }
        }
    }
}
