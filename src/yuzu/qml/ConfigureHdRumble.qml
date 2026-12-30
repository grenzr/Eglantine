// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

Rectangle {
    id: root

    readonly property color mutedText: Qt.rgba((theme.text.r * 3 + theme.window.r) / 4,
                                               (theme.text.g * 3 + theme.window.g) / 4,
                                               (theme.text.b * 3 + theme.window.b) / 4, 1)
    readonly property color calloutColor: Qt.rgba((theme.window.r + theme.base.r) / 2,
                                                  (theme.window.g + theme.base.g) / 2,
                                                  (theme.window.b + theme.base.b) / 2, 1)
    readonly property var rows: hdRumble.rows

    implicitWidth: 640
    implicitHeight: 640
    color: theme.window
    focus: true

    Keys.onEscapePressed: dialog.reject()

    component Divider: Rectangle {
        Layout.fillWidth: true
        width: parent ? parent.width : 0
        implicitHeight: 1
        color: theme.mid
    }

    component Note: Text {
        Layout.fillWidth: true
        width: parent ? parent.width : 0
        color: root.mutedText
        font.pixelSize: theme.fontSize
        wrapMode: Text.WordWrap
        textFormat: Text.StyledText
        onLinkActivated: function(link) {
            Qt.openUrlExternally(link);
        }
    }

    component Callout: Rectangle {
        id: callout

        property string text
        property bool warning: false

        width: parent ? parent.width : 0
        Layout.fillWidth: true
        implicitHeight: calloutRow.implicitHeight + 12
        radius: theme.smallRadius
        color: root.calloutColor
        border.width: 1
        border.color: theme.border

        RowLayout {
            id: calloutRow
            anchors.fill: parent
            anchors.leftMargin: 8
            anchors.rightMargin: 8
            anchors.topMargin: 6
            anchors.bottomMargin: 6
            spacing: 8

            Text {
                Layout.alignment: Qt.AlignTop
                Layout.preferredWidth: 16
                horizontalAlignment: Text.AlignHCenter
                text: callout.warning ? "\u26A0" : "\u2139"
                color: callout.warning ? theme.warning : theme.highlight
                font.pixelSize: theme.fontSize + 2
            }

            Text {
                Layout.fillWidth: true
                text: callout.text
                color: theme.text
                font.pixelSize: theme.fontSize
                wrapMode: Text.WordWrap
            }
        }
    }

    component Collapsible: Column {
        id: collapsible

        property string title
        property bool open: false
        default property alias content: collapsibleBody.data

        width: parent ? parent.width : 0
        Layout.fillWidth: true
        spacing: 6

        Rectangle {
            width: headText.implicitWidth + 16
            height: 26
            radius: theme.smallRadius
            color: headMouse.containsMouse ? theme.midlight : "transparent"

            Text {
                id: headText
                anchors.verticalCenter: parent.verticalCenter
                x: 8
                text: (collapsible.open ? "\u25BE " : "\u25B8 ") + collapsible.title
                color: theme.text
                font.pixelSize: theme.fontSize
            }

            MouseArea {
                id: headMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: collapsible.open = !collapsible.open
            }
        }

        Column {
            id: collapsibleBody
            width: parent.width
            spacing: 10
            visible: collapsible.open
        }
    }

    component OptionRow: Item {
        id: optionRow

        required property int rowIndex
        readonly property var row: root.rows[rowIndex]

        width: parent ? parent.width : 0
        implicitHeight: optionLayout.implicitHeight + 12

        RowLayout {
            id: optionLayout
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            spacing: 12

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 3

                Text {
                    Layout.fillWidth: true
                    text: optionRow.row.label
                    color: optionRow.row.enabled ? theme.text : theme.disabledText
                    font.pixelSize: theme.fontSize
                    wrapMode: Text.WordWrap
                }

                Note {
                    visible: optionRow.row.help.length > 0
                    text: optionRow.row.help
                    textFormat: Text.PlainText
                }
            }

            SettingsCheckBox {
                visible: optionRow.row.kind === 0
                enabled: optionRow.row.enabled
                Accessible.name: optionRow.row.label
                checked: optionRow.row.value !== 0
                toolTip: optionRow.row.help
                tooltipHost: root
                onToggled: hdRumble.setValue(optionRow.row.key, checked ? 1 : 0)
            }

            SettingsComboBox {
                visible: optionRow.row.kind === 2
                enabled: optionRow.row.enabled
                Layout.preferredWidth: 180
                options: optionRow.row.choices.map(choice => ({ text: choice }))
                currentIndex: optionRow.row.value
                toolTip: optionRow.row.help
                tooltipHost: root
                onActivated: function(index) {
                    hdRumble.setValue(optionRow.row.key, index);
                }
            }

            RowLayout {
                visible: optionRow.row.kind !== 0 && optionRow.row.kind !== 2
                enabled: optionRow.row.enabled
                spacing: 8

                SettingsSlider {
                    Layout.minimumWidth: 120
                    from: optionRow.row.min
                    to: optionRow.row.max
                    stepSize: optionRow.row.step
                    snapMode: C.Slider.SnapAlways
                    value: optionRow.row.value
                    onMoved: hdRumble.setValue(optionRow.row.key, Math.round(value))
                }

                SettingsSpinBox {
                    Layout.preferredWidth: 120
                    from: optionRow.row.min
                    to: optionRow.row.max
                    suffix: qsTr("%")
                    value: optionRow.row.value
                    toolTip: optionRow.row.help
                    tooltipHost: root
                    onValueModified: function(value) {
                        hdRumble.setValue(optionRow.row.key, value);
                    }
                }
            }
        }
    }

    component Sw2SliderRow: RowLayout {
        id: sw2Row

        property string labelText
        property string settingKey
        property int maximum

        readonly property int currentValue: hdRumble.sw2Settings[settingKey] ?? 0

        width: parent ? parent.width : 0
        spacing: 8

        Text {
            Layout.fillWidth: true
            text: sw2Row.labelText
            color: theme.text
            font.pixelSize: theme.fontSize
            wrapMode: Text.WordWrap
        }

        SettingsSlider {
            Layout.minimumWidth: 120
            from: 0
            to: sw2Row.maximum
            stepSize: 1
            snapMode: C.Slider.SnapAlways
            value: sw2Row.currentValue
            onMoved: hdRumble.setSw2Setting(sw2Row.settingKey, Math.round(value))
        }

        SettingsSpinBox {
            Layout.preferredWidth: 120
            from: 0
            to: sw2Row.maximum
            suffix: qsTr("%")
            value: sw2Row.currentValue
            onValueModified: function(value) {
                hdRumble.setSw2Setting(sw2Row.settingKey, value);
            }
        }
    }

    component DeviceCard: Rectangle {
        id: deviceCard

        required property var card

        width: parent ? parent.width : 0
        Layout.fillWidth: true
        implicitHeight: cardColumn.implicitHeight + 22
        radius: theme.compactRadius
        color: "transparent"
        border.width: 1
        border.color: theme.border

        Column {
            id: cardColumn
            x: 14
            y: 10
            width: parent.width - 28
            spacing: 6

            RowLayout {
                width: parent.width
                spacing: 10

                Text {
                    Layout.fillWidth: true
                    text: deviceCard.card.title
                    color: theme.text
                    font.pixelSize: theme.fontSize
                    font.bold: true
                    elide: Text.ElideRight
                }

                Rectangle {
                    visible: deviceCard.card.connected
                    implicitWidth: statusText.implicitWidth + 16
                    implicitHeight: statusText.implicitHeight + 4
                    radius: height / 2
                    color: "transparent"
                    border.width: 1
                    border.color: theme.border

                    Text {
                        id: statusText
                        anchors.centerIn: parent
                        text: deviceCard.card.status
                        color: theme.text
                        font.pixelSize: theme.fontSize
                    }
                }
            }

            Divider {}

            Repeater {
                model: deviceCard.card.rows

                delegate: Column {
                    id: basicRow

                    required property int modelData
                    required property int index

                    width: cardColumn.width

                    Divider {
                        visible: basicRow.index > 0
                    }

                    OptionRow {
                        rowIndex: basicRow.modelData
                    }
                }
            }

            Note {
                visible: deviceCard.card.device === 4 && hdRumble.xboxNoTriggers
                text: qsTr("This controller has no trigger motors.")
            }

            RowLayout {
                width: parent.width
                visible: deviceCard.card.device === 4 && hdRumble.rawInputOffered
                spacing: 8

                Text {
                    Layout.fillWidth: true
                    text: qsTr("Trigger rumble needs \"XInput 8 player support\".")
                    color: theme.text
                    font.pixelSize: theme.fontSize
                    wrapMode: Text.WordWrap
                }

                SettingsButton {
                    text: qsTr("Turn it on")
                    onClicked: hdRumble.enableRawInput()
                }
            }

            Note {
                visible: deviceCard.card.device === 4
                text: qsTr("Trigger rumble works only with official Xbox controllers. Most wireless receivers drive just the grip motors.")
            }

            Divider {}

            Collapsible {
                title: qsTr("Advanced")

                Repeater {
                    model: deviceCard.card.advancedRows

                    delegate: Column {
                        id: advancedRow

                        required property int modelData
                        required property int index

                        width: parent ? parent.width : 0

                        Divider {
                            visible: advancedRow.index > 0
                        }

                        OptionRow {
                            rowIndex: advancedRow.modelData
                        }
                    }
                }
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.leftMargin: 16
        anchors.rightMargin: 16
        anchors.topMargin: 12
        anchors.bottomMargin: 12
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            spacing: 10

            Text {
                Layout.fillWidth: true
                text: qsTr("HD Rumble")
                color: theme.text
                font.pixelSize: Math.round(theme.fontSize * 1.2)
                font.weight: Font.DemiBold
            }

            SettingsButton {
                objectName: "defaultsButton"
                text: qsTr("Defaults")
                onClicked: hdRumble.restoreDefaults()
            }

            SettingsButton {
                objectName: "testRumbleButton"
                text: qsTr("Test rumble")
                onClicked: hdRumble.testRumble()
            }
        }

        Text {
            Layout.fillWidth: true
            visible: !hdRumble.libraryLoaded
            text: qsTr("renhdrum.dll was not found next to the emulator, so the controllers use the standard rumble. Get it from <a href=\"https://github.com/trzz1214/RenHDrum/releases\">the RenHDrum releases</a> and restart the emulator.")
            textFormat: Text.StyledText
            linkColor: theme.highlight
            color: theme.text
            font.pixelSize: theme.fontSize
            wrapMode: Text.WordWrap
            onLinkActivated: function(link) {
                Qt.openUrlExternally(link);
            }
        }

        Divider {}

        Flickable {
            id: scroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: width
            contentHeight: body.implicitHeight
            boundsBehavior: Flickable.StopAtBounds
            clip: true
            C.ScrollBar.vertical: C.ScrollBar {}

            Column {
                id: body
                width: scroll.width - 12
                spacing: 10

                Callout {
                    visible: hdRumble.sw2Available && hdRumble.sw2Connected
                    text: qsTr("Native Switch 2 HD Rumble 2 Ready (switch2_native)") + "\n" + hdRumble.sw2StatusSummary
                }

                Column {
                    visible: hdRumble.sw2Available
                    width: parent ? parent.width : 0
                    spacing: 8

                    Flow {
                        width: parent.width
                        spacing: 6

                        Repeater {
                            model: hdRumble.sw2Tests

                            delegate: SettingsButton {
                                required property var modelData
                                text: modelData.label
                                onClicked: hdRumble.runSw2RumbleTest(modelData.kind)
                            }
                        }
                    }

                    RowLayout {
                        width: parent ? parent.width : 0
                        spacing: 6

                        Text {
                            text: qsTr("Find Controller:")
                            color: theme.text
                            font.pixelSize: theme.fontSize
                            Layout.alignment: Qt.AlignVCenter
                        }

                        Repeater {
                            model: hdRumble.sw2Finders

                            delegate: RowLayout {
                                id: finderTile
                                required property var modelData
                                spacing: 4

                                SettingsButton {
                                    id: finderButton
                                    property bool holding: false
                                    text: finderTile.modelData.label
                                    enabled: finderTile.modelData.online
                                    onPressed: {
                                        holding = false;
                                        holdTimer.start();
                                    }
                                    onReleased: {
                                        holdTimer.stop();
                                        if (holding) {
                                            holding = false;
                                            hdRumble.sw2FinderStop();
                                        } else if (finderTile.modelData.online) {
                                            hdRumble.sw2FinderTap(finderTile.modelData.slot);
                                        }
                                    }

                                    Timer {
                                        id: holdTimer
                                        interval: 250
                                        onTriggered: {
                                            finderButton.holding = true;
                                            hdRumble.sw2FinderHold(finderTile.modelData.slot);
                                        }
                                    }
                                }

                                SettingsButton {
                                    text: finderTile.modelData.active ? qsTr("Stop") : qsTr("Ring 5s")
                                    enabled: finderTile.modelData.online
                                    onClicked: hdRumble.sw2FinderRing(finderTile.modelData.slot)
                                }
                            }
                        }

                        Item {
                            Layout.fillWidth: true
                        }
                    }

                    Note {
                        visible: hdRumble.sw2Available
                        text: qsTr("Click a connected controller for a short vibrate pulse, press and hold (>250 ms) for the audible HD Rumble 2 locating chirp, or click Ring 5s for a 5-second hands-free chime.")
                    }

                    Sw2SliderRow {
                        labelText: qsTr("HD Rumble 2 Weak Boost:")
                        settingKey: "weakBoost"
                        maximum: 100
                    }

                    Sw2SliderRow {
                        labelText: qsTr("Joy-Con 2 HD Rumble 2 Strength:")
                        settingKey: "jc2Strength"
                        maximum: 150
                    }

                    Sw2SliderRow {
                        labelText: qsTr("Pro Controller 2 HD Rumble 2 Strength:")
                        settingKey: "pro2Strength"
                        maximum: 150
                    }
                }

                Callout {
                    warning: true
                    text: qsTr("A third-party controller's PS5 / Switch / Xbox mode only says which protocol it speaks: it does not mean the pad carries the hardware this feature drives. The mode makes the emulator try; the motors have to be there.")
                }

                DeviceCard {
                    visible: hdRumble.controllerConnected
                    card: hdRumble.cards[0]
                }

                Callout {
                    visible: !hdRumble.controllerConnected && !(hdRumble.sw2Available && hdRumble.sw2Connected)
                    text: qsTr("No compatible controller detected. Connect a compatible controller to use this feature.")
                }

                Collapsible {
                    title: qsTr("Other controllers")

                    Repeater {
                        model: hdRumble.controllerConnected ? hdRumble.cards.slice(1) : hdRumble.cards

                        delegate: DeviceCard {
                            required property var modelData

                            card: modelData
                        }
                    }
                }

                Note {
                    text: qsTr("Eglantine bundles RenHDrum on its own. You can supply your own build by pointing the <code>RENHDRUM_LIBRARY</code> switch (--set) at it, or by dropping it next to the emulator as %1. Using a different version of the library may make the settings not line up.").arg(hdRumble.libraryNames)
                    textFormat: Text.RichText
                }
            }
        }

        Divider {}

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            SettingsButton {
                objectName: "supportedHardwareButton"
                text: qsTr("Supported hardware")
                onClicked: hdRumble.showSupportedHardware()
            }

            Text {
                text: qsTr("<a href=\"https://github.com/trzz1214/RenHDrum\">Powered by RenHDrum</a>")
                textFormat: Text.StyledText
                linkColor: theme.highlight
                color: theme.text
                font.pixelSize: theme.fontSize
                onLinkActivated: function(link) {
                    Qt.openUrlExternally(link);
                }
            }

            DialogActions {
                targetDialog: dialog
            }
        }
    }
}
