// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

SettingsPage {
    id: pageRoot

    spacing: 12

    RowLayout {
        width: parent.width
        spacing: 12

        Item {
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            Layout.alignment: Qt.AlignTop
            implicitHeight: colorsCard.implicitHeight

            SettingsCard {
                id: colorsCard

                width: parent.width
                spacing: 8
                title: qsTr("Joycon Colors")

                GridLayout {
                    width: parent.width
                    columns: 2
                    columnSpacing: 8
                    rowSpacing: 8

                    Repeater {
                        model: page.playerColors

                        delegate: Rectangle {
                            id: playerTile

                            required property var modelData
                            required property int index

                            Layout.fillWidth: true
                            Layout.preferredWidth: 1
                            implicitHeight: playerColumn.implicitHeight + 12
                            radius: 6
                            color: theme.base
                            border.width: 1
                            border.color: theme.mid

                            Column {
                                id: playerColumn

                                x: 8
                                y: 6
                                width: parent.width - 16
                                spacing: 4

                                Text {
                                    text: qsTr("Player %1").replace("%1", playerTile.index + 1)
                                    color: theme.text
                                    font.pixelSize: theme.fontSize
                                    font.bold: true
                                }

                                Row {
                                    id: colorRow

                                    width: parent.width
                                    spacing: 4

                                    Repeater {
                                        model: 4

                                        delegate: Column {
                                            id: colorCell

                                            required property int index

                                            width: (colorRow.width - 12) / 4
                                            spacing: 2

                                            Text {
                                                width: parent.width
                                                horizontalAlignment: Text.AlignHCenter
                                                text: colorCell.index === 0 ? qsTr("L Body")
                                                      : colorCell.index === 1 ? qsTr("L Button")
                                                      : colorCell.index === 2 ? qsTr("R Body")
                                                                              : qsTr("R Button")
                                                color: theme.disabledText
                                                font.pixelSize: Math.max(9, theme.fontSize - 2)
                                                elide: Text.ElideRight
                                            }

                                            C.Button {
                                                id: colorButton

                                                width: parent.width
                                                height: 24
                                                padding: 0
                                                text: ""
                                                hoverEnabled: true
                                                onClicked: page.chooseColor(playerTile.index,
                                                                            colorCell.index)

                                                background: Rectangle {
                                                    radius: 4
                                                    color: playerTile.modelData[colorCell.index]
                                                    border.width: 1
                                                    border.color: colorButton.hovered
                                                                  || colorButton.visualFocus
                                                                  ? theme.highlight : theme.mid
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

        Item {
            Layout.preferredWidth: 430
            Layout.maximumWidth: 430
            Layout.alignment: Qt.AlignTop
            implicitHeight: rightColumn.implicitHeight

            Column {
                id: rightColumn

                width: parent.width
                spacing: 12

                SettingsCard {
                    width: parent.width
                    spacing: 8
                    title: qsTr("Emulated Devices")

                    SettingsCheckBox {
                        width: parent.width
                        text: qsTr("Keyboard")
                        checked: page.options.keyboardEnabled ?? false
                        onToggled: page.setOption("keyboardEnabled", checked)
                    }

                    SettingsCheckBox {
                        width: parent.width
                        text: qsTr("Mouse")
                        checked: page.options.mouseEnabled ?? false
                        onToggled: page.setOption("mouseEnabled", checked)
                    }

                    RowLayout {
                        width: parent.width
                        spacing: 8

                        SettingsCheckBox {
                            Layout.fillWidth: true
                            Layout.preferredWidth: 1
                            Layout.alignment: Qt.AlignVCenter
                            text: qsTr("Touchscreen")
                            checked: page.options.touchscreenEnabled ?? false
                            onToggled: page.setOption("touchscreenEnabled", checked)
                        }

                        SettingsButton {
                            Layout.alignment: Qt.AlignVCenter
                            text: qsTr("Advanced")
                            enabled: page.options.touchscreenEnabled ?? false
                            onClicked: page.openTouchscreenConfigDialog()
                        }
                    }

                    RowLayout {
                        width: parent.width
                        spacing: 8

                        SettingsCheckBox {
                            Layout.fillWidth: true
                            Layout.preferredWidth: 1
                            Layout.alignment: Qt.AlignVCenter
                            text: qsTr("Debug Controller")
                            checked: page.options.debugEnabled ?? false
                            onToggled: page.setOption("debugEnabled", checked)
                        }

                        SettingsButton {
                            Layout.alignment: Qt.AlignVCenter
                            text: qsTr("Configure")
                            enabled: page.options.debugEnabled ?? false
                            onClicked: page.openDebugControllerDialog()
                        }
                    }

                    RowLayout {
                        width: parent.width
                        spacing: 8

                        SettingsCheckBox {
                            Layout.fillWidth: true
                            Layout.preferredWidth: 1
                            Layout.alignment: Qt.AlignVCenter
                            text: qsTr("Ring Controller")
                            checked: page.options.enableRingController ?? false
                            onToggled: page.setOption("enableRingController", checked)
                        }

                        SettingsButton {
                            Layout.alignment: Qt.AlignVCenter
                            text: qsTr("Configure")
                            enabled: page.options.enableRingController ?? false
                            onClicked: page.openRingControllerDialog()
                        }
                    }

                    RowLayout {
                        width: parent.width
                        spacing: 8

                        SettingsCheckBox {
                            Layout.fillWidth: true
                            Layout.preferredWidth: 1
                            Layout.alignment: Qt.AlignVCenter
                            text: qsTr("Infrared Camera")
                            checked: page.options.enableIrSensor ?? false
                            enabled: page.cameraAvailable
                            onToggled: page.setOption("enableIrSensor", checked)
                        }

                        SettingsButton {
                            Layout.alignment: Qt.AlignVCenter
                            text: qsTr("Configure")
                            enabled: page.cameraAvailable
                            onClicked: page.openCameraDialog()
                        }
                    }
                }

                SettingsCard {
                    width: parent.width
                    spacing: 8
                    title: qsTr("Other")

                    SettingsCheckBox {
                        width: parent.width
                        text: qsTr("Emulate Analog with Keyboard Input")
                        checked: page.options.emulateAnalogKeyboard ?? false
                        onToggled: page.setOption("emulateAnalogKeyboard", checked)
                    }

                    SettingsCheckBox {
                        width: parent.width
                        visible: page.isWindows
                        text: qsTr("Enable XInput 8 player support (disables web applet)")
                        toolTip: qsTr("Requires restarting Eglantine")
                        checked: page.options.enableRawInput ?? false
                        onToggled: page.setOption("enableRawInput", checked)
                    }

                    SettingsCheckBox {
                        width: parent.width
                        text: qsTr("Enable UDP controllers (not needed for motion)")
                        checked: page.options.enableUdpController ?? false
                        onToggled: page.setOption("enableUdpController", checked)
                    }

                    SettingsCheckBox {
                        width: parent.width
                        text: qsTr("Controller navigation")
                        checked: page.options.controllerNavigation ?? false
                        onToggled: page.setOption("controllerNavigation", checked)
                    }

                    SettingsCheckBox {
                        width: parent.width
                        text: qsTr("Enable direct JoyCon driver")
                        toolTip: qsTr("Requires restarting Eglantine")
                        checked: page.options.enableJoyconDriver ?? false
                        onToggled: page.setOption("enableJoyconDriver", checked)
                    }

                    SettingsCheckBox {
                        width: parent.width
                        text: qsTr("Enable direct Pro Controller driver [EXPERIMENTAL]")
                        toolTip: qsTr("Requires restarting Eglantine")
                        checked: page.options.enableProconDriver ?? false
                        onToggled: page.setOption("enableProconDriver", checked)
                    }

                    SettingsCheckBox {
                        width: parent.width
                        text: qsTr("Use random Amiibo ID")
                        toolTip: qsTr("Allows unlimited uses of the same Amiibo in games that would otherwise limit you to one use.")
                        checked: page.options.randomAmiiboId ?? false
                        onToggled: page.setOption("randomAmiiboId", checked)
                    }

                    RowLayout {
                        width: parent.width
                        spacing: 8

                        Text {
                            Layout.fillWidth: true
                            Layout.preferredWidth: 1
                            Layout.alignment: Qt.AlignVCenter
                            text: qsTr("Motion / Touch")
                            color: theme.text
                            font.pixelSize: theme.fontSize
                        }

                        SettingsButton {
                            Layout.alignment: Qt.AlignVCenter
                            text: qsTr("Configure")
                            onClicked: page.openMotionTouchConfigDialog()
                        }
                    }

                    SettingsCheckBox {
                        width: parent.width
                        visible: page.isWindows
                        text: qsTr("Disable SDL WGI/XInput (Requires restart)")
                        toolTip: qsTr("Aimed to disable SDL GUIDE button hack: synthetic GUIDE(HOME) event when SELECT(MINUS) + START(PLUS) pressed. May impact Win related trigger/rumble/etc stuff")
                        checked: page.options.disableWgiXinput ?? false
                        onToggled: page.setOption("disableWgiXinput", checked)
                    }
                }

                SettingsCard {
                    id: sw2Card
                    width: parent.width
                    spacing: 8
                    visible: page.sw2Available
                    title: qsTr("Switch 2 Controllers")

                    property bool showAdvanced: false

                    readonly property var extraButtonOptions: [
                        { text: qsTr("Default") },
                        { text: qsTr("A") },
                        { text: qsTr("B") },
                        { text: qsTr("X") },
                        { text: qsTr("Y") },
                        { text: qsTr("L") },
                        { text: qsTr("R") },
                        { text: qsTr("ZL") },
                        { text: qsTr("ZR") },
                        { text: qsTr("Plus (+)") },
                        { text: qsTr("Minus (-)") },
                        { text: qsTr("Left stick click") },
                        { text: qsTr("Right stick click") },
                        { text: qsTr("D-pad up") },
                        { text: qsTr("D-pad down") },
                        { text: qsTr("D-pad left") },
                        { text: qsTr("D-pad right") },
                        { text: qsTr("SL") },
                        { text: qsTr("SR") },
                        { text: qsTr("Custom chord") },
                        { text: qsTr("Toggle both Joy-Con motion") },
                        { text: qsTr("Cycle mouse sensitivity") },
                        { text: qsTr("Right Joy-Con mouse mode") },
                        { text: qsTr("Switch mouse hand") }
                    ]

                    RowLayout {
                        width: parent.width
                        spacing: 6

                        Text {
                            Layout.fillWidth: true
                            Layout.preferredWidth: 1
                            text: page.sw2StatusText
                            color: theme.text
                            font.pixelSize: Math.max(10, theme.fontSize - 1)
                            elide: Text.ElideRight
                        }

                        Text {
                            text: page.sw2ScannerBadge
                            color: theme.disabledText
                            font.pixelSize: Math.max(10, theme.fontSize - 1)
                        }
                    }

                    RowLayout {
                        width: parent.width
                        spacing: 6

                        SettingsButton {
                            text: page.sw2Scanning ? qsTr("Stop Searching") : qsTr("Find Controllers")
                            toolTip: qsTr("Search for Switch 2 controllers in pairing mode.")
                            onClicked: page.toggleSw2Scan()
                        }

                        SettingsButton {
                            text: qsTr("Join / Split Joy-Con")
                            toolTip: qsTr("Switch between one combined Joy-Con 2 pair and two separate controllers.")
                            onClicked: page.toggleSw2JoinSplit()
                        }
                    }

                    SettingsCheckBox {
                        width: parent.width
                        text: qsTr("Use Joy-Con 2 as a mouse")
                        toolTip: qsTr("Lets a Joy-Con 2 optical sensor move the in-game pointer. You can still use your PC mouse.")
                        checked: page.sw2Settings.mouseEnabled ?? true
                        onToggled: page.setSw2Bool("mouseEnabled", checked)
                    }

                    Text {
                        text: qsTr("Mouse input")
                        color: theme.disabledText
                        font.pixelSize: Math.max(9, theme.fontSize - 2)
                    }

                    SettingsComboBox {
                        width: parent.width
                        toolTip: qsTr("Choose whether the game pointer follows a Joy-Con 2, your PC mouse, or both.")
                        options: [
                            { text: qsTr("Automatic (Joy-Con 2 or PC mouse)") },
                            { text: qsTr("Joy-Con 2 only") },
                            { text: qsTr("PC mouse only") },
                            { text: qsTr("Off") }
                        ]
                        currentIndex: page.sw2Settings.mouseSource ?? 0
                        onActivated: function(index) { page.setSw2Int("mouseSource", index) }
                    }

                    Text {
                        text: qsTr("Mouse hand")
                        color: theme.disabledText
                        font.pixelSize: Math.max(9, theme.fontSize - 2)
                    }

                    SettingsComboBox {
                        width: parent.width
                        toolTip: qsTr("Pick which Joy-Con 2 is used as the mouse.")
                        options: [
                            { text: qsTr("Automatic") },
                            { text: qsTr("Right Joy-Con 2") },
                            { text: qsTr("Left Joy-Con 2") },
                            { text: qsTr("Swap left and right") },
                            { text: qsTr("Right Joy-Con 2 only") },
                            { text: qsTr("Off") }
                        ]
                        currentIndex: page.sw2Settings.mouseHand ?? 0
                        onActivated: function(index) { page.setSw2Int("mouseHand", index) }
                    }

                    Text {
                        text: qsTr("Mouse sensitivity")
                        color: theme.disabledText
                        font.pixelSize: Math.max(9, theme.fontSize - 2)
                    }

                    RowLayout {
                        width: parent.width
                        spacing: 8

                        SettingsSlider {
                            Layout.fillWidth: true
                            from: 1
                            to: 1000
                            stepSize: 1
                            value: page.sw2Settings.mouseSensitivity ?? 100
                            onMoved: page.setSw2Int("mouseSensitivity", Math.round(value))
                        }

                        SettingsSpinBox {
                            Layout.preferredWidth: 118
                            from: 1
                            to: 1000
                            suffix: "%"
                            value: page.sw2Settings.mouseSensitivity ?? 100
                            onValueModified: function(v) { page.setSw2Int("mouseSensitivity", v) }
                        }
                    }

                    RowLayout {
                        width: parent.width
                        spacing: 8

                        Text {
                            Layout.fillWidth: true
                            Layout.preferredWidth: 1
                            Layout.alignment: Qt.AlignVCenter
                            text: qsTr("Switch 2 settings, diagnostics and vibration tests")
                            color: theme.text
                            font.pixelSize: theme.fontSize
                        }

                        SettingsButton {
                            Layout.alignment: Qt.AlignVCenter
                            text: qsTr("Open Settings...")
                            toolTip: qsTr("Open Switch 2 connection, motion, vibration and button settings.")
                            onClicked: page.openSwitch2ConfigDialog()
                        }
                    }

                    SettingsCheckBox {
                        width: parent.width
                        text: qsTr("Show advanced settings")
                        checked: sw2Card.showAdvanced
                        onToggled: sw2Card.showAdvanced = checked
                    }

                    Column {
                        width: parent.width
                        spacing: 8
                        visible: sw2Card.showAdvanced

                        Text {
                            text: qsTr("When searching for controllers")
                            color: theme.disabledText
                            font.pixelSize: Math.max(9, theme.fontSize - 2)
                        }

                        SettingsComboBox {
                            width: parent.width
                            toolTip: qsTr("Stop searching after controllers connect, or keep searching for new ones.")
                            options: [
                                { text: qsTr("Stop after controllers connect") },
                                { text: qsTr("Always search for new controllers") },
                                { text: qsTr("Search only when I press Find Controllers") }
                            ]
                            currentIndex: page.sw2Settings.bleScanMode ?? 0
                            onActivated: function(index) { page.setSw2Int("bleScanMode", index) }
                        }

                        Text {
                            text: qsTr("PC mouse cursor")
                            color: theme.disabledText
                            font.pixelSize: Math.max(9, theme.fontSize - 2)
                        }

                        SettingsComboBox {
                            width: parent.width
                            toolTip: qsTr("Match the desktop cursor to the game pointer, or capture the mouse in the game window.")
                            options: [
                                { text: qsTr("Match the game cursor") },
                                { text: qsTr("Capture the mouse and hide cursor") }
                            ]
                            currentIndex: page.sw2Settings.pcCursorMode ?? 0
                            onActivated: function(index) { page.setSw2Int("pcCursorMode", index) }
                        }

                        SettingsCheckBox {
                            width: parent.width
                            text: qsTr("Map mouse clicks to R / ZR")
                            toolTip: qsTr("Left click acts as R and right click acts as ZR while PC mouse input is active.")
                            checked: page.sw2Settings.pcClickMap ?? true
                            onToggled: page.setSw2Bool("pcClickMap", checked)
                        }

                        SettingsCheckBox {
                            width: parent.width
                            text: qsTr("Use WASD as the left stick")
                            toolTip: qsTr("WASD moves the left control stick while PC mouse input is active.")
                            checked: page.sw2Settings.pcWasdStick ?? false
                            onToggled: page.setSw2Bool("pcWasdStick", checked)
                        }

                        Text {
                            width: parent.width
                            wrapMode: Text.WordWrap
                            text: qsTr("Press F9 to toggle PC mouse input. Esc releases the mouse.")
                            color: theme.disabledText
                            font.pixelSize: Math.max(9, theme.fontSize - 2)
                        }

                        Text {
                            text: qsTr("Lift-off distance")
                            color: theme.disabledText
                            font.pixelSize: Math.max(9, theme.fontSize - 2)
                        }

                        RowLayout {
                            width: parent.width
                            spacing: 8

                            SettingsSlider {
                                Layout.fillWidth: true
                                from: 100
                                to: 2500
                                stepSize: 1
                                value: page.sw2Settings.liftoffThreshold ?? 1000
                                onMoved: page.setSw2Int("liftoffThreshold", Math.round(value))
                            }

                            SettingsSpinBox {
                                Layout.preferredWidth: 118
                                from: 100
                                to: 2500
                                value: page.sw2Settings.liftoffThreshold ?? 1000
                                onValueModified: function(v) { page.setSw2Int("liftoffThreshold", v) }
                            }
                        }

                        SettingsCheckBox {
                            width: parent.width
                            text: qsTr("Smooth mouse movement")
                            checked: page.sw2Settings.smoothing1000hz ?? true
                            onToggled: page.setSw2Bool("smoothing1000hz", checked)
                        }

                        Text {
                            text: qsTr("Mouse movement stabilizer")
                            color: theme.disabledText
                            font.pixelSize: Math.max(9, theme.fontSize - 2)
                        }

                        SettingsComboBox {
                            width: parent.width
                            options: [
                                { text: qsTr("Off (raw)") },
                                { text: qsTr("Balanced") },
                                { text: qsTr("Maximum smoothing") }
                            ]
                            currentIndex: page.sw2Settings.stabilizer ?? 1
                            onActivated: function(index) { page.setSw2Int("stabilizer", index) }
                        }

                        Text {
                            text: qsTr("Gyro mode")
                            color: theme.disabledText
                            font.pixelSize: Math.max(9, theme.fontSize - 2)
                        }

                        SettingsComboBox {
                            width: parent.width
                            options: [
                                { text: qsTr("Standard gyro") },
                                { text: qsTr("Enhanced (uses compass, less drift)") }
                            ]
                            currentIndex: page.sw2Settings.gyroMode ?? 1
                            onActivated: function(index) { page.setSw2Int("gyroMode", index) }
                        }

                        SettingsCheckBox {
                            width: parent.width
                            text: qsTr("Keep motion level horizontally")
                            checked: page.sw2Settings.horizonLock ?? false
                            onToggled: page.setSw2Bool("horizonLock", checked)
                        }

                        SettingsCheckBox {
                            width: parent.width
                            text: qsTr("Combine both Joy-Con 2 motion sensors")
                            checked: page.sw2Settings.djgEnabled ?? false
                            onToggled: page.setSw2Bool("djgEnabled", checked)
                        }

                        Text {
                            text: qsTr("Light vibration boost")
                            color: theme.disabledText
                            font.pixelSize: Math.max(9, theme.fontSize - 2)
                        }

                        RowLayout {
                            width: parent.width
                            spacing: 8

                            SettingsSlider {
                                Layout.fillWidth: true
                                from: 0
                                to: 100
                                stepSize: 1
                                value: page.sw2Settings.weakBoost ?? 0
                                onMoved: page.setSw2Int("weakBoost", Math.round(value))
                            }

                            SettingsSpinBox {
                                Layout.preferredWidth: 118
                                from: 0
                                to: 100
                                suffix: "%"
                                value: page.sw2Settings.weakBoost ?? 0
                                onValueModified: function(v) { page.setSw2Int("weakBoost", v) }
                            }
                        }

                        Text {
                            text: qsTr("Joy-Con 2 vibration strength")
                            color: theme.disabledText
                            font.pixelSize: Math.max(9, theme.fontSize - 2)
                        }

                        RowLayout {
                            width: parent.width
                            spacing: 8

                            SettingsSlider {
                                Layout.fillWidth: true
                                from: 0
                                to: 150
                                stepSize: 1
                                value: page.sw2Settings.jc2Strength ?? 100
                                onMoved: page.setSw2Int("jc2Strength", Math.round(value))
                            }

                            SettingsSpinBox {
                                Layout.preferredWidth: 118
                                from: 0
                                to: 150
                                suffix: "%"
                                value: page.sw2Settings.jc2Strength ?? 100
                                onValueModified: function(v) { page.setSw2Int("jc2Strength", v) }
                            }
                        }

                        Text {
                            text: qsTr("Pro Controller 2 vibration strength")
                            color: theme.disabledText
                            font.pixelSize: Math.max(9, theme.fontSize - 2)
                        }

                        RowLayout {
                            width: parent.width
                            spacing: 8

                            SettingsSlider {
                                Layout.fillWidth: true
                                from: 0
                                to: 150
                                stepSize: 1
                                value: page.sw2Settings.pro2Strength ?? 100
                                onMoved: page.setSw2Int("pro2Strength", Math.round(value))
                            }

                            SettingsSpinBox {
                                Layout.preferredWidth: 118
                                from: 0
                                to: 150
                                suffix: "%"
                                value: page.sw2Settings.pro2Strength ?? 100
                                onValueModified: function(v) { page.setSw2Int("pro2Strength", v) }
                            }
                        }

                        Text {
                            text: qsTr("GL button action")
                            color: theme.disabledText
                            font.pixelSize: Math.max(9, theme.fontSize - 2)
                        }

                        SettingsComboBox {
                            width: parent.width
                            options: sw2Card.extraButtonOptions
                            currentIndex: page.sw2Settings.glAction ?? 0
                            onActivated: function(index) { page.setSw2Int("glAction", index) }
                        }

                        Text {
                            text: qsTr("GR button action")
                            color: theme.disabledText
                            font.pixelSize: Math.max(9, theme.fontSize - 2)
                        }

                        SettingsComboBox {
                            width: parent.width
                            options: sw2Card.extraButtonOptions
                            currentIndex: page.sw2Settings.grAction ?? 0
                            onActivated: function(index) { page.setSw2Int("grAction", index) }
                        }

                        Text {
                            text: qsTr("C button action")
                            color: theme.disabledText
                            font.pixelSize: Math.max(9, theme.fontSize - 2)
                        }

                        SettingsComboBox {
                            width: parent.width
                            options: sw2Card.extraButtonOptions
                            currentIndex: page.sw2Settings.cAction ?? 0
                            onActivated: function(index) { page.setSw2Int("cAction", index) }
                        }
                    }
                }
            }
        }
    }

    Item {
        width: 1
        height: 12
    }
}
