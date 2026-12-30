// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

SettingsPage {
    id: uiRoot

    property int selectedOverlayIndex: 0
    property int overlayDropTarget: -1
    property int overlayDropRow: 0

    spacing: 12

    ListModel {
        id: overlayModel
    }

    function rebuildOverlayModel() {
        overlayModel.clear();
        const items = page.overlayItems;
        for (let i = 0; i < items.length; ++i) {
            const entry = items[i];
            overlayModel.append({
                key: entry.key,
                label: entry.label,
                checked: entry.checked
            });
        }
        uiRoot.selectedOverlayIndex = overlayModel.count > 0 ? 0 : -1;
        uiRoot.overlayDropTarget = -1;
    }

    function syncOverlayLayout() {
        const parts = [];
        for (let i = 0; i < overlayModel.count; ++i) {
            const entry = overlayModel.get(i);
            parts.push((entry.checked ? "" : "-") + entry.key);
        }
        page.setPerfOverlayLayout(parts.join(","));
    }

    Component.onCompleted: rebuildOverlayModel()

    Connections {
        target: page
        function onOverlayItemsChanged() {
            uiRoot.rebuildOverlayModel();
        }
    }

    SettingsCard {
        spacing: 8
        title: qsTr("Appearance")
        subtitle: qsTr("Changing the interface language applies your current configuration.")

        RowLayout {
            x: 6
            width: parent.width - 12
            spacing: 8

            Text {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                wrapMode: Text.WordWrap
                Layout.alignment: Qt.AlignVCenter
                text: qsTr("Interface language:")
                color: theme.text
                font.pixelSize: theme.fontSize
            }

            SettingsComboBox {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                options: page.languageOptions
                currentIndex: page.currentLanguageIndex
                onActivated: function(index) {
                    page.selectLanguage(index);
                }
            }
        }

        RowLayout {
            x: 6
            width: parent.width - 12
            spacing: 8

            Text {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                wrapMode: Text.WordWrap
                Layout.alignment: Qt.AlignVCenter
                text: qsTr("Theme:")
                color: theme.text
                font.pixelSize: theme.fontSize
            }

            SettingsComboBox {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                options: page.themeOptions
                currentIndex: page.currentThemeIndex
                onActivated: function(index) {
                    page.currentThemeIndex = index;
                }
            }
        }

        SettingsCheckBox {
            visible: page.showCustomTitleBar
            width: parent.width
            text: qsTr("Use the custom window title bar")
            toolTip: qsTr("Draws the title bar in the app theme instead of the system one.\nRequires a restart.")
            tooltipHost: uiRoot
            checked: page.customWindowDecoration
            onToggled: page.customWindowDecoration = checked
        }

        SettingsCheckBox {
            width: parent.width
            text: qsTr("Show Session Timer in Status Bar")
            checked: page.showSessionTimer
            onToggled: page.showSessionTimer = checked
        }
    }

    SettingsCard {
        spacing: 8
        title: qsTr("Game Library")

        GridLayout {
            width: parent.width
            columns: 2
            columnSpacing: 16
            rowSpacing: 4

            SettingsCheckBox {
                Layout.fillWidth: true
                text: qsTr("Show Add-Ons Column")
                checked: page.showAddOns
                onToggled: page.showAddOns = checked
            }

            SettingsCheckBox {
                Layout.fillWidth: true
                text: qsTr("Show Size Column")
                checked: page.showSize
                onToggled: page.showSize = checked
            }

            SettingsCheckBox {
                Layout.fillWidth: true
                text: qsTr("Show File Types Column")
                checked: page.showTypes
                onToggled: page.showTypes = checked
            }

            SettingsCheckBox {
                Layout.fillWidth: true
                text: qsTr("Show Play Time Column")
                checked: page.showPlayTime
                onToggled: page.showPlayTime = checked
            }

            SettingsCheckBox {
                Layout.fillWidth: true
                text: qsTr("Show Path Column")
                checked: page.showPath
                onToggled: page.showPath = checked
            }
        }

        RowLayout {
            x: 6
            width: parent.width - 12
            spacing: 8

            Text {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                wrapMode: Text.WordWrap
                Layout.alignment: Qt.AlignVCenter
                text: qsTr("Folder Icon Size:")
                color: theme.text
                font.pixelSize: theme.fontSize
            }

            SettingsComboBox {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                options: page.folderIconSizeOptions
                currentIndex: page.currentFolderIconSizeIndex
                onActivated: function(index) {
                    page.currentFolderIconSizeIndex = index;
                }
            }
        }

        RowLayout {
            x: 6
            width: parent.width - 12
            spacing: 8

            Text {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                wrapMode: Text.WordWrap
                Layout.alignment: Qt.AlignVCenter
                text: qsTr("Row 1 Text:")
                color: theme.text
                font.pixelSize: theme.fontSize
            }

            SettingsComboBox {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                options: page.row1Options
                currentIndex: page.currentRow1Index
                onActivated: function(index) {
                    page.selectRow1(index);
                }
            }
        }

        RowLayout {
            x: 6
            width: parent.width - 12
            spacing: 8

            Text {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                wrapMode: Text.WordWrap
                Layout.alignment: Qt.AlignVCenter
                text: qsTr("Row 2 Text:")
                color: theme.text
                font.pixelSize: theme.fontSize
            }

            SettingsComboBox {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                options: page.row2Options
                currentIndex: page.currentRow2Index
                onActivated: function(index) {
                    page.selectRow2(index);
                }
            }
        }

        Rectangle {
            width: parent.width
            height: 1
            color: theme.mid
            opacity: 0.45
        }

        RowLayout {
            width: parent.width
            spacing: 8

            SettingsCheckBox {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                text: qsTr("Cache Game List Metadata")
                checked: page.cacheGameList
                onToggled: page.cacheGameList = checked
            }

            SettingsButton {
                text: qsTr("Reset Metadata Cache")
                onClicked: page.resetMetadataCache()
            }
        }
    }

    SettingsCard {
        spacing: 8
        title: qsTr("Performance Overlay")
        subtitle: qsTr("Checked items are drawn in order. Drag the handle to reorder.")

        Rectangle {
            id: overlayListBox

            width: parent.width
            height: overlayList.height + 8
            radius: theme.compactRadius
            color: theme.base
            border.width: 1
            border.color: theme.border
            clip: true

            ListView {
                id: overlayList
                readonly property int rowHeight: Math.max(34, Math.ceil(theme.fontSize * 1.5) + 12)

                x: 2
                y: 4
                width: parent.width - 4
                height: contentHeight
                interactive: false
                spacing: 2
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: overlayModel

                move: Transition {
                    NumberAnimation { property: "y"; duration: theme.slideDuration; easing.type: Easing.OutCubic }
                }

                moveDisplaced: Transition {
                    NumberAnimation { property: "y"; duration: theme.slideDuration; easing.type: Easing.OutCubic }
                }

                delegate: Rectangle {
                    id: overlayRow

                    required property int index
                    required property string key
                    required property string label
                    required property bool checked
                    readonly property bool selected: uiRoot.selectedOverlayIndex === index

                    width: overlayList.width
                    height: overlayList.rowHeight
                    radius: theme.smallRadius
                    scale: rowMouse.dragging ? 1.015 : 1.0
                    opacity: rowMouse.dragging ? 0.96 : 1.0
                    z: rowMouse.dragging ? 2 : 0
                    color: selected
                           ? theme.highlight
                           : (rowHover.hovered ? theme.alternateBase : "transparent")

                    Behavior on scale {
                        NumberAnimation { duration: theme.hoverDuration; easing.type: Easing.OutCubic }
                    }

                    Behavior on opacity {
                        NumberAnimation { duration: theme.hoverDuration; easing.type: Easing.OutCubic }
                    }

                    HoverHandler {
                        id: rowHover
                    }

                    SettingsCheckBox {
                        id: overlayCheck

                        x: 24
                        width: parent.width - 28
                        anchors.verticalCenter: parent.verticalCenter
                        text: overlayRow.label
                        checked: overlayRow.checked
                        labelColor: overlayRow.selected ? theme.highlightedText : theme.text
                        indicatorBorderColor: overlayRow.selected ? theme.highlightedText
                                                                  : theme.controlBorder
                        indicatorFocusColor: overlayRow.selected || checked ? theme.highlightedText
                                                                            : theme.focus
                        onToggled: {
                            overlayModel.setProperty(overlayRow.index, "checked",
                                                     overlayCheck.checked);
                            uiRoot.selectedOverlayIndex = overlayRow.index;
                            uiRoot.syncOverlayLayout();
                        }
                    }

                    Item {
                        anchors.left: parent.left
                        width: 22
                        height: parent.height

                        Grid {
                            anchors.centerIn: parent
                            columns: 2
                            spacing: 4

                            Repeater {
                                model: 6

                                Rectangle {
                                    width: 3
                                    height: 3
                                    radius: 1.5
                                    color: overlayRow.selected
                                           ? theme.highlightedText : theme.disabledText
                                }
                            }
                        }
                    }

                    MouseArea {
                        id: rowMouse

                        anchors.fill: parent
                        hoverEnabled: true
                        preventStealing: true
                        cursorShape: pressed ? Qt.ClosedHandCursor
                                             : (mouseX < 24 ? Qt.OpenHandCursor : Qt.ArrowCursor)

                        property int dragFrom: -1
                        property bool dragging: false
                        property real pressX: 0
                        property real pressY: 0

                        onPressed: function(mouse) {
                            dragFrom = overlayRow.index;
                            dragging = false;
                            pressX = mouse.x;
                            pressY = mouse.y;
                            uiRoot.selectedOverlayIndex = overlayRow.index;
                        }

                        onPositionChanged: function(mouse) {
                            if (!pressed || dragFrom < 0) {
                                return;
                            }
                            if (!dragging && Math.abs(mouse.x - pressX) < 4
                                    && Math.abs(mouse.y - pressY) < 4) {
                                return;
                            }
                            dragging = true;
                            const pos = mapToItem(overlayList, mouse.x, mouse.y);
                            const pitch = overlayRow.height + overlayList.spacing;
                            const target = Math.max(0, Math.min(overlayModel.count - 1,
                                                               Math.floor(pos.y / pitch)));
                            uiRoot.overlayDropTarget = target;
                            uiRoot.overlayDropRow = target;
                        }

                        onReleased: function(mouse) {
                            if (dragging) {
                                if (uiRoot.overlayDropTarget >= 0
                                        && uiRoot.overlayDropTarget !== dragFrom) {
                                    overlayModel.move(dragFrom, uiRoot.overlayDropTarget, 1);
                                    uiRoot.syncOverlayLayout();
                                }
                                uiRoot.overlayDropTarget = -1;
                            } else if (dragFrom >= 0 && pressX >= 24) {
                                overlayModel.setProperty(dragFrom, "checked",
                                                         !overlayModel.get(dragFrom).checked);
                                uiRoot.syncOverlayLayout();
                            }
                            dragFrom = -1;
                            dragging = false;
                        }

                        onCanceled: {
                            dragFrom = -1;
                            dragging = false;
                            uiRoot.overlayDropTarget = -1;
                        }
                    }
                }
            }

            Rectangle {
                id: overlayDropLine

                visible: opacity > 0.01
                opacity: uiRoot.overlayDropTarget >= 0 ? 1 : 0
                x: 2
                y: overlayList.y + uiRoot.overlayDropRow * (overlayList.rowHeight + overlayList.spacing) - 1
                width: overlayList.width
                height: 2
                radius: 1
                color: theme.highlight
                z: 3

                Behavior on y {
                    NumberAnimation { duration: theme.hoverDuration; easing.type: Easing.OutCubic }
                }

                Behavior on opacity {
                    NumberAnimation { duration: theme.hoverDuration }
                }
            }

            HoverHandler {
                id: overlayListHover
            }

            SettingsToolTip {
                host: uiRoot
                anchorItem: overlayListBox
                active: overlayListHover.hovered
                text: qsTr("Drag a row to reorder. Checked rows are drawn.")
            }
        }

        RowLayout {
            x: 6
            width: parent.width - 12
            spacing: 8

            Text {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                wrapMode: Text.WordWrap
                Layout.alignment: Qt.AlignVCenter
                text: qsTr("Position:")
                color: theme.text
                font.pixelSize: theme.fontSize
            }

            SettingsComboBox {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                options: page.overlayPositionOptions
                currentIndex: page.perfOverlayPosition
                onActivated: function(index) {
                    page.perfOverlayPosition = index;
                }
            }
        }
    }

    SettingsCard {
        spacing: 8
        title: qsTr("Screenshots")

        SettingsCheckBox {
            width: parent.width
            text: qsTr("Ask Where To Save Screenshots (Windows Only)")
            checked: page.enableScreenshotSaveAs
            onToggled: page.enableScreenshotSaveAs = checked
        }

        RowLayout {
            width: parent.width
            spacing: 8

            Text {
                Layout.preferredWidth: 160
                Layout.maximumWidth: 160
                Layout.alignment: Qt.AlignVCenter
                text: qsTr("Screenshots Path:")
                color: theme.text
                font.pixelSize: theme.fontSize
            }

            SettingsTextField {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                text: page.screenshotPath
                onTextEdited: page.screenshotPath = text
            }

            SettingsButton {
                Layout.preferredWidth: 44
                Layout.maximumWidth: 44
                text: "..."
                onClicked: page.browseScreenshotPath()
            }
        }

        RowLayout {
            x: 6
            width: parent.width - 12
            spacing: 8

            RowLayout {
                Layout.fillWidth: true
                Layout.preferredWidth: 1

                Text {
                    Layout.fillWidth: true
                    text: qsTr("Resolution:")
                    color: theme.text
                    font.pixelSize: theme.fontSize
                    wrapMode: Text.WordWrap
                }

                Text {
                    text: page.screenshotWidthText
                    color: theme.text
                    font.pixelSize: theme.fontSize
                }
            }

            Item {
                id: heightControl

                Layout.fillWidth: true
                Layout.preferredWidth: 1
                Layout.preferredHeight: 30

                RowLayout {
                    anchors.fill: parent
                    spacing: 4

                    SettingsTextField {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        text: page.screenshotHeightText
                        onTextEdited: page.screenshotHeightText = text
                    }

                    SettingsButton {
                        Layout.preferredWidth: 32
                        Layout.maximumWidth: 32
                        text: "\u25BE"
                        onClicked: {
                            if (heightPopup.opened) {
                                heightPopup.close();
                            } else {
                                heightPopup.open();
                            }
                        }
                    }
                }

                C.Popup {
                    id: heightPopup

                    x: 2
                    y: heightControl.height + 2
                    width: Math.max(0, heightControl.width - 4)
                    height: Math.min(heightOptionList.contentHeight + 8, 240)
                    padding: 4
                    modal: true
                    closePolicy: C.Popup.CloseOnEscape | C.Popup.CloseOnPressOutside

                    background: Rectangle {
                        color: theme.window
                        border.width: 1
                        border.color: theme.border
                        radius: theme.controlRadius
                    }

                    contentItem: ListView {
                        id: heightOptionList

                        clip: true
                        implicitHeight: contentHeight
                        model: page.screenshotHeightOptions
                        boundsBehavior: Flickable.StopAtBounds
                        C.ScrollIndicator.vertical: C.ScrollIndicator {}

                        delegate: Rectangle {
                            id: heightOptionRow

                            required property var modelData
                            required property int index

                            width: heightOptionList.width
                            height: 30
                            radius: 5
                            color: modelData.text === page.screenshotHeightText
                                   ? theme.highlight
                                   : (heightOptionMouse.containsMouse ? theme.alternateBase
                                                                      : "transparent")

                            Text {
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.leftMargin: 8
                                anchors.rightMargin: 8
                                anchors.verticalCenter: parent.verticalCenter
                                text: heightOptionRow.modelData.text
                                color: heightOptionRow.modelData.text === page.screenshotHeightText
                                       ? theme.highlightedText : theme.text
                                font.pixelSize: theme.fontSize
                                elide: Text.ElideRight
                            }

                            MouseArea {
                                id: heightOptionMouse

                                anchors.fill: parent
                                hoverEnabled: true
                                onClicked: {
                                    page.screenshotHeightText = heightOptionRow.modelData.text;
                                    heightPopup.close();
                                }
                            }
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
