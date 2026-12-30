// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls.Basic as C
import QtQuick.Layouts
import Eglantine.Library 1.0

Item {
    id: root

    property Item tooltipHost: null
    readonly property QtObject details: library.details
    readonly property int sideMargin: 16
    readonly property int iconSize: 84
    readonly property int overlaySize: 28
    property bool technicalOpen: false

    component ArtworkButton: LibraryIconButton {
        required property bool revealed
        visible: opacity > 0
        enabled: revealed
        opacity: revealed ? 1 : 0
        scale: 0.85 + 0.15 * opacity
        width: root.overlaySize
        height: root.overlaySize
        iconSize: 20
        flat: false
        iconSource: theme.iconUrl("paintbrush", theme.windowText)
        tooltipHost: root.tooltipHost

        Behavior on opacity {
            NumberAnimation { duration: 140; easing.type: Easing.OutCubic }
        }
    }

    function tr(text) {
        return qsTranslate("GameDetailsPanel", text);
    }

    function glyphUrl(name, color) {
        return "image://libraryglyph/action/" + name + "?color=" + encodeURIComponent(String(color))
                + "&rev=" + theme.revision;
    }

    Keys.onReturnPressed: details.play()
    Keys.onEnterPressed: details.play()

    Flickable {
        id: flick
        anchors.fill: parent
        contentWidth: width
        contentHeight: column.height
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        C.ScrollBar.vertical: C.ScrollBar {}

        Column {
            id: column
            width: flick.width

            Item {
                id: header
                readonly property int heroHeight: Math.floor(width / 2)
                readonly property bool hasHero: details.hero !== undefined && details.hero !== null
                readonly property bool hasIcon: details.icon !== undefined && details.icon !== null
                readonly property real hoverX: headerHover.point.position.x
                readonly property real hoverY: headerHover.point.position.y
                readonly property bool overIcon: headerHover.hovered
                                                 && hoverX >= iconFrame.x && hoverX <= iconFrame.x + iconFrame.width
                                                 && hoverY >= iconFrame.y && hoverY <= iconFrame.y + iconFrame.height
                readonly property bool overBanner: headerHover.hovered && !overIcon && hoverY < heroHeight
                readonly property bool canEdit: details.hasId && !details.busy

                width: parent.width
                height: Math.max(heroHeight + root.iconSize / 2, heroHeight + 8 + textColumn.height) + 4

                HoverHandler {
                    id: headerHover
                }

                Rectangle {
                    width: parent.width
                    height: header.heroHeight
                    color: theme.window
                    visible: !header.hasHero && !header.hasIcon
                    gradient: Gradient {
                        orientation: Gradient.Horizontal
                        GradientStop {
                            position: 0
                            color: theme.withAlpha(theme.highlight, 150 / 255)
                        }
                        GradientStop {
                            position: 1
                            color: theme.withAlpha(theme.highlight, 40 / 255)
                        }
                    }
                }

                GameArt {
                    width: parent.width
                    height: header.heroHeight
                    visible: header.hasHero || header.hasIcon
                    style: GameArt.Cover
                    icon: header.hasHero ? details.hero : details.icon
                    coverDownscale: header.hasHero ? 0 : 12
                    revision: details.revision
                }

                Rectangle {
                    width: parent.width
                    height: header.heroHeight
                    visible: !header.hasHero && header.hasIcon
                    color: theme.withAlpha(theme.window, 70 / 255)
                }

                Rectangle {
                    width: parent.width
                    height: header.heroHeight + 1
                    gradient: Gradient {
                        GradientStop {
                            position: 0.55
                            color: theme.withAlpha(theme.window, 0)
                        }
                        GradientStop {
                            position: 1
                            color: theme.window
                        }
                    }
                }

                Rectangle {
                    visible: details.busy
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: (header.heroHeight - height) / 2
                    width: busyText.implicitWidth + 24
                    height: busyText.implicitHeight + 10
                    radius: height / 2
                    color: Qt.rgba(0, 0, 0, 160 / 255)

                    Text {
                        id: busyText
                        anchors.centerIn: parent
                        text: qsTranslate("GameDetailsHeader", "Searching SteamGridDB...")
                        color: "white"
                        font.pixelSize: theme.fontSize
                    }
                }

                Rectangle {
                    id: iconFrame
                    x: root.sideMargin
                    y: header.heroHeight + 1 - root.iconSize / 2
                    width: root.iconSize
                    height: root.iconSize
                    radius: 14
                    color: theme.base
                    border.width: 0

                    GameArt {
                        anchors.fill: parent
                        style: GameArt.Rounded
                        radius: 14
                        icon: details.icon
                        revision: details.revision
                    }

                    Rectangle {
                        anchors.fill: parent
                        anchors.margins: -1.5
                        radius: 15.5
                        color: "transparent"
                        border.width: 3
                        border.color: theme.window
                    }
                }

                Column {
                    id: textColumn
                    x: root.sideMargin + root.iconSize + 12
                    y: header.heroHeight + 8
                    width: Math.max(1, header.width - x - root.sideMargin)
                    spacing: 2

                    TextEdit {
                        width: parent.width
                        readOnly: true
                        selectByMouse: true
                        wrapMode: TextEdit.Wrap
                        text: details.title
                        color: theme.windowText
                        selectionColor: theme.highlight
                        font.pixelSize: Math.round(theme.fontSize * 1.3)
                        font.bold: true
                    }

                    Text {
                        width: parent.width
                        visible: details.developer.length > 0
                        wrapMode: Text.Wrap
                        text: details.developer
                        color: theme.withAlpha(theme.windowText, 170 / 255)
                        font.pixelSize: theme.fontSize
                    }
                }

                LibraryIconButton {
                    id: closeButton
                    objectName: "gameDetailsClose"
                    x: header.width - width - root.sideMargin
                    y: root.sideMargin / 2
                    width: root.overlaySize
                    height: root.overlaySize
                    iconSize: 20
                    flat: false
                    iconSource: theme.iconUrl("close", theme.windowText)
                    toolTip: qsTranslate("HomeCustomizePanel", "Close")
                    tooltipHost: root.tooltipHost
                    onClicked: details.close()
                }

                ArtworkButton {
                    id: bannerEdit
                    x: closeButton.x - width - 8
                    y: closeButton.y
                    revealed: header.canEdit && (header.overBanner || hovered || activeFocus)
                    toolTip: root.tr("Change Banner")
                    onClicked: {
                        const pos = mapToItem(null, 0, height);
                        details.artworkMenu(true, pos.x, pos.y);
                    }
                }

                ArtworkButton {
                    id: iconEdit
                    x: iconFrame.x + iconFrame.width - width - 4
                    y: iconFrame.y + iconFrame.height - height - 4
                    revealed: header.canEdit && (header.overIcon || hovered || activeFocus)
                    toolTip: root.tr("Change Icon")
                    onClicked: {
                        const pos = mapToItem(null, 0, height);
                        details.artworkMenu(false, pos.x, pos.y);
                    }
                }
            }

            Column {
                x: root.sideMargin
                width: parent.width - 2 * root.sideMargin
                topPadding: 10
                bottomPadding: root.sideMargin
                spacing: 8

                Flow {
                    width: parent.width
                    spacing: 6

                    Repeater {
                        model: details.chips

                        Rectangle {
                            id: chip
                            required property var modelData
                            width: chipText.implicitWidth + 20
                            height: chipText.implicitHeight + 6
                            radius: theme.panelRadius
                            color: modelData.highlighted ? theme.withAlpha(theme.highlight, 70 / 255)
                                                         : theme.withAlpha(theme.windowText, 22 / 255)

                            Text {
                                id: chipText
                                anchors.centerIn: parent
                                text: chip.modelData.text
                                color: theme.windowText
                                font.pixelSize: theme.fontSize
                            }

                            HoverHandler {
                                id: chipHover
                            }

                            SettingsToolTip {
                                host: root.tooltipHost
                                anchorItem: chip
                                active: chipHover.hovered
                                text: chip.modelData.toolTip
                            }
                        }
                    }
                }

                Item {
                    width: 1
                    height: 10
                }

                Text {
                    visible: details.hasId
                    text: root.tr("Add-Ons")
                    color: theme.windowText
                    font.pixelSize: Math.round(theme.fontSize * 1.15)
                    font.bold: true
                }

                Column {
                    id: addOnList
                    visible: details.hasId
                    width: parent.width
                    spacing: 4

                    Text {
                        visible: !details.extrasLoaded || details.addOns.length === 0
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: !details.extrasLoaded ? qsTranslate("AddOnList", "Loading...")
                                                    : qsTranslate("AddOnList", "No updates, DLC or mods installed.")
                        color: theme.withAlpha(theme.windowText, 150 / 255)
                        font.pixelSize: theme.fontSize
                    }

                    SettingsRadioButton {
                        visible: details.extrasLoaded && details.hasUpdate
                        width: parent.width
                        text: qsTranslate("AddOnList", "Base game, no update")
                        checked: details.baseGameSelected
                        onClicked: {
                            checked = Qt.binding(() => details.baseGameSelected);
                            details.selectUpdate(-1);
                        }
                    }

                    Repeater {
                        model: details.extrasLoaded ? details.addOns : []

                        RowLayout {
                            id: addOnRow
                            required property var modelData
                            width: addOnList.width
                            spacing: 8

                            SettingsRadioButton {
                                visible: addOnRow.modelData.isUpdate
                                Layout.fillWidth: true
                                text: addOnRow.modelData.name
                                toolTip: addOnRow.modelData.name
                                tooltipHost: root.tooltipHost
                                checked: addOnRow.modelData.enabled
                                onClicked: details.selectUpdate(addOnRow.modelData.index)
                            }

                            SettingsCheckBox {
                                visible: !addOnRow.modelData.isUpdate
                                Layout.fillWidth: true
                                text: addOnRow.modelData.name
                                toolTip: addOnRow.modelData.name
                                tooltipHost: root.tooltipHost
                                checked: addOnRow.modelData.enabled
                                onClicked: details.setAddOnEnabled(addOnRow.modelData.index, checked)
                            }

                            Text {
                                visible: addOnRow.modelData.version.length > 0
                                Layout.maximumWidth: 140
                                horizontalAlignment: Text.AlignRight
                                text: addOnRow.modelData.version
                                elide: Text.ElideRight
                                color: theme.withAlpha(theme.windowText, 150 / 255)
                                font.pixelSize: theme.fontSize
                            }
                        }
                    }
                }

                Item {
                    width: 1
                    height: 10
                    visible: details.hasId
                }

                Text {
                    visible: details.hasId
                    text: root.tr("Shaders")
                    color: theme.windowText
                    font.pixelSize: Math.round(theme.fontSize * 1.15)
                    font.bold: true
                }

                GridLayout {
                    visible: details.hasId
                    width: parent.width
                    columns: 2
                    columnSpacing: 12
                    rowSpacing: 6

                    Text {
                        text: root.tr("Pipeline cache")
                        color: theme.withAlpha(theme.windowText, 150 / 255)
                        font.pixelSize: theme.fontSize
                    }
                    Text {
                        Layout.fillWidth: true
                        text: details.pipelineCache
                        color: theme.windowText
                        font.pixelSize: theme.fontSize
                    }
                    Text {
                        text: root.tr("Pre-compiled")
                        color: theme.withAlpha(theme.windowText, 150 / 255)
                        font.pixelSize: theme.fontSize
                    }
                    Text {
                        Layout.fillWidth: true
                        text: details.precompiled
                        color: theme.windowText
                        font.pixelSize: theme.fontSize
                    }
                    SettingsButton {
                        Layout.columnSpan: 2
                        text: details.shadersPrecompiled ? root.tr("Pre-compile Again")
                                                         : root.tr("Pre-compile Shaders")
                        toolTip: root.tr("Compile this game's shaders ahead of time to reduce stutter while playing")
                        tooltipHost: root.tooltipHost
                        onClicked: details.precompile()
                    }
                }

                Item {
                    width: 1
                    height: 10
                }

                C.AbstractButton {
                    id: technicalToggle
                    objectName: "gameTechnicalDetails"
                    width: parent.width
                    implicitHeight: technicalText.implicitHeight + 8
                    checkable: true
                    checked: root.technicalOpen
                    hoverEnabled: true
                    Accessible.name: technicalText.text
                    onToggled: root.technicalOpen = checked

                    contentItem: Row {
                        spacing: 6
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: technicalToggle.checked ? "\u25BE" : "\u25B8"
                            color: theme.windowText
                            font.pixelSize: theme.fontSize
                        }
                        Text {
                            id: technicalText
                            anchors.verticalCenter: parent.verticalCenter
                            text: root.tr("Technical Details")
                            color: theme.windowText
                            font.pixelSize: Math.round(theme.fontSize * 1.15)
                            font.bold: true
                        }
                    }

                    background: Rectangle {
                        radius: theme.smallRadius
                        color: technicalToggle.hovered ? theme.midlight : "transparent"
                        border.width: technicalToggle.visualFocus ? 1 : 0
                        border.color: theme.highlight
                    }
                }

                Column {
                    visible: root.technicalOpen
                    width: parent.width
                    spacing: 6

                    Repeater {
                        model: details.info

                        RowLayout {
                            id: infoRow
                            required property var modelData
                            width: parent ? parent.width : 0
                            spacing: 12

                            Text {
                                Layout.alignment: Qt.AlignTop
                                Layout.preferredWidth: keyMetrics.width
                                text: infoRow.modelData.key
                                color: theme.withAlpha(theme.windowText, 150 / 255)
                                font.pixelSize: theme.fontSize
                            }

                            TextEdit {
                                Layout.fillWidth: true
                                readOnly: true
                                selectByMouse: true
                                wrapMode: TextEdit.Wrap
                                text: infoRow.modelData.value
                                color: theme.windowText
                                selectionColor: theme.highlight
                                font.pixelSize: theme.fontSize
                            }
                        }
                    }

                    RowLayout {
                        visible: details.location.length > 0
                        width: parent.width
                        spacing: 12

                        Text {
                            Layout.preferredWidth: keyMetrics.width
                            text: root.tr("Location")
                            color: theme.withAlpha(theme.windowText, 150 / 255)
                            font.pixelSize: theme.fontSize
                        }

                        Text {
                            id: locationText
                            Layout.fillWidth: true
                            text: details.location
                            elide: Text.ElideMiddle
                            color: theme.link
                            font.pixelSize: theme.fontSize
                            font.underline: locationMouse.containsMouse

                            MouseArea {
                                id: locationMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: details.openLocation()
                            }

                            SettingsToolTip {
                                host: root.tooltipHost
                                anchorItem: locationText
                                active: locationMouse.containsMouse
                                text: details.locationToolTip
                            }
                        }
                    }

                    TextMetrics {
                        id: keyMetrics
                        font.pixelSize: theme.fontSize
                        text: root.tr("Location") + "  " + root.tr("Title ID")
                    }
                }
            }
        }
    }

    property Component footer: Component {
        Item {
            implicitHeight: actions.implicitHeight + 22

            RowLayout {
                id: actions
                anchors.fill: parent
                anchors.leftMargin: root.sideMargin
                anchors.rightMargin: root.sideMargin
                anchors.topMargin: 10
                anchors.bottomMargin: 12
                spacing: 8

                C.Button {
                    id: playButton
                    objectName: "gameDetailsPlay"
                    Layout.fillWidth: true
                    Layout.preferredHeight: 42
                    hoverEnabled: true
                    text: qsTranslate("GameDetailsPanel", "Play")
                    Accessible.name: text
                    onClicked: details.play()

                    background: Rectangle {
                        radius: theme.controlRadius
                        color: playButton.down ? Qt.darker(playButton.fill, 1.12)
                             : playButton.hovered ? (playButton.fill.hslLightness < 0.5 ? Qt.lighter(playButton.fill, 1.12)
                                                                                       : Qt.darker(playButton.fill, 1.12))
                             : playButton.fill
                        border.width: playButton.visualFocus ? 2 : 0
                        border.color: theme.windowText
                    }

                    contentItem: Item {
                        Row {
                            spacing: 8
                            anchors.centerIn: parent
                            Image {
                                anchors.verticalCenter: parent.verticalCenter
                                source: root.glyphUrl("play", theme.highlightedText)
                                sourceSize: Qt.size(22, 22)
                            }
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: playButton.text
                                color: theme.highlightedText
                                font.pixelSize: Math.round(theme.fontSize * 1.2)
                                font.bold: true
                            }
                        }
                    }

                    SettingsToolTip {
                        host: root.tooltipHost
                        anchorItem: playButton
                        active: playButton.hovered
                        text: qsTranslate("GameDetailsPanel", "Start the game (Enter)")
                    }
                }

                LibraryIconButton {
                    Layout.preferredWidth: 38
                    Layout.preferredHeight: 38
                    flat: false
                    iconSource: root.glyphUrl("configure", theme.buttonText)
                    toolTip: qsTranslate("GameDetailsPanel", "Configure Game")
                    tooltipHost: root.tooltipHost
                    onClicked: details.configure()
                }

                LibraryIconButton {
                    Layout.preferredWidth: 38
                    Layout.preferredHeight: 38
                    flat: false
                    iconSource: details.favorite ? root.glyphUrl("star-filled", theme.highlight)
                                                 : root.glyphUrl("star", theme.buttonText)
                    toolTip: details.favorite ? qsTranslate("GameDetailsPanel", "Remove from Favorites")
                                              : qsTranslate("GameDetailsPanel", "Add to Favorites")
                    tooltipHost: root.tooltipHost
                    onClicked: details.toggleFavorite()
                }

                LibraryIconButton {
                    id: moreButton
                    Layout.preferredWidth: 38
                    Layout.preferredHeight: 38
                    flat: false
                    iconSource: root.glyphUrl("more", theme.buttonText)
                    toolTip: qsTranslate("GameDetailsPanel", "More Actions")
                    tooltipHost: root.tooltipHost
                    onClicked: {
                        const pos = moreButton.mapToItem(null, 0, moreButton.height);
                        details.more(pos.x, pos.y);
                    }
                }
            }
        }
    }
}
