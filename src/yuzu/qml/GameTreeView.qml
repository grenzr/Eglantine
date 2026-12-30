// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls.Basic as C
import Eglantine.Library 1.0

ListView {
    id: view

    property Item tooltipHost: null
    required property QtObject startupReveal
    readonly property int cardMarginX: 24
    readonly property int cardMarginY: 3
    readonly property int cardPadding: 10
    readonly property int cardRadius: 6
    readonly property int iconTextGap: 12
    readonly property int lineGap: 3
    readonly property int sectionIcon: 20
    readonly property int sectionTop: 12
    readonly property int sectionBottom: 4
    readonly property int pillPadX: 6
    readonly property int addOnsWidth: columnWidth("addOns")
    readonly property int detailsWidth: columnWidth("details")
    readonly property int textHeight: boldMetrics.height
                                      + (library.showPath ? 3 : 2) * (lineGap + metrics.height)
                                      + (library.showPath ? 4 : 0)
    readonly property int desiredIconSize: library.fixedIconSize ? library.iconSize
                                                : Math.round(height * library.iconSize / 100)
    readonly property int iconSize: Math.max(1, desiredIconSize)
    readonly property int cardHeight: Math.max(iconSize, textHeight + 2 * cardPadding)
    readonly property int gameRowHeight: cardHeight + 2 * cardMarginY
    readonly property int sectionRowHeight: Math.max(sectionIcon, boldMetrics.height) + 8
                                            + sectionTop + sectionBottom

    function columnWidth(id) {
        const columns = library.columns;
        for (let i = 0; i < columns.length; ++i) {
            if (columns[i].id === id) {
                return columns[i].width;
            }
        }
        return 0;
    }

    function chevronUrl(expanded) {
        return theme.iconUrl((expanded ? "chevron-down" : "chevron-right"), colors.muted);
    }

    model: library.treeRows
    clip: true
    focus: true
    activeFocusOnTab: true
    boundsBehavior: Flickable.StopAtBounds
    keyNavigationEnabled: true
    highlightFollowsCurrentItem: false
    currentIndex: -1
    reuseItems: true
    Accessible.role: Accessible.Tree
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

    Keys.onPressed: (event) => {
        if (library.handleKey(event.key, currentIndex)) {
            event.accepted = true;
            return;
        }
        const item = currentItem;
        if (!item || item.kind !== 1) {
            return;
        }
        if ((event.key === Qt.Key_Left && item.expanded)
                || (event.key === Qt.Key_Right && !item.expanded && item.hasChildren)) {
            library.treeRows.toggleExpanded(currentIndex);
            event.accepted = true;
        }
    }

    LibraryColors {
        id: colors
    }

    FontMetrics {
        id: metrics
        font.pixelSize: theme.fontSize
    }

    FontMetrics {
        id: boldMetrics
        font.pixelSize: theme.fontSize
        font.bold: true
    }

    footer: GameViewFooter { hostView: view }

    delegate: Item {
        id: row
        objectName: "gameTreeRow_" + index

        required property int index
        required property int kind
        required property string title
        required property var lines
        required property var details
        required property var addOns
        required property string path
        required property string nativePath
        required property bool favorite
        required property var icon
        required property string iconKey
        required property string toolTip
        required property bool expanded
        required property int childCount
        required property bool hasChildren
        required property string sectionIconName

        readonly property bool current: ListView.isCurrentItem
        readonly property bool game: kind === 0

        Accessible.role: Accessible.TreeItem
        Accessible.name: title
        Accessible.selected: current
        Accessible.onPressAction: {
            if (row.game || row.kind === 2)
                library.activate(row.index);
            else if (row.hasChildren)
                library.treeRows.toggleExpanded(row.index);
        }

        width: view.width
        height: game ? view.gameRowHeight : view.sectionRowHeight
        opacity: view.startupReveal.opacityAt(index)
        enabled: opacity > 0

        MouseArea {
            id: rowMouse
            anchors.fill: parent
            hoverEnabled: true
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            cursorShape: row.game && pathMouse.containsMouse ? Qt.PointingHandCursor : Qt.ArrowCursor

            function insideCard(mouse) {
                return !row.game || card.contains(mapToItem(card, mouse.x, mouse.y));
            }

            onPressed: (mouse) => {
                view.forceActiveFocus();
                if (!insideCard(mouse)) {
                    library.pressedEmpty();
                    if (mouse.button === Qt.RightButton) {
                        const pos = mapToItem(null, mouse.x, mouse.y);
                        library.contextMenu(-1, pos.x, pos.y);
                    }
                    return;
                }
                view.currentIndex = row.index;
                if (mouse.button === Qt.RightButton) {
                    const pos = mapToItem(null, mouse.x, mouse.y);
                    library.contextMenu(row.index, pos.x, pos.y);
                    return;
                }
                if (!row.game) {
                    if (row.hasChildren) {
                        library.treeRows.toggleExpanded(row.index);
                    }
                }
            }
            onClicked: (mouse) => {
                if (mouse.button !== Qt.LeftButton || !row.game || !insideCard(mouse)) {
                    return;
                }
                if (pathMouse.containsMouse) {
                    library.revealInFileManager(row.path);
                    return;
                }
                const pos = mapToItem(null, mouse.x, mouse.y);
                library.clicked(row.index, pos.x, pos.y);
            }
            onDoubleClicked: (mouse) => {
                if (mouse.button !== Qt.LeftButton || !insideCard(mouse)) {
                    return;
                }
                if (row.game || row.kind === 2) {
                    library.activate(row.index);
                }
            }
        }

        SettingsToolTip {
            animated: true
            host: view.tooltipHost
            anchorItem: row
            active: rowMouse.containsMouse && row.toolTip.length > 0 && !pathMouse.containsMouse
            text: row.toolTip
        }

        GameCard {
            id: card
            objectName: "gameTreeCard_" + row.index
            visible: row.game
            x: view.cardMarginX
            y: view.cardMarginY
            width: row.width - 2 * view.cardMarginX
            height: view.cardHeight
            radius: view.cardRadius
            color: row.current ? (view.activeFocus ? colors.selected : colors.selectedUnfocused)
                               : (rowMouse.containsMouse ? colors.hover : colors.card)

            Rectangle {
                objectName: "gameTreeFocus_" + row.index
                anchors.fill: parent
                radius: parent.radius
                color: "transparent"
                border.width: row.current && view.activeFocus ? 2 : 0
                border.color: theme.focus
                z: 2
            }

            GameArt {
                id: art
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(view.iconSize, parent.width)
                height: width
                style: GameArt.TreeIcon
                radius: view.cardRadius
                icon: row.icon
                star: row.favorite
                revision: library.appearance
            }

            Column {
                id: nameBlock
                x: art.width + view.iconTextGap
                y: view.cardPadding
                width: Math.max(0, detailsColumn.x - x - view.cardPadding)
                spacing: view.lineGap

                Text {
                    width: parent.width
                    text: row.title
                    color: colors.text
                    font.pixelSize: theme.fontSize
                    font.bold: true
                    elide: Text.ElideRight
                    maximumLineCount: 1
                }

                Repeater {
                    model: row.lines

                    Text {
                        required property string modelData
                        width: nameBlock.width
                        text: modelData
                        color: colors.muted
                        font.pixelSize: theme.fontSize
                        elide: Text.ElideRight
                        maximumLineCount: 1
                    }
                }

                Item {
                    visible: library.showPath && row.nativePath.length > 0
                    width: parent.width
                    height: metrics.height + 4

                    Rectangle {
                        visible: pathMouse.containsMouse
                        x: pathText.x - view.pillPadX
                        y: pathText.y - 2
                        width: pathText.width + 2 * view.pillPadX
                        height: pathText.height + 4
                        radius: height / 2
                        color: colors.pill
                    }

                    Text {
                        id: pathText
                        x: view.pillPadX
                        y: 2
                        width: Math.min(implicitWidth, parent.width - 2 * view.pillPadX)
                        text: row.nativePath
                        color: pathMouse.containsMouse ? colors.text : colors.muted
                        font.pixelSize: theme.fontSize
                        elide: Text.ElideMiddle
                    }

                    MouseArea {
                        id: pathMouse
                        x: pathText.x - view.pillPadX
                        y: pathText.y - 2
                        width: pathText.width + 2 * view.pillPadX
                        height: pathText.height + 4
                        hoverEnabled: true
                        acceptedButtons: Qt.NoButton
                    }

                    SettingsToolTip {
                        host: view.tooltipHost
                        anchorItem: pathText
                        active: pathMouse.containsMouse
                        text: qsTranslate("GameTree", "Show in file manager")
                    }
                }
            }

            Column {
                id: addOnsColumn
                visible: view.addOnsWidth > 0
                x: detailsColumn.x - width
                y: view.cardPadding
                width: view.addOnsWidth
                spacing: view.lineGap

                Repeater {
                    model: row.addOns.slice(0, Math.max(1, Math.floor((view.cardHeight - 2 * view.cardPadding + view.lineGap)
                                                                     / (metrics.height + view.lineGap))))

                    Text {
                        required property string modelData
                        required property int index
                        width: addOnsColumn.width - view.cardPadding
                        text: modelData
                        color: index === 0 ? colors.text : colors.muted
                        font.pixelSize: theme.fontSize
                        elide: Text.ElideRight
                        maximumLineCount: 1
                    }
                }
            }

            Column {
                id: detailsColumn
                x: parent.width - width - view.cardPadding
                y: view.cardPadding
                width: view.detailsWidth > 0 ? view.detailsWidth - 2 * view.cardPadding : 0
                spacing: view.lineGap

                Repeater {
                    model: view.detailsWidth > 0 ? row.details : []

                    Text {
                        required property string modelData
                        required property int index
                        width: detailsColumn.width
                        horizontalAlignment: Text.AlignRight
                        text: modelData
                        color: index === 0 ? colors.text : colors.muted
                        font.pixelSize: theme.fontSize
                        elide: Text.ElideRight
                        maximumLineCount: 1
                    }
                }
            }
        }

        Item {
            id: section
            visible: !row.game
            anchors.fill: parent
            anchors.leftMargin: 12
            anchors.rightMargin: 12
            anchors.topMargin: view.sectionTop
            anchors.bottomMargin: view.sectionBottom

            Rectangle {
                objectName: "gameTreeSection_" + row.index
                anchors.fill: parent
                radius: view.cardRadius
                border.width: row.current && view.activeFocus ? 2 : 0
                border.color: theme.focus
                color: row.current ? colors.selectedUnfocused
                                   : (rowMouse.containsMouse ? colors.hover : colors.card)
            }

            Row {
                anchors.left: parent.left
                anchors.leftMargin: 4
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8

                Image {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 16
                    height: 16
                    visible: row.hasChildren
                    source: view.chevronUrl(row.expanded)
                    sourceSize: Qt.size(16, 16)
                }

                Image {
                    objectName: "gameTreeSectionIcon_" + row.index
                    anchors.verticalCenter: parent.verticalCenter
                    width: view.sectionIcon
                    height: view.sectionIcon
                    sourceSize: Qt.size(view.sectionIcon, view.sectionIcon)
                    source: row.sectionIconName.length > 0
                            ? "image://themeicon/" + row.sectionIconName + "?color="
                              + encodeURIComponent(String(theme.text)) + "&rev=" + theme.revision
                            : ""
                }

                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: row.title
                    color: colors.text
                    font.pixelSize: theme.fontSize
                    font.bold: true
                }

                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: row.hasChildren
                    text: row.childCount
                    color: colors.muted
                    font.pixelSize: theme.fontSize
                }
            }

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 1
                color: colors.divider
                visible: row.kind === 1
            }
        }
    }
}
