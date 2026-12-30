// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Eglantine.Library 1.0

Rectangle {
    id: root
    objectName: "gameLibraryRoot"
    color: theme.window

    readonly property int mode: library.mode
    readonly property bool overlay: width < 900
    readonly property Item activeView: mode === 0 ? treeView : (mode === 1 ? gridView : carouselView)
    readonly property real reserved: overlay ? 0 : detailsPanel.width + customizePanel.width
    readonly property real gridReserved: overlay ? 0
        : (library.detailsOpen ? detailsPanel.targetWidth : 0)
          + (library.customizeOpen ? customizePanel.targetWidth : 0)

    Component.onCompleted: activeView.forceActiveFocus()

    NumberAnimation {
        id: reveal
        property real elapsed: 0
        readonly property int fade: 160
        readonly property int maxDelay: 480
        readonly property int slotsOnScreen: root.mode === 1
            ? gridView.columns * Math.ceil(gridView.height / gridView.cellHeight)
            : Math.ceil(treeView.height / treeView.sectionRowHeight)
        readonly property real stagger: Math.min(32, maxDelay / Math.max(1, slotsOnScreen - 1))

        target: reveal
        property: "elapsed"
        from: 0
        to: maxDelay + fade
        duration: maxDelay + fade

        function opacityAt(index) {
            if (!running)
                return 1
            const delay = Math.min(index * stagger, maxDelay)
            return Math.max(0, Math.min(1, (elapsed - delay) / fade))
        }
    }

    Connections {
        target: library

        function onPopulatingChanged() {
            if (library.populating)
                reveal.stop()
            else if (root.mode !== 2)
                reveal.restart()
        }

        function onCurrentRowRequested(row) {
            const view = root.activeView;
            view.currentIndex = row;
            if (row >= 0 && view !== carouselView) {
                view.positionViewAtIndex(row, view === treeView ? ListView.Contain : GridView.Contain);
            }
        }

        function onFilterFocusRequested() {
            if (library.filterVisible) {
                bar.focusSearch();
            } else {
                root.activeView.forceActiveFocus();
            }
        }

        function onViewFocusRequested() {
            root.activeView.forceActiveFocus();
        }

        function onBannerRefreshRequested() {
            backdrop.refreshBanner();
        }

        function onViewChanged() {
            root.activeView.forceActiveFocus();
        }

        function onPanelsChanged() {
            if (library.customizeOpen) {
                customizePanel.forceActiveFocus();
            } else if ((detailsPanel.activeFocus && !library.detailsOpen)
                       || (customizePanel.activeFocus && !library.customizeOpen)) {
                root.activeView.forceActiveFocus();
            }
        }
    }

    HomeBackdrop {
        id: backdrop
        anchors.fill: parent
        background: library.background
        bannerMode: library.bannerBackground && root.mode === 2
        bannerProgramId: carouselView.centeredProgramId
        topFade: 80
        revision: library.appearance + theme.revision
    }

    Item {
        id: content
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: parent.width - root.reserved

        GameSearchBar {
            id: bar
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            visible: library.filterVisible
            height: visible ? implicitHeight : 0
            tooltipHost: root
        }

        Item {
            id: views
            clip: true
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: bar.bottom
            anchors.bottom: parent.bottom

            Rectangle {
                anchors.fill: parent
                visible: root.mode === 0 && !library.backgroundActive
                color: theme.base
            }

            GameTreeView {
                id: treeView
                startupReveal: reveal
                objectName: "gameTree"
                anchors.fill: parent
                tooltipHost: root
                opacity: root.mode === 0 ? 1 : 0
                visible: opacity > 0
                enabled: root.mode === 0
                Behavior on opacity {
                    NumberAnimation {
                        duration: theme.transitionDuration
                        easing.type: Easing.OutCubic
                    }
                }
            }

            GameGridView {
                id: gridView
                startupReveal: reveal
                reflowing: !root.overlay && (detailsPanel.dragging || customizePanel.dragging
                                             || root.gridReserved !== root.reserved)
                objectName: "gameGrid"
                width: root.width - root.gridReserved
                height: parent.height
                tooltipHost: root
                opacity: root.mode === 1 ? 1 : 0
                visible: opacity > 0
                enabled: root.mode === 1
                Behavior on opacity {
                    NumberAnimation {
                        duration: theme.transitionDuration
                        easing.type: Easing.OutCubic
                    }
                }
            }

            GameCarouselView {
                id: carouselView
                anchors.fill: parent
                tooltipHost: root
                opacity: root.mode === 2 ? 1 : 0
                visible: opacity > 0
                enabled: root.mode === 2
                Behavior on opacity {
                    NumberAnimation {
                        duration: theme.transitionDuration
                        easing.type: Easing.OutCubic
                    }
                }
            }

            Text {
                anchors.centerIn: parent
                visible: library.populating && root.mode !== 2 && !scanDelay.running
                text: qsTranslate("GameCarousel", "Scanning games...")
                color: root.mode === 0 ? theme.text : theme.windowText
                font.pixelSize: theme.fontSize

                Timer {
                    id: scanDelay
                    interval: 200
                    running: library.populating
                }
            }
        }
    }

    HomeSidePanel {
        id: customizePanel
        objectName: "homeCustomizePanel"
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.rightMargin: root.overlay ? 0 : detailsPanel.width
        z: 2
        open: library.customizeOpen
        preferredWidth: library.customizeWidth
        availableWidth: root.width
        onCloseRequested: library.closeCustomize()
        onWidthChosen: (width) => library.panelWidthChosen(false, width)

        HomeCustomizePanel {
            anchors.fill: parent
            tooltipHost: root
        }
    }

    HomeSidePanel {
        id: detailsPanel
        objectName: "gameDetailsPanel"
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        z: 2
        open: library.detailsOpen
        preferredWidth: library.detailsWidth
        availableWidth: root.width
        footer: detailsContent.footer
        onCloseRequested: library.closeDetails()
        onWidthChosen: (width) => library.panelWidthChosen(true, width)

        GameDetailsPanel {
            id: detailsContent
            anchors.fill: parent
            tooltipHost: root
            focus: true
        }
    }
}
