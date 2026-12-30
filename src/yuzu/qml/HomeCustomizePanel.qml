// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls.Basic as C
import QtQuick.Layouts
import Eglantine.Library 1.0

Item {
    id: root

    property Item tooltipHost: null
    readonly property QtObject customize: library.customize
    readonly property var kindNames: [tr("Picture"), tr("Solid"), tr("Gradient")]
    readonly property var modeNames: [tr("Tree"), tr("Grid"), tr("Carousel")]

    function tr(text) {
        return qsTranslate("HomeCustomizePanel", text);
    }

    function glyphUrl(path) {
        return "image://libraryglyph/" + path + "?color=" + encodeURIComponent(String(theme.buttonText))
                + "&rev=" + theme.revision;
    }

    component Heading: Text {
        color: theme.windowText
        font.pixelSize: Math.round(theme.fontSize * 1.1)
        font.bold: true
        topPadding: 8
    }

    component ChoiceButton: C.AbstractButton {
        id: choice
        property string iconSource: ""
        property string toolTip: ""
        checkable: true
        hoverEnabled: true
        Layout.fillWidth: true
        implicitHeight: iconSource.length > 0 ? 74 : 30
        Accessible.name: text

        background: Rectangle {
            radius: theme.controlRadius
            color: choice.checked ? theme.withAlpha(theme.highlight, 0.35)
                 : choice.down ? theme.mid
                 : choice.hovered ? theme.midlight : theme.button
            border.width: 1
            border.color: choice.checked || choice.visualFocus ? theme.highlight : theme.border
        }

        contentItem: Column {
            spacing: 4
            topPadding: choice.iconSource.length > 0 ? 8 : 0
            Image {
                visible: choice.iconSource.length > 0
                anchors.horizontalCenter: parent.horizontalCenter
                source: choice.iconSource
                sourceSize: Qt.size(34, 34)
            }
            Text {
                width: parent.width
                height: choice.iconSource.length > 0 ? implicitHeight : choice.height
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                text: choice.text
                color: theme.buttonText
                font.pixelSize: theme.fontSize
                elide: Text.ElideRight
            }
        }

        HoverHandler {
            id: choiceHover
        }

        SettingsToolTip {
            host: root.tooltipHost
            anchorItem: choice
            active: choiceHover.hovered && choice.toolTip.length > 0
            text: choice.toolTip
        }
    }

    component Swatch: Rectangle {
        id: swatch
        property int colorIndex: 0
        property string toolTip: ""
        objectName: "colorSwatch"
        width: 72
        height: 24
        radius: theme.controlRadius
        border.width: 1
        border.color: swatchMouse.containsMouse ? theme.highlight : theme.withAlpha(theme.text, 70 / 255)
        Accessible.role: Accessible.Button
        Accessible.name: toolTip

        MouseArea {
            id: swatchMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: customize.chooseColor(swatch.colorIndex)
        }

        SettingsToolTip {
            host: root.tooltipHost
            anchorItem: swatch
            active: swatchMouse.containsMouse
            text: swatch.toolTip
        }
    }

    component ResetButton: LibraryIconButton {
        property int colorIndex: 0
        text: "\u21A9"
        toolTip: root.tr("Reset to the default color")
        tooltipHost: root.tooltipHost
        onClicked: customize.resetColor(colorIndex)
    }

    Flickable {
        id: flick
        anchors.fill: parent
        contentWidth: width
        contentHeight: column.implicitHeight + 28
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        C.ScrollBar.vertical: C.ScrollBar {}

        ColumnLayout {
            id: column
            x: 16
            y: 12
            width: flick.width - 32
            spacing: 8

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Image {
                    source: theme.iconUrl("paintbrush", theme.highlight)
                    sourceSize: Qt.size(22, 22)
                }

                Text {
                    Layout.fillWidth: true
                    text: root.tr("Customization")
                    color: theme.windowText
                    font.pixelSize: Math.round(theme.fontSize * 1.3)
                    font.bold: true
                }

                LibraryIconButton {
                    objectName: "customizeClose"
                    iconSource: theme.iconUrl("close", theme.buttonText)
                    toolTip: root.tr("Close")
                    tooltipHost: root.tooltipHost
                    onClicked: customize.close()
                }
            }

            Heading {
                text: root.tr("Background")
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Repeater {
                    model: 3

                    ChoiceButton {
                        required property int index
                        text: root.kindNames[index]
                        iconSource: root.glyphUrl("kind/" + index)
                        checked: customize.kind === index
                        onClicked: {
                            checked = Qt.binding(() => customize.kind === index);
                            customize.setKind(index);
                        }
                    }
                }
            }

            RowLayout {
                visible: customize.kind === 1
                Layout.fillWidth: true
                spacing: 8

                Text {
                    Layout.fillWidth: true
                    text: root.tr("Color")
                    color: theme.windowText
                    font.pixelSize: theme.fontSize
                }
                Swatch {
                    color: customize.color
                    colorIndex: 0
                    toolTip: root.tr("Choose the solid background color")
                }
                ResetButton {
                    colorIndex: 0
                }
            }

            RowLayout {
                visible: customize.kind === 2
                Layout.fillWidth: true
                spacing: 8

                Text {
                    Layout.fillWidth: true
                    text: root.tr("Colors")
                    color: theme.windowText
                    font.pixelSize: theme.fontSize
                }
                Swatch {
                    color: customize.color
                    colorIndex: 0
                    toolTip: root.tr("Choose the gradient start color")
                }
                ResetButton {
                    colorIndex: 0
                }
                Swatch {
                    color: customize.color2
                    colorIndex: 1
                    toolTip: root.tr("Choose the gradient end color")
                }
                ResetButton {
                    colorIndex: 1
                }
            }

            Rectangle {
                id: dropZone
                objectName: "backgroundDropZone"
                visible: customize.kind === 0
                Layout.fillWidth: true
                Layout.preferredHeight: Math.round(width * 9 / 16)
                radius: theme.controlRadius
                color: theme.base
                clip: true
                activeFocusOnTab: true
                border.width: dropArea.containsDrag ? 2 : 1
                border.color: dropArea.containsDrag || (dropMouse.containsMouse && preview.hasImage)
                              ? theme.highlight
                              : theme.withAlpha(theme.text, preview.hasImage ? 70 / 255
                                                          : (dropMouse.containsMouse ? 150 / 255 : 90 / 255))
                Accessible.role: Accessible.Button
                Accessible.name: dropTip.text
                Keys.onSpacePressed: customize.browse()
                Keys.onReturnPressed: customize.browse()

                readonly property string hint: dropArea.containsDrag
                                               ? qsTranslate("BackgroundDropZone", "Drop to set as background")
                                               : !preview.hasImage
                                                 ? qsTranslate("BackgroundDropZone", "Drop an image or video here\nor click to browse")
                                                 : (dropMouse.containsMouse || dropZone.activeFocus)
                                                   ? qsTranslate("BackgroundDropZone", "Click or drop a file to change")
                                                   : ""

                HomeBackdrop {
                    id: preview
                    anchors.fill: parent
                    anchors.margins: 1
                    background: library.background
                    scrim: false
                    revision: customize.revision
                }

                Rectangle {
                    anchors.fill: parent
                    anchors.margins: 1
                    radius: theme.controlRadius
                    visible: preview.hasImage && dropZone.hint.length > 0
                    color: theme.withAlpha(theme.window, 170 / 255)
                }

                Text {
                    anchors.fill: parent
                    anchors.margins: 12
                    visible: dropZone.hint.length > 0
                    text: dropZone.hint
                    color: theme.text
                    font.pixelSize: theme.fontSize
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    wrapMode: Text.Wrap
                }

                MouseArea {
                    id: dropMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        dropZone.forceActiveFocus();
                        customize.browse();
                    }
                }

                DropArea {
                    id: dropArea
                    anchors.fill: parent
                    onEntered: (drag) => {
                        drag.accepted = customize.canDrop(drag.urls);
                    }
                    onDropped: (drop) => {
                        customize.drop(drop.urls);
                        drop.acceptProposedAction();
                    }
                }

                SettingsToolTip {
                    id: dropTip
                    host: root.tooltipHost
                    anchorItem: dropZone
                    active: dropMouse.containsMouse
                    text: qsTranslate("HomeCustomizePanel", "Click to choose a background, or drop an image or video here")
                }
            }

            Text {
                visible: customize.showRecents
                text: root.tr("Recent backgrounds")
                color: theme.windowText
                font.pixelSize: theme.fontSize
            }

            ListView {
                id: recents
                visible: customize.showRecents
                Layout.fillWidth: true
                Layout.preferredHeight: 58
                orientation: ListView.Horizontal
                spacing: 4
                clip: true
                model: customize.recents
                boundsBehavior: Flickable.StopAtBounds

                delegate: Rectangle {
                    id: thumb
                    required property var modelData
                    width: 96
                    height: 58
                    radius: theme.controlRadius
                    color: modelData.current ? theme.withAlpha(theme.highlight, 0.35)
                         : (thumbMouse.containsMouse ? theme.midlight : "transparent")

                    Rectangle {
                        x: 4
                        y: 4
                        width: 88
                        height: 50
                        radius: theme.compactRadius
                        color: theme.base
                        clip: true

                        GameArt {
                            id: thumbArt
                            anchors.fill: parent
                            style: GameArt.Cover
                            radius: theme.compactRadius
                            filePath: thumb.modelData.path
                        }

                        Text {
                            anchors.centerIn: parent
                            visible: thumb.modelData.path.length === 0
                            text: root.tr("None")
                            color: theme.placeholderText
                            font.pixelSize: theme.fontSize
                        }

                        Column {
                            anchors.centerIn: parent
                            visible: thumb.modelData.path.length > 0 && !thumbArt.hasImage
                            spacing: 2
                            Text {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: "\u25B6"
                                color: theme.text
                                font.pixelSize: 16
                            }
                            Text {
                                width: 80
                                horizontalAlignment: Text.AlignHCenter
                                text: thumb.modelData.name
                                elide: Text.ElideMiddle
                                color: theme.text
                                font.pixelSize: Math.round(theme.fontSize * 0.8)
                            }
                        }
                    }

                    MouseArea {
                        id: thumbMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        onClicked: (mouse) => {
                            if (mouse.button === Qt.RightButton) {
                                const pos = mapToItem(null, mouse.x, mouse.y);
                                customize.recentMenu(thumb.modelData.path, pos.x, pos.y);
                            } else {
                                customize.chooseBackground(thumb.modelData.path);
                            }
                        }
                    }

                    SettingsToolTip {
                        host: root.tooltipHost
                        anchorItem: thumb
                        active: thumbMouse.containsMouse
                        text: thumb.modelData.toolTip
                    }
                }
            }

            Heading {
                text: root.tr("Display Mode")
            }

            RowLayout {
                Layout.fillWidth: true
                uniformCellSizes: true
                spacing: 8

                Repeater {
                    model: 3

                    ChoiceButton {
                        required property int index
                        text: root.modeNames[index]
                        iconSource: root.glyphUrl("mode/" + index)
                        checked: customize.mode === index
                        onClicked: {
                            checked = Qt.binding(() => customize.mode === index);
                            customize.setMode(index);
                        }
                    }
                }
            }

            SettingsCheckBox {
                Layout.fillWidth: true
                text: root.tr("Game icon borders")
                toolTip: root.tr("Draw the console frame around game icons in the grid and carousel views")
                tooltipHost: root.tooltipHost
                checked: customize.borders
                onClicked: {
                    checked = Qt.binding(() => customize.borders);
                    customize.setBorders(!customize.borders);
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Text {
                    id: cartridgeLabel
                    Layout.fillWidth: true
                    text: root.tr("Cartridge type")
                    color: theme.windowText
                    font.pixelSize: theme.fontSize

                    HoverHandler {
                        id: cartridgeHover
                    }

                    SettingsToolTip {
                        host: root.tooltipHost
                        anchorItem: cartridgeLabel
                        active: cartridgeHover.hovered
                        text: root.tr("The frame game cards use when icon borders are on")
                    }
                }

                Repeater {
                    model: [root.tr("Border"), root.tr("SVG")]

                    ChoiceButton {
                        required property int index
                        required property string modelData
                        Layout.fillWidth: false
                        Layout.preferredWidth: 72
                        text: modelData
                        checked: customize.cartridgeKind === index
                        onClicked: {
                            checked = Qt.binding(() => customize.cartridgeKind === index);
                            customize.setCartridgeKind(index);
                        }
                    }
                }
            }

            RowLayout {
                visible: customize.mode === 2
                Layout.fillWidth: true
                spacing: 6

                Text {
                    id: sideLabel
                    Layout.fillWidth: true
                    text: root.tr("Cards per side")
                    color: theme.windowText
                    font.pixelSize: theme.fontSize

                    HoverHandler {
                        id: sideHover
                    }

                    SettingsToolTip {
                        host: root.tooltipHost
                        anchorItem: sideLabel
                        active: sideHover.hovered
                        text: root.tr("How many game cards the carousel stacks up on each side of the centered one")
                    }
                }

                Repeater {
                    model: customize.sideCounts

                    ChoiceButton {
                        required property int modelData
                        Layout.fillWidth: false
                        Layout.preferredWidth: 34
                        text: String(modelData)
                        checked: customize.sideCount === modelData
                        onClicked: {
                            checked = Qt.binding(() => customize.sideCount === modelData);
                            customize.setSideCount(modelData);
                        }
                    }
                }
            }

            SettingsCheckBox {
                visible: customize.mode === 2
                Layout.fillWidth: true
                text: root.tr("Show game banner as background")
                toolTip: root.tr("Behind the carousel, show the centered game's banner, softly blurred, when the game has one")
                tooltipHost: root.tooltipHost
                checked: customize.bannerBackground
                onClicked: {
                    checked = Qt.binding(() => customize.bannerBackground);
                    customize.setBannerBackground(!customize.bannerBackground);
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: 8

                Text {
                    Layout.fillWidth: true
                    text: root.tr("Icon size")
                    color: theme.windowText
                    font.pixelSize: theme.fontSize
                    font.bold: true
                }

                Text {
                    text: (library.fixedIconSize ? root.tr("%1 px") : "%1%")
                              .arg(Math.round(iconSlider.value))
                    color: theme.windowText
                    font.pixelSize: theme.fontSize
                }
            }

            SettingsSlider {
                id: iconSlider
                Layout.fillWidth: true
                from: library.minIconSize
                to: library.maxIconSize
                stepSize: 1
                snapMode: C.Slider.SnapAlways
                value: library.iconSize
                Accessible.name: root.tr("Icon size")
                onMoved: library.requestIconSize(Math.round(value))

                Connections {
                    target: library
                    function onAppearanceChanged() {
                        if (!iconSlider.pressed) {
                            iconSlider.value = library.iconSize;
                        }
                    }
                }
            }

            FittedCheckBox {
                text: root.tr("Fixed size")
                checked: library.fixedIconSize
                onClicked: {
                    checked = Qt.binding(() => library.fixedIconSize);
                    library.setFixedIconSize(!library.fixedIconSize);
                }
            }

            SettingsButton {
                Layout.topMargin: 8
                text: root.tr("Reset options")
                toolTip: root.tr("Restore every customization option to its default")
                tooltipHost: root.tooltipHost
                onClicked: customize.resetOptions()
            }
        }
    }
}
