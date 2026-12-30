// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls.Basic as C
import Eglantine.Library 1.0

GridView {
    id: view

    property Item tooltipHost: null
    required property QtObject startupReveal
    required property bool reflowing
    readonly property int cardMargin: 8
    readonly property int desiredIconSize: library.fixedIconSize ? library.iconSize
                                                : Math.round(height * library.iconSize / 100)
    readonly property int iconSize: Math.max(1, Math.min(width - 16 - 4 * cardMargin,
                                                       desiredIconSize))
    readonly property int artworkWidth: library.cartridge ? Math.round(iconSize * 232 / 324) : iconSize
    readonly property int widthMargin: library.showNames ? 100 : 40
    readonly property int minimumCell: artworkWidth + (library.cartridge
                                        ? Math.max(40, widthMargin - (iconSize - artworkWidth))
                                        : widthMargin)
    readonly property int columns: Math.max(1, Math.floor((width - 16) / minimumCell))
    readonly property int titlePixels: Math.max(11, Math.floor(Math.sqrt(iconSize)))
    readonly property int heightMargin: library.showNames
                                        ? 4 * cardMargin + titleMetrics.lineSpacing + titleMetrics.height + 4
                                        : 24
    readonly property int cardWidth: Math.min(cellWidth - Math.max(0, cellWidth - minimumCell),
                                              Math.max(120, artworkWidth + 4 * cardMargin))

    model: library.flatRows
    focus: true
    activeFocusOnTab: true
    leftMargin: 8
    rightMargin: 8
    cellWidth: Math.max(1, Math.floor((width - 16) / columns))
    cellHeight: iconSize + heightMargin
    boundsBehavior: Flickable.StopAtBounds
    keyNavigationEnabled: true
    highlightFollowsCurrentItem: false
    currentIndex: -1
    reuseItems: true
    Accessible.role: Accessible.List
    Accessible.name: qsTranslate("GameList", "Games")
    C.ScrollBar.vertical: C.ScrollBar {}

    onCurrentIndexChanged: {
        if (view.enabled)
            library.setCurrentRow(currentIndex);
    }
    onContentHeightChanged: updateFooterHeight()
    onHeightChanged: updateFooterHeight()
    Component.onCompleted: updateFooterHeight()

    function updateFooterHeight() {
        const item = footerItem;
        if (!item) {
            return;
        }
        const target = Math.max(24, height - (contentHeight - item.height));
        if (item.height !== target) {
            item.height = target;
        }
    }

    displaced: Transition {
        NumberAnimation {
            properties: "x,y"
            duration: theme.transitionDuration
            easing.type: Easing.OutCubic
        }
    }

    Keys.onPressed: (event) => {
        if (library.handleKey(event.key, currentIndex)) {
            event.accepted = true;
        }
    }

    FontMetrics {
        id: titleMetrics
        font.pixelSize: view.titlePixels
        font.bold: true
    }

    footer: GameViewFooter { hostView: view }

    delegate: Item {
        id: cell

        required property int index
        required property string title
        required property var icon
        required property bool switch2
        required property string toolTip

        readonly property bool current: GridView.isCurrentItem

        objectName: "GameCard"
        Accessible.role: Accessible.ListItem
        Accessible.name: title
        Accessible.selected: current
        Accessible.onPressAction: library.activate(index)
        width: view.cellWidth
        height: view.cellHeight
        opacity: view.startupReveal.opacityAt(index)
        enabled: opacity > 0

        property real centerX: x + width / 2
        property real rowY: y
        Behavior on centerX {
            enabled: view.reflowing
            NumberAnimation { duration: theme.transitionDuration; easing.type: Easing.OutCubic }
        }
        Behavior on rowY {
            enabled: view.reflowing
            NumberAnimation { duration: theme.transitionDuration; easing.type: Easing.OutCubic }
        }
        transform: Translate {
            x: cell.centerX - cell.x - cell.width / 2
            y: cell.rowY - cell.y
        }

        MouseArea {
            id: cellMouse
            anchors.fill: parent
            hoverEnabled: true
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            readonly property bool overCard: containsMouse && card.contains(mapToItem(card, mouseX, mouseY))

            onPressed: (mouse) => {
                view.forceActiveFocus();
                const inside = card.contains(mapToItem(card, mouse.x, mouse.y));
                const pos = mapToItem(null, mouse.x, mouse.y);
                if (!inside) {
                    library.pressedEmpty();
                    if (mouse.button === Qt.RightButton) {
                        library.contextMenu(-1, pos.x, pos.y);
                    }
                    return;
                }
                view.currentIndex = cell.index;
                if (mouse.button === Qt.RightButton) {
                    library.contextMenu(cell.index, pos.x, pos.y);
                }
            }
            onClicked: (mouse) => {
                if (mouse.button === Qt.LeftButton && card.contains(mapToItem(card, mouse.x, mouse.y))) {
                    const pos = mapToItem(null, mouse.x, mouse.y);
                    library.clicked(cell.index, pos.x, pos.y);
                }
            }
            onDoubleClicked: (mouse) => {
                if (mouse.button === Qt.LeftButton && card.contains(mapToItem(card, mouse.x, mouse.y))) {
                    library.activate(cell.index);
                }
            }
        }

        SettingsToolTip {
            animated: true
            host: view.tooltipHost
            anchorItem: card
            active: cellMouse.overCard && cell.toolTip.length > 0
            text: cell.toolTip
        }

        GameCard {
            id: card
            objectName: "gameGridCard_" + cell.index
            x: Math.floor((cell.width - view.cardWidth) / 2 + view.cardMargin / 2)
            y: view.cardMargin
            width: view.cardWidth - view.cardMargin
            height: cell.height - view.cardMargin - 1
            radius: 18
            border.width: cell.current && view.activeFocus ? 2 : 0
            border.color: theme.focus
            color: cell.current ? (view.activeFocus ? theme.librarySelected : theme.libraryUnfocused)
                 : cellMouse.overCard ? theme.libraryHover : theme.libraryCard

            GameArt {
                id: art
                readonly property int artWidth: view.artworkWidth
                x: Math.floor((card.width - artWidth) / 2) - 6
                y: view.cardMargin - 1 - 6
                width: artWidth + 12
                height: view.iconSize + 15
                style: library.cartridge ? GameArt.Cartridge : GameArt.Rounded
                icon: cell.icon
                shadow: true
                platformBorder: library.borders
                switch2: cell.switch2
                selected: cell.current
                revision: library.appearance
            }

            Text {
                visible: library.showNames
                x: view.cardMargin / 2
                y: art.y + 6 + view.iconSize + view.cardMargin
                width: card.width - view.cardMargin
                height: card.height - y - view.cardMargin / 2
                text: cell.title
                color: theme.text
                font.pixelSize: view.titlePixels
                font.bold: true
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                maximumLineCount: 2
                elide: Text.ElideRight
            }
        }
    }
}
