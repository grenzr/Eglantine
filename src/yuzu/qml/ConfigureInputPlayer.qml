// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts
import Eglantine.Items

SettingsPage {
    id: pageRoot

    spacing: 8

    readonly property real mainHeight: Math.max(
        360, pageRoot.height - 24 - topRow.height
             - (consoleBar.visible ? consoleBar.height : 0)
             - (consoleBar.visible ? pageRoot.spacing * 2 : pageRoot.spacing)
             - (dialogRow.visible ? dialogRow.height + pageRoot.spacing : 0))

    function analogAt(index) {
        const list = page.analogData;
        if (index < list.length) {
            return list[index];
        }
        return {
            directionTexts: [],
            modifierText: "",
            controllerMode: true,
            deadzone: 0,
            modifierRange: 50,
            range: 95
        };
    }

    RowLayout {
        id: topRow

        width: parent.width
        spacing: 8

        Item {
            Layout.preferredWidth: 285
            Layout.maximumWidth: 285
            implicitHeight: connectCard.implicitHeight

            SettingsCard {
                id: connectCard

                width: parent.width
                title: qsTr("Connect Controller")
                spacing: 4

            RowLayout {
                width: parent.width
                spacing: 8

                SettingsCheckBox {
                    visible: page.connectedCheckable
                    Layout.preferredWidth: 90
                    Layout.maximumWidth: 90
                    text: qsTr("Connected")
                    checked: page.connected
                    onToggled: page.setConnected(checked)
                }

                Text {
                    visible: !page.connectedCheckable
                    Layout.preferredWidth: 90
                    Layout.maximumWidth: 90
                    text: qsTr("Connected")
                    color: theme.text
                    font.pixelSize: theme.fontSize
                }

                SettingsComboBox {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    options: page.controllerTypes
                    currentIndex: page.controllerTypeIndex
                    onActivated: function(index) {
                        page.setControllerType(index);
                    }
                }
            }
            }
        }

        Item {
            Layout.preferredWidth: 235
            Layout.maximumWidth: 235
            implicitHeight: inputDeviceCard.implicitHeight

            SettingsCard {
                id: inputDeviceCard

                width: parent.width
                title: qsTr("Input Device")
                spacing: 4

            SettingsComboBox {
                width: parent.width
                options: page.devices
                currentIndex: page.deviceIndex
                onPopupAboutToOpen: page.refreshDevices()
                onActivated: function(index) {
                    page.activateDevice(index);
                }
            }
            }
        }

        Item {
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            implicitHeight: profileCard.implicitHeight

            SettingsCard {
                id: profileCard

                width: parent.width
                title: qsTr("Profile")
                spacing: 4

            RowLayout {
                width: parent.width
                spacing: 4

                SettingsComboBox {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    options: page.profileOptions
                    currentIndex: page.profileIndex
                    onActivated: function(index) {
                        page.loadProfile(index);
                    }
                }

                SettingsButton {
                    Layout.preferredWidth: 68
                    text: qsTr("Save")
                    onClicked: page.saveProfile()
                }

                SettingsButton {
                    Layout.preferredWidth: 68
                    text: qsTr("New")
                    onClicked: page.newProfile()
                }

                SettingsButton {
                    Layout.preferredWidth: 68
                    text: qsTr("Delete")
                    onClicked: page.deleteProfile()
                }
            }
            }
        }
    }

    RowLayout {
        id: mainRow

        width: parent.width
        height: pageRoot.mainHeight
        spacing: 8

        Item {
            Layout.preferredWidth: 230
            Layout.maximumWidth: 230
            Layout.fillHeight: true

            Column {
                id: leftColumn

                width: parent.width
                spacing: 8

                SettingsCard {
                    width: parent.width
                    title: page.gameCubeLayout ? qsTr("Control Stick") : qsTr("Left Stick")
                    spacing: 4

                    GridLayout {
                        width: parent.width
                        columns: 2
                        columnSpacing: 4
                        rowSpacing: 4

                        Repeater {
                            model: [
                                { dir: 2, label: qsTr("Left") },
                                { dir: 0, label: qsTr("Up") },
                                { dir: 1, label: qsTr("Down") },
                                { dir: 3, label: qsTr("Right") }
                            ]

                            delegate: InputBindingButton {
                                id: leftStickDirection

                                required property var modelData

                                Layout.fillWidth: true
                                Layout.preferredWidth: 1
                                label: leftStickDirection.modelData.label
                                text: pageRoot.analogAt(0).directionTexts[leftStickDirection.modelData.dir]
                                      ?? ""
                                onClicked: page.configureAnalogButton(
                                    0, leftStickDirection.modelData.dir)
                                onMenuRequested: function(globalX, globalY) {
                                    page.showAnalogMenu(0, leftStickDirection.modelData.dir,
                                                        globalX, globalY);
                                }
                            }
                        }
                    }

                    RowLayout {
                        width: parent.width
                        spacing: 4

                        InputBindingButton {
                            Layout.fillWidth: true
                            Layout.preferredWidth: 1
                            label: qsTr("Pressed")
                            text: page.buttonTexts[4] ?? ""
                            enabled: page.buttonEnabled[4] ?? true
                            onClicked: page.configureButton(4)
                            onMenuRequested: function(globalX, globalY) {
                                page.showButtonMenu(4, globalX, globalY);
                            }
                        }

                        InputBindingButton {
                            visible: !pageRoot.analogAt(0).controllerMode
                            Layout.fillWidth: true
                            Layout.preferredWidth: 1
                            label: qsTr("Modifier")
                            text: pageRoot.analogAt(0).modifierText ?? ""
                            onClicked: page.configureModifier(0)
                            onMenuRequested: function(globalX, globalY) {
                                page.showModifierMenu(0, globalX, globalY);
                            }
                        }

                        Column {
                            visible: pageRoot.analogAt(0).controllerMode
                            Layout.preferredWidth: 84
                            Layout.maximumWidth: 84
                            spacing: 0

                            Text {
                                text: qsTr("Range")
                                color: theme.disabledText
                                font.pixelSize: Math.max(9, theme.fontSize - 2)
                            }

                            SettingsSpinBox {
                                width: parent.width
                                from: 25
                                to: 150
                                suffix: "%"
                                value: pageRoot.analogAt(0).range ?? 95
                                onValueModified: function(newValue) {
                                    page.setAnalogRange(0, newValue);
                                }
                            }
                        }
                    }

                    Column {
                        width: parent.width
                        spacing: 0
                        visible: pageRoot.analogAt(0).controllerMode

                        Text {
                            text: qsTr("Deadzone: %1%").replace(
                                      "%1", pageRoot.analogAt(0).deadzone ?? 0)
                            color: theme.disabledText
                            font.pixelSize: Math.max(9, theme.fontSize - 2)
                        }

                        SettingsSlider {
                            width: parent.width
                            from: 0
                            to: 100
                            value: pageRoot.analogAt(0).deadzone ?? 0
                            onMoved: page.setAnalogDeadzone(0, value)
                        }
                    }

                    Column {
                        width: parent.width
                        spacing: 0
                        visible: !pageRoot.analogAt(0).controllerMode

                        Text {
                            text: qsTr("Modifier Range: %1%").replace(
                                      "%1", pageRoot.analogAt(0).modifierRange ?? 50)
                            color: theme.disabledText
                            font.pixelSize: Math.max(9, theme.fontSize - 2)
                        }

                        SettingsSlider {
                            width: parent.width
                            from: 0
                            to: 100
                            value: pageRoot.analogAt(0).modifierRange ?? 50
                            onMoved: page.setAnalogModifierRange(0, value)
                        }
                    }
                }

                SettingsCard {
                    width: parent.width
                    title: qsTr("D-Pad")
                    spacing: 4
                    visible: page.showDpad

                    GridLayout {
                        width: parent.width
                        columns: 2
                        columnSpacing: 4
                        rowSpacing: 4

                        Repeater {
                            model: page.buttonLabels.length > 0 ? page.buttonGroup("dpad") : []

                            delegate: InputBindingButton {
                                id: dpadButton

                                required property var modelData

                                Layout.fillWidth: true
                                Layout.preferredWidth: 1
                                label: dpadButton.modelData.label
                                text: page.buttonTexts[dpadButton.modelData.button] ?? ""
                                onClicked: page.configureButton(dpadButton.modelData.button)
                                onMenuRequested: function(globalX, globalY) {
                                    page.showButtonMenu(dpadButton.modelData.button,
                                                        globalX, globalY);
                                }
                            }
                        }
                    }
                }
            }
        }

        Item {
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            Layout.fillHeight: true

            ColumnLayout {
                anchors.fill: parent
                spacing: 6

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 4

                    InputBindingButton {
                        visible: page.buttonVisible[17] ?? false
                        Layout.preferredWidth: 62
                        label: page.buttonLabels[17] ?? ""
                        text: page.buttonTexts[17] ?? ""
                        onClicked: page.configureButton(17)
                        onMenuRequested: function(globalX, globalY) {
                            page.showButtonMenu(17, globalX, globalY);
                        }
                    }

                    InputBindingButton {
                        visible: page.buttonVisible[16] ?? false
                        Layout.preferredWidth: 62
                        label: page.buttonLabels[16] ?? ""
                        text: page.buttonTexts[16] ?? ""
                        onClicked: page.configureButton(16)
                        onMenuRequested: function(globalX, globalY) {
                            page.showButtonMenu(16, globalX, globalY);
                        }
                    }

                    InputBindingButton {
                        visible: page.showLeftShoulder
                        Layout.preferredWidth: 62
                        label: page.buttonLabels[8] ?? ""
                        text: page.buttonTexts[8] ?? ""
                        sliderVisible: visible
                        sliderValue: page.zlThreshold
                        onClicked: page.configureButton(8)
                        onSliderMoved: page.setTriggerThreshold(8, value)
                        onMenuRequested: function(globalX, globalY) {
                            page.showButtonMenu(8, globalX, globalY);
                        }
                    }

                    InputBindingButton {
                        visible: page.showLeftShoulder
                        Layout.preferredWidth: 62
                        label: page.buttonLabels[6] ?? ""
                        text: page.buttonTexts[6] ?? ""
                        enabled: page.buttonEnabled[6] ?? true
                        onClicked: page.configureButton(6)
                        onMenuRequested: function(globalX, globalY) {
                            page.showButtonMenu(6, globalX, globalY);
                        }
                    }

                    Item {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                    }

                    InputBindingButton {
                        visible: page.buttonVisible[11] ?? false
                        Layout.preferredWidth: 62
                        label: page.buttonLabels[11] ?? ""
                        text: page.buttonTexts[11] ?? ""
                        onClicked: page.configureButton(11)
                        onMenuRequested: function(globalX, globalY) {
                            page.showButtonMenu(11, globalX, globalY);
                        }
                    }

                    InputBindingButton {
                        visible: page.buttonVisible[10] ?? false
                        Layout.preferredWidth: 62
                        label: page.buttonLabels[10] ?? ""
                        text: page.buttonTexts[10] ?? ""
                        onClicked: page.configureButton(10)
                        onMenuRequested: function(globalX, globalY) {
                            page.showButtonMenu(10, globalX, globalY);
                        }
                    }

                    Item {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                    }

                    InputBindingButton {
                        visible: page.showRightShoulder
                        Layout.preferredWidth: 62
                        label: page.buttonLabels[7] ?? ""
                        text: page.buttonTexts[7] ?? ""
                        onClicked: page.configureButton(7)
                        onMenuRequested: function(globalX, globalY) {
                            page.showButtonMenu(7, globalX, globalY);
                        }
                    }

                    InputBindingButton {
                        visible: page.showRightShoulder
                        Layout.preferredWidth: 62
                        label: page.buttonLabels[9] ?? ""
                        text: page.buttonTexts[9] ?? ""
                        sliderVisible: visible
                        sliderValue: page.zrThreshold
                        onClicked: page.configureButton(9)
                        onSliderMoved: page.setTriggerThreshold(9, value)
                        onMenuRequested: function(globalX, globalY) {
                            page.showButtonMenu(9, globalX, globalY);
                        }
                    }

                    InputBindingButton {
                        visible: page.buttonVisible[21] ?? false
                        Layout.preferredWidth: 62
                        label: page.buttonLabels[21] ?? ""
                        text: page.buttonTexts[21] ?? ""
                        onClicked: page.configureButton(21)
                        onMenuRequested: function(globalX, globalY) {
                            page.showButtonMenu(21, globalX, globalY);
                        }
                    }

                    InputBindingButton {
                        visible: page.buttonVisible[20] ?? false
                        Layout.preferredWidth: 62
                        label: page.buttonLabels[20] ?? ""
                        text: page.buttonTexts[20] ?? ""
                        onClicked: page.configureButton(20)
                        onMenuRequested: function(globalX, globalY) {
                            page.showButtonMenu(20, globalX, globalY);
                        }
                    }
                }

                ControllerPreview {
                    id: controllerPreview

                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.minimumHeight: 120
                    Component.onCompleted: page.attachPreview(controllerPreview)
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 6
                    visible: page.showMotionLeft || page.showMotionRight
                             || (page.buttonVisible[18] ?? false)

                    Item {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                    }

                    InputBindingButton {
                        visible: page.showMotionLeft
                        Layout.preferredWidth: 120
                        label: qsTr("Motion 1")
                        text: page.motionTexts.length > 0 ? page.motionTexts[0] : ""
                        onClicked: page.configureMotion(0)
                        onMenuRequested: function(globalX, globalY) {
                            page.showMotionMenu(0, globalX, globalY);
                        }
                    }

                    InputBindingButton {
                        visible: page.showMotionRight
                        Layout.preferredWidth: 120
                        label: qsTr("Motion 2")
                        text: page.motionTexts.length > 1 ? page.motionTexts[1] : ""
                        onClicked: page.configureMotion(1)
                        onMenuRequested: function(globalX, globalY) {
                            page.showMotionMenu(1, globalX, globalY);
                        }
                    }

                    InputBindingButton {
                        visible: page.buttonVisible[18] ?? false
                        Layout.preferredWidth: 120
                        label: page.buttonLabels[18] ?? ""
                        text: page.buttonTexts[18] ?? ""
                        enabled: page.buttonEnabled[18] ?? true
                        onClicked: page.configureButton(18)
                        onMenuRequested: function(globalX, globalY) {
                            page.showButtonMenu(18, globalX, globalY);
                        }
                    }

                    Item {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                    }
                }
            }
        }

        Item {
            Layout.preferredWidth: 244
            Layout.maximumWidth: 244
            Layout.fillHeight: true

            Column {
                id: rightColumn

                width: parent.width
                spacing: 8

                SettingsCard {
                    width: parent.width
                    title: qsTr("Face Buttons")
                    spacing: 4
                    visible: page.showFaceButtons

                    GridLayout {
                        width: parent.width
                        columns: 2
                        columnSpacing: 4
                        rowSpacing: 4

                        Repeater {
                            model: page.buttonLabels.length > 0 ? page.buttonGroup("face") : []

                            delegate: InputBindingButton {
                                id: faceButton

                                required property var modelData

                                Layout.fillWidth: true
                                Layout.preferredWidth: 1
                                label: faceButton.modelData.label
                                text: page.buttonTexts[faceButton.modelData.button] ?? ""
                                onClicked: page.configureButton(faceButton.modelData.button)
                                onMenuRequested: function(globalX, globalY) {
                                    page.showButtonMenu(faceButton.modelData.button,
                                                        globalX, globalY);
                                }
                            }
                        }
                    }
                }

                SettingsCard {
                    width: parent.width
                    title: page.gameCubeLayout ? qsTr("C-Stick") : qsTr("Right Stick")
                    spacing: 4
                    visible: page.showRightStick

                    GridLayout {
                        width: parent.width
                        columns: 2
                        columnSpacing: 4
                        rowSpacing: 4

                        Repeater {
                            model: [
                                { dir: 2, label: qsTr("Left") },
                                { dir: 0, label: qsTr("Up") },
                                { dir: 1, label: qsTr("Down") },
                                { dir: 3, label: qsTr("Right") }
                            ]

                            delegate: InputBindingButton {
                                id: rightStickDirection

                                required property var modelData

                                Layout.fillWidth: true
                                Layout.preferredWidth: 1
                                label: rightStickDirection.modelData.label
                                text: pageRoot.analogAt(1).directionTexts[rightStickDirection.modelData.dir]
                                      ?? ""
                                onClicked: page.configureAnalogButton(
                                    1, rightStickDirection.modelData.dir)
                                onMenuRequested: function(globalX, globalY) {
                                    page.showAnalogMenu(1, rightStickDirection.modelData.dir,
                                                        globalX, globalY);
                                }
                            }
                        }
                    }

                    RowLayout {
                        width: parent.width
                        spacing: 4

                        InputBindingButton {
                            Layout.fillWidth: true
                            Layout.preferredWidth: 1
                            label: qsTr("Pressed")
                            text: page.buttonTexts[5] ?? ""
                            enabled: page.buttonEnabled[5] ?? true
                            onClicked: page.configureButton(5)
                            onMenuRequested: function(globalX, globalY) {
                                page.showButtonMenu(5, globalX, globalY);
                            }
                        }

                        InputBindingButton {
                            visible: !pageRoot.analogAt(1).controllerMode
                            Layout.fillWidth: true
                            Layout.preferredWidth: 1
                            label: qsTr("Modifier")
                            text: pageRoot.analogAt(1).modifierText ?? ""
                            onClicked: page.configureModifier(1)
                            onMenuRequested: function(globalX, globalY) {
                                page.showModifierMenu(1, globalX, globalY);
                            }
                        }

                        Column {
                            visible: pageRoot.analogAt(1).controllerMode
                            Layout.preferredWidth: 84
                            Layout.maximumWidth: 84
                            spacing: 0

                            Text {
                                text: qsTr("Range")
                                color: theme.disabledText
                                font.pixelSize: Math.max(9, theme.fontSize - 2)
                            }

                            SettingsSpinBox {
                                width: parent.width
                                from: 25
                                to: 150
                                suffix: "%"
                                value: pageRoot.analogAt(1).range ?? 95
                                onValueModified: function(newValue) {
                                    page.setAnalogRange(1, newValue);
                                }
                            }
                        }
                    }

                    Column {
                        width: parent.width
                        spacing: 0
                        visible: pageRoot.analogAt(1).controllerMode

                        Text {
                            text: qsTr("Deadzone: %1%").replace(
                                      "%1", pageRoot.analogAt(1).deadzone ?? 0)
                            color: theme.disabledText
                            font.pixelSize: Math.max(9, theme.fontSize - 2)
                        }

                        SettingsSlider {
                            width: parent.width
                            from: 0
                            to: 100
                            value: pageRoot.analogAt(1).deadzone ?? 0
                            onMoved: page.setAnalogDeadzone(1, value)
                        }
                    }

                    Column {
                        width: parent.width
                        spacing: 0
                        visible: !pageRoot.analogAt(1).controllerMode

                        Text {
                            text: qsTr("Modifier Range: %1%").replace(
                                      "%1", pageRoot.analogAt(1).modifierRange ?? 50)
                            color: theme.disabledText
                            font.pixelSize: Math.max(9, theme.fontSize - 2)
                        }

                        SettingsSlider {
                            width: parent.width
                            from: 0
                            to: 100
                            value: pageRoot.analogAt(1).modifierRange ?? 50
                            onMoved: page.setAnalogModifierRange(1, value)
                        }
                    }

                    InputBindingButton {
                        visible: page.showMousePanning
                        width: parent.width
                        label: qsTr("Mouse Panning")
                        text: qsTr("Configure")
                        onClicked: page.openMousePanningDialog()
                    }
                }
            }
        }
    }

    ConsoleInputBar {
        id: consoleBar

        width: parent.width
        visible: page.consoleInput !== null
        consoleInput: page.consoleInput
        playerPage: page
    }

    RowLayout {
        id: dialogRow
        objectName: "dialogButtonRow"
        width: parent.width
        visible: page.dialogButtons > 0
        spacing: 8

        SettingsButton {
            objectName: "clearAllButton"
            text: qsTr("Clear")
            onClicked: page.ClearAll()
        }

        SettingsButton {
            objectName: "restoreDefaultsButton"
            text: qsTr("Defaults")
            onClicked: page.RestoreDefaults()
        }

        Item {
            Layout.fillWidth: true
        }

        SettingsButton {
            objectName: "okButton"
            text: qsTr("OK")
            onClicked: page.acceptDialog()
        }

        SettingsButton {
            objectName: "cancelButton"
            visible: page.dialogButtons > 1
            text: qsTr("Cancel")
            onClicked: page.rejectDialog()
        }
    }
}
