// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

Item {
    id: root

    property var advanced: null
    property var controllerPage: null
    property bool showAdvanced: false

    readonly property bool isWindows: advanced ? advanced.isWindows : false
    readonly property bool sw2Available: advanced ? advanced.sw2Available : false
    readonly property bool cameraAvailable: advanced ? advanced.cameraAvailable : false
    readonly property var options: advanced ? advanced.options : ({})
    readonly property var sw2: advanced ? advanced.sw2Settings : ({})
    readonly property int pageWidth: width

    readonly property var mouseSourceOptions: [
        { text: qsTr("Automatic (Joy-Con 2 or PC mouse)") },
        { text: qsTr("Joy-Con 2 only") },
        { text: qsTr("PC mouse only") },
        { text: qsTr("Off") }
    ]
    readonly property var mouseHandOptions: [
        { text: qsTr("Automatic") },
        { text: qsTr("Right Joy-Con 2") },
        { text: qsTr("Left Joy-Con 2") },
        { text: qsTr("Swap left and right") },
        { text: qsTr("Right Joy-Con 2 only") },
        { text: qsTr("Off") }
    ]
    readonly property var scanModeOptions: [
        { text: qsTr("Stop after controllers connect") },
        { text: qsTr("Always search for new controllers") },
        { text: qsTr("Search only when I press Find Controllers") }
    ]
    readonly property var cursorModeOptions: [
        { text: qsTr("Match the game cursor") },
        { text: qsTr("Capture the mouse and hide cursor") }
    ]
    readonly property var stabilizerOptions: [
        { text: qsTr("Off (raw)") },
        { text: qsTr("Balanced") },
        { text: qsTr("Maximum smoothing") }
    ]
    readonly property var gyroOptions: [
        { text: qsTr("Standard gyro") },
        { text: qsTr("Enhanced (uses compass, less drift)") }
    ]
    readonly property var chordOptions: [
        { text: qsTr("None") },
        { text: qsTr("L + R") },
        { text: qsTr("ZL + ZR") },
        { text: qsTr("A + B") },
        { text: qsTr("X + Y") },
        { text: qsTr("Plus + Minus") }
    ]

    function setOption(key, value) {
        if (advanced) advanced.setOption(key, value);
    }
    function setSw2Bool(key, value) {
        if (advanced) advanced.setSw2Bool(key, value);
    }
    function setSw2Int(key, value) {
        if (advanced) advanced.setSw2Int(key, value);
    }
    function scanModeDescription() {
        const mode = sw2.bleScanMode ?? 0;
        if (mode === 0) return qsTr("Stops scanning as soon as controllers connect.");
        if (mode === 1) return qsTr("Keeps scanning for new controllers while the page is open.");
        return qsTr("Scans only when Find Controllers is pressed.");
    }

    Flickable {
        id: flick
        anchors.fill: parent
        contentWidth: width
        contentHeight: contentColumn.height + 16
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        C.ScrollBar.vertical: C.ScrollBar {}

        Column {
            id: contentColumn
            x: 6
            y: 6
            width: flick.width - 12
            spacing: 10

            GridLayout {
                width: parent.width
                columns: root.pageWidth >= 900 ? 2 : 1
                columnSpacing: 10
                rowSpacing: 10

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    Layout.alignment: Qt.AlignTop
                    spacing: 10

                    SettingsCard {
                        Layout.fillWidth: true
                        spacing: 6
                        title: qsTr("Emulated Devices")

                        SettingsCheckBox {
                            width: parent.width
                            text: qsTr("Keyboard")
                            checked: root.options.keyboardEnabled ?? false
                            onToggled: root.setOption("keyboardEnabled", checked)
                        }
                        SettingsCheckBox {
                            width: parent.width
                            text: qsTr("Mouse")
                            checked: root.options.mouseEnabled ?? false
                            onToggled: root.setOption("mouseEnabled", checked)
                        }
                        RowLayout {
                            width: parent.width
                            spacing: 8
                            SettingsCheckBox {
                                Layout.fillWidth: true
                                Layout.preferredWidth: 1
                                text: qsTr("Touchscreen")
                                checked: root.options.touchscreenEnabled ?? false
                                onToggled: root.setOption("touchscreenEnabled", checked)
                            }
                            SettingsButton {
                                text: qsTr("Advanced")
                                enabled: root.options.touchscreenEnabled ?? false
                                onClicked: root.controllerPage.openTouchscreenConfigDialog()
                            }
                        }
                        RowLayout {
                            width: parent.width
                            spacing: 8
                            SettingsCheckBox {
                                Layout.fillWidth: true
                                Layout.preferredWidth: 1
                                text: qsTr("Debug Controller")
                                checked: root.options.debugEnabled ?? false
                                onToggled: root.setOption("debugEnabled", checked)
                            }
                            SettingsButton {
                                text: qsTr("Configure")
                                enabled: root.options.debugEnabled ?? false
                                onClicked: root.controllerPage.openDebugControllerDialog()
                            }
                        }
                        RowLayout {
                            width: parent.width
                            spacing: 8
                            SettingsCheckBox {
                                Layout.fillWidth: true
                                Layout.preferredWidth: 1
                                text: qsTr("Ring Controller")
                                checked: root.options.enableRingController ?? false
                                onToggled: root.setOption("enableRingController", checked)
                            }
                            SettingsButton {
                                text: qsTr("Configure")
                                enabled: root.options.enableRingController ?? false
                                onClicked: root.controllerPage.openRingControllerDialog()
                            }
                        }
                        RowLayout {
                            width: parent.width
                            spacing: 8
                            SettingsCheckBox {
                                Layout.fillWidth: true
                                Layout.preferredWidth: 1
                                text: qsTr("Infrared Camera")
                                checked: root.options.enableIrSensor ?? false
                                enabled: root.cameraAvailable
                                onToggled: root.setOption("enableIrSensor", checked)
                            }
                            SettingsButton {
                                text: qsTr("Configure")
                                enabled: root.cameraAvailable
                                onClicked: root.controllerPage.openCameraDialog()
                            }
                        }
                    }

                    SettingsCard {
                        Layout.fillWidth: true
                        spacing: 6
                        title: qsTr("Other")

                        SettingsCheckBox {
                            width: parent.width
                            text: qsTr("Emulate Analog with Keyboard Input")
                            checked: root.options.emulateAnalogKeyboard ?? false
                            onToggled: root.setOption("emulateAnalogKeyboard", checked)
                        }
                        SettingsCheckBox {
                            width: parent.width
                            text: qsTr("Enable UDP controllers")
                            toolTip: qsTr("Required for CemuhookUDP motion input. Motion / Touch is configured from the Gyro badge on the Controllers view.")
                            checked: root.options.enableUdpController ?? false
                            onToggled: root.setOption("enableUdpController", checked)
                        }
                        SettingsCheckBox {
                            width: parent.width
                            text: qsTr("Controller navigation")
                            checked: root.options.controllerNavigation ?? false
                            onToggled: root.setOption("controllerNavigation", checked)
                        }
                        RowLayout {
                            width: parent.width
                            spacing: 6
                            SettingsCheckBox {
                                Layout.fillWidth: true
                                Layout.preferredWidth: 1
                                text: qsTr("Enable direct JoyCon driver")
                                toolTip: qsTr("Requires restarting Eglantine")
                                checked: root.options.enableJoyconDriver ?? false
                                onToggled: root.setOption("enableJoyconDriver", checked)
                            }
                            Rectangle {
                                visible: root.isWindows
                                radius: theme.controlRadius
                                color: theme.button
                                implicitWidth: winChip.implicitWidth + 12
                                implicitHeight: 18
                                Text {
                                    id: winChip
                                    anchors.centerIn: parent
                                    text: qsTr("Requires restart")
                                    color: theme.muted
                                    font.pixelSize: Math.max(8, theme.fontSize - 3)
                                }
                            }
                        }
                        RowLayout {
                            width: parent.width
                            spacing: 6
                            SettingsCheckBox {
                                Layout.fillWidth: true
                                Layout.preferredWidth: 1
                                text: qsTr("Enable direct Pro Controller Driver [EXPERIMENTAL]")
                                toolTip: qsTr("Requires restarting Eglantine")
                                checked: root.options.enableProconDriver ?? false
                                onToggled: root.setOption("enableProconDriver", checked)
                            }
                        }
                        SettingsCheckBox {
                            width: parent.width
                            text: qsTr("Use random Amiibo ID")
                            toolTip: qsTr("Allows unlimited uses of the same Amiibo in games that would otherwise limit you to one use.")
                            checked: root.options.randomAmiiboId ?? false
                            onToggled: root.setOption("randomAmiiboId", checked)
                        }
                        RowLayout {
                            width: parent.width
                            spacing: 8
                            Text {
                                Layout.fillWidth: true
                                Layout.preferredWidth: 1
                                text: qsTr("Mouse panning")
                                color: theme.text
                                font.pixelSize: theme.fontSize
                            }
                            SettingsButton {
                                text: qsTr("Configure")
                                onClicked: root.controllerPage.openMousePanningDialog()
                            }
                        }
                        SettingsCheckBox {
                            width: parent.width
                            text: qsTr("Enable all controllers")
                            toolTip: qsTr("Adds legacy controllers to the Type lists.")
                            checked: root.options.enableAllControllers ?? false
                            onToggled: root.setOption("enableAllControllers", checked)
                        }
                        SettingsCheckBox {
                            width: parent.width
                            visible: root.isWindows
                            text: qsTr("Enable XInput 8 player support (disables web applet)")
                            toolTip: qsTr("Requires restarting Eglantine")
                            checked: root.options.enableRawInput ?? false
                            onToggled: root.setOption("enableRawInput", checked)
                        }
                        SettingsCheckBox {
                            width: parent.width
                            visible: root.isWindows
                            text: qsTr("Disable SDL WGI/XInput")
                            toolTip: qsTr("Disables SDL's GUIDE button hack and may affect trigger, rumble and other SDL features.")
                            checked: root.options.disableWgiXinput ?? false
                            onToggled: root.setOption("disableWgiXinput", checked)
                        }
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    Layout.alignment: Qt.AlignTop
                    spacing: 10
                    visible: root.sw2Available

                    SettingsCard {
                        Layout.fillWidth: true
                        spacing: 8
                        title: qsTr("Switch 2 Controllers")

                        RowLayout {
                            width: parent.width
                            spacing: 6
                            Text {
                                Layout.fillWidth: true
                                Layout.preferredWidth: 1
                                text: root.advanced ? root.advanced.sw2StatusText : ""
                                color: theme.text
                                font.pixelSize: Math.max(10, theme.fontSize - 1)
                                wrapMode: Text.Wrap
                            }
                            Rectangle {
                                radius: 9
                                color: root.advanced && root.advanced.sw2Scanning
                                       ? theme.withAlpha(theme.highlight, 0.10) : theme.dark
                                border.width: 1
                                border.color: root.advanced && root.advanced.sw2Scanning ? theme.withAlpha(theme.highlight, 0.6) : theme.border
                                implicitWidth: scanBadge.implicitWidth + 14
                                implicitHeight: 20
                                Text {
                                    id: scanBadge
                                    anchors.centerIn: parent
                                    text: root.advanced ? root.advanced.sw2ScannerBadge : ""
                                    color: root.advanced && root.advanced.sw2Scanning ? theme.highlight : theme.muted
                                    font.pixelSize: Math.max(8, theme.fontSize - 3)
                                    font.bold: root.advanced && root.advanced.sw2Scanning
                                }
                            }
                        }

                        Text {
                            width: parent.width
                            text: root.scanModeDescription()
                            color: theme.muted
                            font.pixelSize: Math.max(9, theme.fontSize - 2)
                            wrapMode: Text.WordWrap
                        }

                        Flow {
                            width: parent.width
                            spacing: 6

                            SettingsButton {
                                text: root.advanced && root.advanced.sw2Scanning ? qsTr("Stop Searching") : qsTr("Find Controllers")
                                toolTip: qsTr("Search for Switch 2 controllers in pairing mode.")
                                onClicked: root.advanced.toggleSw2Scan()
                            }
                            SettingsButton {
                                text: qsTr("Join / Split Joy-Con")
                                toolTip: qsTr("Switch between one combined Joy-Con 2 pair and two separate controllers.")
                                onClicked: root.advanced.toggleSw2JoinSplit()
                            }
                            SettingsButton {
                                text: qsTr("Open Settings…")
                                toolTip: qsTr("Open Switch 2 connection, motion, vibration and button settings.")
                                onClicked: root.advanced.openSwitch2ConfigDialog()
                            }
                        }

                        Text {
                            text: qsTr("Find Controller")
                            color: theme.muted
                            font.pixelSize: Math.max(9, theme.fontSize - 2)
                        }
                        Repeater {
                            model: root.advanced ? root.advanced.sw2FinderTiles : []
                            RowLayout {
                                width: parent.width
                                spacing: 6
                                SettingsButton {
                                    id: findButton
                                    Layout.fillWidth: true
                                    Layout.preferredWidth: 1
                                    text: modelData.label
                                    enabled: modelData.hasSlot
                                    toolTip: modelData.toolTip
                                    property bool holding: false
                                    Timer {
                                        id: findHoldTimer
                                        interval: 250
                                        repeat: false
                                        onTriggered: {
                                            findButton.holding = true;
                                            if (root.advanced) {
                                                root.advanced.sw2FinderHold(modelData.slot);
                                            }
                                        }
                                    }
                                    onPressed: {
                                        holding = false;
                                        findHoldTimer.start();
                                    }
                                    onReleased: {
                                        findHoldTimer.stop();
                                        if (holding) {
                                            holding = false;
                                            if (root.advanced) root.advanced.sw2FinderStop();
                                        } else if (root.advanced && modelData.hasSlot) {
                                            root.advanced.sw2FinderTap(modelData.slot);
                                        }
                                    }
                                    onCanceled: {
                                        findHoldTimer.stop();
                                        if (holding) {
                                            holding = false;
                                            if (root.advanced) root.advanced.sw2FinderStop();
                                        }
                                    }
                                }
                                SettingsButton {
                                    Layout.preferredWidth: 84
                                    text: modelData.active ? qsTr("Stop") : qsTr("Ring 5s")
                                    enabled: modelData.hasSlot
                                    toolTip: modelData.active ? qsTr("Stop the locating chirp")
                                                               : qsTr("Play a 5-second locating chirp")
                                    onClicked: {
                                        if (!root.advanced) return;
                                        if (modelData.active) {
                                            root.advanced.sw2FinderStop();
                                        } else {
                                            root.advanced.sw2FinderRing(modelData.slot, 5000);
                                        }
                                    }
                                }
                            }
                        }
                        Text {
                            width: parent.width
                            text: qsTr("Click a connected controller for a short vibrate pulse, press and hold (>250 ms) for the audible locating chirp, or Ring 5s for a 5-second chime.")
                            color: theme.muted
                            font.pixelSize: Math.max(9, theme.fontSize - 2)
                            wrapMode: Text.WordWrap
                        }

                        SettingsCheckBox {
                            width: parent.width
                            text: qsTr("Bond controllers to this PC (opt-in)")
                            toolTip: qsTr("Stores this PC's Bluetooth address in the Switch 2 controller for button-press reconnects. This replaces the controller's bonded host, so leave it off if you also use the controller with a Switch 2 console.")
                            checked: root.sw2.bondToHost ?? false
                            onToggled: root.setSw2Bool("bondToHost", checked)
                        }
                        Text {
                            width: parent.width
                            text: qsTr("Bonding stores this PC as the controller's host so it reconnects without SYNC. It can replace the controller's bond to a Switch 2 console; enable only while the controller is in SYNC pairing mode.")
                            color: theme.muted
                            font.pixelSize: Math.max(9, theme.fontSize - 2)
                            wrapMode: Text.WordWrap
                        }

                        SettingsCheckBox {
                            width: parent.width
                            text: qsTr("Use Joy-Con 2 as a mouse")
                            toolTip: qsTr("Lets a Joy-Con 2 optical sensor move the in-game pointer. You can still use your PC mouse.")
                            checked: root.sw2.mouseEnabled ?? true
                            onToggled: root.setSw2Bool("mouseEnabled", checked)
                        }

                        Text {
                            text: qsTr("Mouse input")
                            color: theme.muted
                            font.pixelSize: Math.max(9, theme.fontSize - 2)
                        }
                        SettingsComboBox {
                            width: parent.width
                            options: root.mouseSourceOptions
                            currentIndex: root.sw2.mouseSource ?? 0
                            enabled: root.sw2.mouseEnabled ?? true
                            onActivated: function(index) { root.setSw2Int("mouseSource", index) }
                        }

                        Text {
                            text: qsTr("Mouse hand")
                            color: theme.muted
                            font.pixelSize: Math.max(9, theme.fontSize - 2)
                        }
                        SettingsComboBox {
                            width: parent.width
                            options: root.mouseHandOptions
                            currentIndex: root.sw2.mouseHand ?? 0
                            enabled: root.sw2.mouseEnabled ?? true
                            onActivated: function(index) { root.setSw2Int("mouseHand", index) }
                        }

                        Text {
                            text: qsTr("Mouse sensitivity")
                            color: theme.muted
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
                                value: root.sw2.mouseSensitivity ?? 100
                                onMoved: root.setSw2Int("mouseSensitivity", Math.round(value))
                            }
                            SettingsSpinBox {
                                Layout.preferredWidth: 112
                                from: 1
                                to: 1000
                                suffix: "%"
                                value: root.sw2.mouseSensitivity ?? 100
                                onValueModified: function(v) { root.setSw2Int("mouseSensitivity", v) }
                            }
                        }

                        RowLayout {
                            width: parent.width
                            spacing: 6

                            Rectangle {
                                radius: 5
                                color: advancedMouse.containsMouse ? theme.midlight : theme.dark
                                border.width: 1
                                border.color: advancedMouse.containsMouse ? theme.borderLight : theme.border
                                implicitWidth: advToggleText.implicitWidth + 16
                                implicitHeight: 26
                                Text {
                                    id: advToggleText
                                    anchors.centerIn: parent
                                    text: root.showAdvanced ? qsTr("Hide advanced") : qsTr("Show advanced")
                                    color: theme.buttonText
                                    font.pixelSize: Math.max(9, theme.fontSize - 1)
                                }
                                MouseArea {
                                    id: advancedMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    onClicked: root.showAdvanced = !root.showAdvanced
                                }
                            }
                        }

                        ColumnLayout {
                            width: parent.width
                            visible: root.showAdvanced
                            spacing: 8

                            Text {
                                text: qsTr("When searching for controllers")
                                color: theme.muted
                                font.pixelSize: Math.max(9, theme.fontSize - 2)
                            }
                            SettingsComboBox {
                                Layout.fillWidth: true
                                options: root.scanModeOptions
                                currentIndex: root.sw2.bleScanMode ?? 0
                                onActivated: function(index) { root.setSw2Int("bleScanMode", index) }
                            }

                            Text {
                                text: qsTr("PC mouse cursor")
                                color: theme.muted
                                font.pixelSize: Math.max(9, theme.fontSize - 2)
                            }
                            SettingsComboBox {
                                Layout.fillWidth: true
                                options: root.cursorModeOptions
                                currentIndex: root.sw2.pcCursorMode ?? 0
                                onActivated: function(index) { root.setSw2Int("pcCursorMode", index) }
                            }
                            SettingsCheckBox {
                                Layout.fillWidth: true
                                text: qsTr("Map mouse clicks to R / ZR")
                                checked: root.sw2.pcClickMap ?? true
                                onToggled: root.setSw2Bool("pcClickMap", checked)
                            }
                            SettingsCheckBox {
                                Layout.fillWidth: true
                                text: qsTr("Use WASD as the left stick")
                                checked: root.sw2.pcWasdStick ?? false
                                onToggled: root.setSw2Bool("pcWasdStick", checked)
                            }
                            Text {
                                Layout.fillWidth: true
                                text: qsTr("Press F9 to toggle PC mouse input. Esc releases the mouse.")
                                color: theme.muted
                                font.pixelSize: Math.max(9, theme.fontSize - 2)
                                wrapMode: Text.WordWrap
                            }

                            Text {
                                text: qsTr("Lift-off distance")
                                color: theme.muted
                                font.pixelSize: Math.max(9, theme.fontSize - 2)
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                SettingsSlider {
                                    Layout.fillWidth: true
                                    from: 100
                                    to: 2500
                                    stepSize: 1
                                    value: root.sw2.liftoffThreshold ?? 1000
                                    onMoved: root.setSw2Int("liftoffThreshold", Math.round(value))
                                }
                                SettingsSpinBox {
                                    Layout.preferredWidth: 112
                                    from: 100
                                    to: 2500
                                    value: root.sw2.liftoffThreshold ?? 1000
                                    onValueModified: function(v) { root.setSw2Int("liftoffThreshold", v) }
                                }
                            }
                            SettingsCheckBox {
                                Layout.fillWidth: true
                                text: qsTr("Smooth mouse movement")
                                checked: root.sw2.smoothing1000hz ?? true
                                onToggled: root.setSw2Bool("smoothing1000hz", checked)
                            }

                            Text {
                                text: qsTr("Mouse movement stabilizer")
                                color: theme.muted
                                font.pixelSize: Math.max(9, theme.fontSize - 2)
                            }
                            SettingsComboBox {
                                Layout.fillWidth: true
                                options: root.stabilizerOptions
                                currentIndex: root.sw2.stabilizer ?? 1
                                onActivated: function(index) { root.setSw2Int("stabilizer", index) }
                            }

                            Text {
                                text: qsTr("Gyro mode")
                                color: theme.muted
                                font.pixelSize: Math.max(9, theme.fontSize - 2)
                            }
                            SettingsComboBox {
                                Layout.fillWidth: true
                                options: root.gyroOptions
                                currentIndex: root.sw2.gyroMode ?? 1
                                onActivated: function(index) { root.setSw2Int("gyroMode", index) }
                            }
                            SettingsCheckBox {
                                Layout.fillWidth: true
                                text: qsTr("Keep motion level horizontally")
                                checked: root.sw2.horizonLock ?? false
                                onToggled: root.setSw2Bool("horizonLock", checked)
                            }
                            SettingsCheckBox {
                                Layout.fillWidth: true
                                text: qsTr("Combine both Joy-Con 2 motion sensors")
                                checked: root.sw2.djgEnabled ?? false
                                onToggled: root.setSw2Bool("djgEnabled", checked)
                            }

                            Text {
                                text: qsTr("Light vibration boost")
                                color: theme.muted
                                font.pixelSize: Math.max(9, theme.fontSize - 2)
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                SettingsSlider {
                                    Layout.fillWidth: true
                                    from: 0
                                    to: 100
                                    stepSize: 1
                                    value: root.sw2.weakBoost ?? 0
                                    onMoved: root.setSw2Int("weakBoost", Math.round(value))
                                }
                                SettingsSpinBox {
                                    Layout.preferredWidth: 112
                                    from: 0
                                    to: 100
                                    suffix: "%"
                                    value: root.sw2.weakBoost ?? 0
                                    onValueModified: function(v) { root.setSw2Int("weakBoost", v) }
                                }
                            }
                            Text {
                                text: qsTr("Joy-Con 2 vibration strength")
                                color: theme.muted
                                font.pixelSize: Math.max(9, theme.fontSize - 2)
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                SettingsSlider {
                                    Layout.fillWidth: true
                                    from: 0
                                    to: 150
                                    stepSize: 1
                                    value: root.sw2.jc2Strength ?? 100
                                    onMoved: root.setSw2Int("jc2Strength", Math.round(value))
                                }
                                SettingsSpinBox {
                                    Layout.preferredWidth: 112
                                    from: 0
                                    to: 150
                                    suffix: "%"
                                    value: root.sw2.jc2Strength ?? 100
                                    onValueModified: function(v) { root.setSw2Int("jc2Strength", v) }
                                }
                            }
                            Text {
                                text: qsTr("Pro Controller 2 vibration strength")
                                color: theme.muted
                                font.pixelSize: Math.max(9, theme.fontSize - 2)
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                SettingsSlider {
                                    Layout.fillWidth: true
                                    from: 0
                                    to: 150
                                    stepSize: 1
                                    value: root.sw2.pro2Strength ?? 100
                                    onMoved: root.setSw2Int("pro2Strength", Math.round(value))
                                }
                                SettingsSpinBox {
                                    Layout.preferredWidth: 112
                                    from: 0
                                    to: 150
                                    suffix: "%"
                                    value: root.sw2.pro2Strength ?? 100
                                    onValueModified: function(v) { root.setSw2Int("pro2Strength", v) }
                                }
                            }

                            Text {
                                text: qsTr("GL button action")
                                color: theme.muted
                                font.pixelSize: Math.max(9, theme.fontSize - 2)
                            }
                            ExtraButtonComboBox {
                                Layout.fillWidth: true
                                currentIndex: root.sw2.glAction ?? 0
                                onActivated: function(index) { root.setSw2Int("glAction", index) }
                            }
                            SettingsComboBox {
                                Layout.fillWidth: true
                                visible: (root.sw2.glAction ?? 0) === 19
                                options: root.chordOptions
                                currentIndex: root.sw2.glChord ?? 0
                                onActivated: function(index) { root.setSw2Int("glChord", index) }
                            }
                            Text {
                                text: qsTr("GR button action")
                                color: theme.muted
                                font.pixelSize: Math.max(9, theme.fontSize - 2)
                            }
                            ExtraButtonComboBox {
                                Layout.fillWidth: true
                                currentIndex: root.sw2.grAction ?? 0
                                onActivated: function(index) { root.setSw2Int("grAction", index) }
                            }
                            SettingsComboBox {
                                Layout.fillWidth: true
                                visible: (root.sw2.grAction ?? 0) === 19
                                options: root.chordOptions
                                currentIndex: root.sw2.grChord ?? 0
                                onActivated: function(index) { root.setSw2Int("grChord", index) }
                            }
                            Text {
                                text: qsTr("C button action")
                                color: theme.muted
                                font.pixelSize: Math.max(9, theme.fontSize - 2)
                            }
                            ExtraButtonComboBox {
                                Layout.fillWidth: true
                                currentIndex: root.sw2.cAction ?? 0
                                onActivated: function(index) { root.setSw2Int("cAction", index) }
                            }
                            SettingsComboBox {
                                Layout.fillWidth: true
                                visible: (root.sw2.cAction ?? 0) === 19
                                options: root.chordOptions
                                currentIndex: root.sw2.cChord ?? 0
                                onActivated: function(index) { root.setSw2Int("cChord", index) }
                            }
                        }
                    }

                    SettingsCard {
                        Layout.fillWidth: true
                        spacing: 8
                        title: qsTr("PC Mouse, Trackpad & Hybrid")
                        readonly property var slot: root.advanced ? root.advanced.sw2MouseSlotSettings : ({})

                        Text {
                            width: parent.width
                            text: qsTr("Configure independent PC mice, trackpads, or Joy-Con 1 controllers taped to a mouse for Players 1–4 without a Joy-Con 2.")
                            color: theme.muted
                            font.pixelSize: Math.max(9, theme.fontSize - 2)
                            wrapMode: Text.WordWrap
                        }

                        SettingsComboBox {
                            width: parent.width
                            options: [
                                { text: qsTr("Custom / Per-Hand Settings") },
                                { text: qsTr("Native Joy-Con 2 (1:1 Hardware)") },
                                { text: qsTr("Single PC Mouse / Laptop Trackpad (Right Hand)") },
                                { text: qsTr("Dual PC Mice (Left + Right Independent)") },
                                { text: qsTr("Hybrid: Joy-Con 1 Taped to Mouse / Trackpad (Right)") },
                                { text: qsTr("Dual Hybrid: 2x Joy-Con 1 + 2x PC Mice") }
                            ]
                            currentIndex: root.advanced ? root.advanced.sw2MouseSlotSettings.preset ?? 0 : 0
                            onActivated: function(index) {
                                if (root.advanced) root.advanced.applySw2MousePreset(index);
                            }
                        }

                        Text {
                            text: qsTr("Left hand PC/trackpad sensitivity")
                            color: theme.muted
                            font.pixelSize: Math.max(9, theme.fontSize - 2)
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            SettingsSlider {
                                Layout.fillWidth: true
                                from: 1
                                to: 1000
                                stepSize: 1
                                value: root.advanced ? root.advanced.sw2MouseSlotSettings.leftSensitivity ?? 100 : 100
                                onMoved: if (root.advanced) root.advanced.setSw2MouseSlotInt("leftSensitivity", Math.round(value))
                            }
                            SettingsSpinBox {
                                Layout.preferredWidth: 112
                                from: 1
                                to: 1000
                                suffix: "%"
                                value: root.advanced ? root.advanced.sw2MouseSlotSettings.leftSensitivity ?? 100 : 100
                                onValueModified: function(v) {
                                    if (root.advanced) root.advanced.setSw2MouseSlotInt("leftSensitivity", v);
                                }
                            }
                        }

                        Text {
                            text: qsTr("Right hand PC/trackpad sensitivity")
                            color: theme.muted
                            font.pixelSize: Math.max(9, theme.fontSize - 2)
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            SettingsSlider {
                                Layout.fillWidth: true
                                from: 1
                                to: 1000
                                stepSize: 1
                                value: root.advanced ? root.advanced.sw2MouseSlotSettings.rightSensitivity ?? 100 : 100
                                onMoved: if (root.advanced) root.advanced.setSw2MouseSlotInt("rightSensitivity", Math.round(value))
                            }
                            SettingsSpinBox {
                                Layout.preferredWidth: 112
                                from: 1
                                to: 1000
                                suffix: "%"
                                value: root.advanced ? root.advanced.sw2MouseSlotSettings.rightSensitivity ?? 100 : 100
                                onValueModified: function(v) {
                                    if (root.advanced) root.advanced.setSw2MouseSlotInt("rightSensitivity", v);
                                }
                            }
                        }

                        Text {
                            text: qsTr("Hybrid / PC mouse activation")
                            color: theme.muted
                            font.pixelSize: Math.max(9, theme.fontSize - 2)
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6
                            SettingsComboBox {
                                Layout.fillWidth: true
                                Layout.preferredWidth: 1
                                options: [
                                    { text: qsTr("Always Active") },
                                    { text: qsTr("Auto on Motion") },
                                    { text: qsTr("Toggle (F9)") }
                                ]
                                currentIndex: root.advanced ? root.advanced.sw2MouseSlotSettings.activation ?? 0 : 0
                                onActivated: function(index) {
                                    if (root.advanced) root.advanced.setSw2MouseSlotInt("activation", index);
                                }
                            }
                            SettingsSpinBox {
                                Layout.preferredWidth: 120
                                from: 50
                                to: 30000
                                suffix: qsTr(" ms")
                                enabled: root.advanced && (root.advanced.sw2MouseSlotSettings.activation ?? 0) === 1
                                value: root.advanced ? root.advanced.sw2MouseSlotSettings.timeoutMs ?? 1000 : 1000
                                onValueModified: function(v) {
                                    if (root.advanced) root.advanced.setSw2MouseSlotInt("timeoutMs", v);
                                }
                            }
                        }

                        SettingsCheckBox {
                            width: parent.width
                            text: qsTr("Spoof Joy-Con 2 rail-down IMU (recommended for Joy-Con 1 taped to a mouse)")
                            checked: root.advanced ? root.advanced.sw2MouseSlotSettings.spoofImu ?? false : false
                            onToggled: if (root.advanced) root.advanced.setSw2MouseSlotBool("spoofImu", checked)
                        }

                        SettingsButton {
                            text: qsTr("Bind Mice & Live Test…")
                            toolTip: qsTr("Bind each PC mouse or hybrid Joy-Con 1 per player and hand, and test live movement.")
                            onClicked: if (root.advanced) root.advanced.openSwitch2MouseDialog()
                        }
                    }
                }
            }
        }
    }
}
