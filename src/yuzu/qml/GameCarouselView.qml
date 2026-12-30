// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls.Basic as C
import Eglantine.Library 1.0

FocusScope {
    id: root

    property Item tooltipHost: null
    property alias currentIndex: carousel.currentIndex
    readonly property string centeredProgramId: carousel.centeredProgramId

    function positionViewAtIndex(row) {
        carousel.currentIndex = row;
    }

    function rowPlayTime() {
        if (carousel.count === 0 || carousel.currentIndex < 0) {
            return "";
        }
        return library.flatRows.playTime(carousel.currentIndex);
    }

    GameCarousel {
        id: carousel
        objectName: "gameCarousel"
        anchors.fill: parent
        focus: true
        model: library.flatRows
        populating: library.populating
        revision: library.appearance + theme.revision
        Accessible.role: Accessible.List
        Accessible.name: qsTranslate("GameCarousel", "Games")
        Accessible.description: announcement

        onCurrentIndexChanged: {
            if (root.enabled)
                library.setCurrentRow(currentIndex);
        }
        onClicked: (row) => library.clicked(row, 0, 0)
        onActivated: (row) => library.activate(row)
        onBackgroundClicked: library.closeDetails()
        onContextMenuRequested: (row, x, y) => {
            const pos = carousel.mapToItem(null, x, y);
            library.contextMenu(row, pos.x, pos.y);
        }
        Keys.onPressed: (event) => {
            if (library.handleKey(event.key, currentIndex)) {
                event.accepted = true;
            }
        }
    }

    Rectangle {
        objectName: "carouselPagerBackground"
        x: pager.x - 8
        y: pager.y - 4
        width: pager.width + 16
        height: pager.height + 8
        radius: 8
        visible: pager.visible
        opacity: pager.opacity
        color: theme.libraryCard
    }

    Row {
        id: pager
        visible: !library.populating && carousel.count > 0
        opacity: carousel.revealOpacity
        spacing: 6
        x: Math.round((root.width - width) / 2)
        y: Math.round(carousel.slotBottom + carousel.titleReserve
                      + (carousel.pagerReserve - height) / 2)

        Item {
            width: pager.sideWidth
            height: playButton.height

            Row {
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: 12

                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: carousel.revision >= 0 && library.appearance >= 0 ? root.rowPlayTime() : ""
                    color: theme.librarySecondary
                    font.pixelSize: theme.fontSize
                }

                LibraryIconButton {
                    anchors.verticalCenter: parent.verticalCenter
                    objectName: "carouselPrevious"
                    text: "\u25C0"
                    enabled: carousel.currentIndex > 0
                    toolTip: qsTranslate("GameCarousel", "Previous game")
                    tooltipHost: root.tooltipHost
                    onClicked: carousel.step(-1)
                }
            }
        }

        Text {
            anchors.verticalCenter: parent.verticalCenter
            width: Math.max(implicitWidth, countMetrics.advanceWidth(carousel.count + " / " + carousel.count))
            horizontalAlignment: Text.AlignHCenter
            text: (carousel.currentIndex + 1) + " / " + carousel.count
            color: theme.windowText
            font.pixelSize: theme.fontSize

            FontMetrics {
                id: countMetrics
                font.pixelSize: theme.fontSize
            }
        }

        Item {
            width: pager.sideWidth
            height: playButton.height

            Row {
                anchors.left: parent.left
                anchors.verticalCenter: parent.verticalCenter
                spacing: 12

                LibraryIconButton {
                    anchors.verticalCenter: parent.verticalCenter
                    objectName: "carouselNext"
                    text: "\u25B6"
                    enabled: carousel.currentIndex < carousel.count - 1
                    toolTip: qsTranslate("GameCarousel", "Next game")
                    tooltipHost: root.tooltipHost
                    onClicked: carousel.step(1)
                }

                SettingsButton {
                    id: playButton
                    anchors.verticalCenter: parent.verticalCenter
                    text: "\u25B6  " + qsTranslate("GameCarousel", "Play")
                    onClicked: library.activate(carousel.currentIndex)
                }
            }
        }

        property int sideWidth: Math.max(timeMetrics.advanceWidth("0000:00:00") + 12 + 30,
                                         30 + 12 + playButton.implicitWidth)

        FontMetrics {
            id: timeMetrics
            font.pixelSize: theme.fontSize
        }
    }
}
