// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

Rectangle {
    id: root

    implicitWidth: 640
    implicitHeight: 560
    color: theme.window
    focus: true

    Keys.onEscapePressed: {
        if (savePopup.visible) {
            savePopup.close();
        } else {
            dialog.reject();
        }
    }

    component ToolButton: SettingsButton {
        implicitWidth: 30
        implicitHeight: 28
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 8

        Text {
            Layout.fillWidth: true
            text: qsTr("Changes apply immediately while a game is running.")
            color: theme.text
            font.pixelSize: theme.fontSize
            wrapMode: Text.WordWrap
        }

        SettingsCheckBox {
            objectName: "enablePostProcessing"
            text: qsTr("Enable post-processing")
            checked: fx.effectsEnabled
            onToggled: fx.effectsEnabled = checked
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 6

            Text {
                text: qsTr("Preset:")
                color: theme.text
                font.pixelSize: theme.fontSize
            }

            SettingsComboBox {
                objectName: "presetCombo"
                Layout.fillWidth: true
                options: fx.presets
                currentIndex: fx.presetIndex
                toolTip: fx.presetIndex >= 0 && fx.presetIndex < fx.presets.length
                         ? (fx.presets[fx.presetIndex].toolTip || "") : ""
                tooltipHost: root
                onActivated: function(index) { fx.presetIndex = index; }
            }

            SettingsButton {
                objectName: "applyPresetButton"
                text: qsTr("Apply")
                onClicked: fx.applyPreset()
            }

            SettingsButton {
                objectName: "resetPresetButton"
                text: qsTr("Reset Values")
                toolTip: qsTr("Return every effect to the values the preset ships with.")
                tooltipHost: root
                onClicked: fx.resetPresetValues()
            }

            SettingsButton {
                objectName: "savePresetButton"
                text: qsTr("Save As...")
                onClicked: {
                    presetName.text = "";
                    savePopup.open();
                    presetName.forceActiveFocus();
                }
            }

            SettingsButton {
                objectName: "clearChainButton"
                text: qsTr("Clear")
                toolTip: qsTr("Remove every effect in use and deselect the preset.")
                tooltipHost: root
                onClicked: fx.clearChain()
            }
        }

        Text {
            objectName: "presetStatus"
            Layout.fillWidth: true
            text: fx.presetStatus
            color: theme.text
            font.pixelSize: theme.fontSize
            wrapMode: Text.WordWrap
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            radius: theme.compactRadius
            color: theme.base
            border.width: 1
            border.color: theme.border
            clip: true

            Text {
                anchors.fill: parent
                anchors.margins: 12
                visible: !fx.hasUsableEffects
                text: qsTr("No usable ReShade FX effects were found. Place .fx files in the post_shaders folder.")
                color: theme.text
                font.pixelSize: theme.fontSize
                wrapMode: Text.WordWrap
            }

            Flickable {
                id: slotFlick
                anchors.fill: parent
                anchors.margins: 6
                visible: fx.hasUsableEffects
                contentWidth: width
                contentHeight: slotColumn.implicitHeight
                boundsBehavior: Flickable.StopAtBounds
                clip: true
                C.ScrollBar.vertical: C.ScrollBar {}

                Column {
                    id: slotColumn
                    width: slotFlick.width - 12
                    spacing: 6

                    Repeater {
                        model: fx.chain

                        delegate: Rectangle {
                            id: slotCard

                            required property var modelData
                            required property int index
                            property bool open: false

                            objectName: "fxSlot" + index
                            width: slotColumn.width
                            height: slotLayout.implicitHeight + 12
                            radius: theme.compactRadius
                            color: theme.alternateBase
                            border.width: 1
                            border.color: theme.border

                            ColumnLayout {
                                id: slotLayout
                                x: 6
                                y: 6
                                width: parent.width - 12
                                spacing: 6

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 4

                                    ToolButton {
                                        objectName: "slotToggle"
                                        text: slotCard.open ? "\u25BE" : "\u25B8"
                                        onClicked: slotCard.open = !slotCard.open
                                    }

                                    SettingsComboBox {
                                        Layout.fillWidth: true
                                        options: fx.effectOptions
                                        currentIndex: slotCard.modelData.option
                                        toolTip: slotCard.modelData.option >= 0
                                                 ? fx.effectOptions[slotCard.modelData.option].toolTip : ""
                                        tooltipHost: root
                                        onActivated: function(option) {
                                            if (option !== slotCard.modelData.option) {
                                                fx.replaceEffect(slotCard.index, option);
                                            }
                                        }
                                    }

                                    ToolButton {
                                        text: "\u25B2"
                                        enabled: slotCard.modelData.canMoveUp
                                        onClicked: fx.moveEffect(slotCard.index, -1)
                                    }

                                    ToolButton {
                                        text: "\u25BC"
                                        enabled: slotCard.modelData.canMoveDown
                                        onClicked: fx.moveEffect(slotCard.index, 1)
                                    }

                                    ToolButton {
                                        text: "\u27F2"
                                        toolTip: qsTr("Reset to defaults")
                                        tooltipHost: root
                                        onClicked: fx.resetEffect(slotCard.index)
                                    }

                                    ToolButton {
                                        text: "\u2715"
                                        onClicked: fx.removeEffect(slotCard.index)
                                    }
                                }

                                Text {
                                    Layout.fillWidth: true
                                    visible: slotCard.open && slotCard.modelData.problem.length > 0
                                    text: slotCard.modelData.problem
                                    color: theme.text
                                    font.pixelSize: theme.fontSize
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: slotCard.open ? slotCard.modelData.uniforms : []

                                    delegate: Loader {
                                        id: uniformLoader

                                        required property var modelData

                                        Layout.fillWidth: true
                                        sourceComponent: modelData.kind === "category" ? categoryRow
                                                       : modelData.kind === "check" ? checkRow
                                                       : modelData.kind === "combo" ? comboRow
                                                       : sliderRow

                                        Component {
                                            id: categoryRow

                                            Text {
                                                text: uniformLoader.modelData.label
                                                color: theme.text
                                                font.pixelSize: theme.fontSize
                                                font.bold: true
                                            }
                                        }

                                        Component {
                                            id: checkRow

                                            SettingsCheckBox {
                                                text: uniformLoader.modelData.label
                                                checked: uniformLoader.modelData.checked
                                                toolTip: uniformLoader.modelData.toolTip
                                                tooltipHost: root
                                                onToggled: fx.setToggle(slotCard.index,
                                                                        uniformLoader.modelData.name,
                                                                        checked)
                                            }
                                        }

                                        Component {
                                            id: comboRow

                                            RowLayout {
                                                spacing: 8

                                                Text {
                                                    text: uniformLoader.modelData.label
                                                    color: theme.text
                                                    font.pixelSize: theme.fontSize
                                                }

                                                SettingsComboBox {
                                                    id: choice
                                                    Layout.fillWidth: true
                                                    options: uniformLoader.modelData.options
                                                    currentIndex: uniformLoader.modelData.current
                                                    toolTip: uniformLoader.modelData.toolTip
                                                    tooltipHost: root
                                                    onActivated: function(index) {
                                                        choice.currentIndex = index;
                                                        fx.setChoice(slotCard.index,
                                                                     uniformLoader.modelData.name,
                                                                     index);
                                                    }
                                                }
                                            }
                                        }

                                        Component {
                                            id: sliderRow

                                            Column {
                                                spacing: 2

                                                Repeater {
                                                    model: uniformLoader.modelData.components

                                                    delegate: RowLayout {
                                                        id: componentRow

                                                        required property var modelData
                                                        required property int index

                                                        width: slotLayout.width
                                                        spacing: 8

                                                        Text {
                                                            Layout.preferredWidth: 180
                                                            text: componentRow.modelData.label
                                                            color: theme.text
                                                            font.pixelSize: theme.fontSize
                                                            elide: Text.ElideRight
                                                        }

                                                        SettingsSlider {
                                                            id: componentSlider
                                                            Layout.fillWidth: true
                                                            from: 0
                                                            to: componentRow.modelData.steps
                                                            stepSize: 1
                                                            value: componentRow.modelData.value

                                                            HoverHandler {
                                                                id: sliderHover
                                                            }

                                                            SettingsToolTip {
                                                                host: root
                                                                anchorItem: componentSlider
                                                                active: sliderHover.hovered
                                                                        && uniformLoader.modelData.toolTip.length > 0
                                                                text: uniformLoader.modelData.toolTip
                                                            }

                                                            onMoved: valueText.text = fx.setSlider(
                                                                slotCard.index,
                                                                uniformLoader.modelData.name,
                                                                componentRow.index,
                                                                Math.round(value))
                                                        }

                                                        Text {
                                                            id: valueText
                                                            Layout.preferredWidth: 64
                                                            horizontalAlignment: Text.AlignRight
                                                            text: componentRow.modelData.text
                                                            color: theme.text
                                                            font.pixelSize: theme.fontSize
                                                        }
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true

            SettingsButton {
                id: addButton
                objectName: "addEffectButton"
                text: qsTr("Add Effect") + "  \u25BE"
                enabled: fx.effectOptions.length > 0
                onClicked: addMenu.openAt(addButton, 0, addButton.height)
            }

            Item {
                Layout.fillWidth: true
            }

            SettingsButton {
                objectName: "closeButton"
                text: qsTr("Close")
                onClicked: dialog.reject()
            }
        }
    }

    SettingsContextMenu {
        id: addMenu
        parent: root
        entries: fx.effectOptions
        onTriggered: function(index) { fx.addEffect(index); }
    }

    C.Popup {
        id: savePopup
        parent: root
        anchors.centerIn: parent
        width: 320
        modal: true
        padding: 12
        closePolicy: C.Popup.CloseOnEscape | C.Popup.CloseOnPressOutside

        background: Rectangle {
            radius: theme.controlRadius
            color: theme.window
            border.width: 1
            border.color: theme.border
        }

        contentItem: ColumnLayout {
            spacing: 8

            Text {
                text: qsTr("Save Preset")
                color: theme.text
                font.pixelSize: theme.fontSize + 1
                font.bold: true
            }

            Text {
                text: qsTr("Preset name:")
                color: theme.text
                font.pixelSize: theme.fontSize
            }

            SettingsTextField {
                id: presetName
                objectName: "presetNameField"
                Layout.fillWidth: true
                onAccepted: saveConfirm.clicked()
            }

            RowLayout {
                Layout.fillWidth: true

                Item {
                    Layout.fillWidth: true
                }

                SettingsButton {
                    id: saveConfirm
                    text: qsTr("OK")
                    highlighted: true
                    onClicked: {
                        savePopup.close();
                        fx.savePreset(presetName.text);
                    }
                }

                SettingsButton {
                    text: qsTr("Cancel")
                    onClicked: savePopup.close()
                }
            }
        }
    }
}
