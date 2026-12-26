// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

SettingsPage {
    id: uiRoot

    property int selectedOverlayIndex: 0
    property int overlayDropTarget: -1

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
        title: qsTr("General")

        Text {
            width: parent.width
            text: qsTr("Note: Changing language will apply your configuration.")
            color: theme.text
            font.pixelSize: theme.fontSize
            wrapMode: Text.WordWrap
        }

        RowLayout {
            width: parent.width
            spacing: 8

            Text {
                Layout.preferredWidth: 150
                Layout.maximumWidth: 150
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
            width: parent.width
            spacing: 8

            Text {
                Layout.preferredWidth: 150
                Layout.maximumWidth: 150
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
            width: parent.width
            text: qsTr("Show Session Timer in Status Bar")
            checked: page.showSessionTimer
            onToggled: page.showSessionTimer = checked
        }
    }

    SettingsCard {
        spacing: 8
        title: qsTr("Game List")

        SettingsCheckBox {
            width: parent.width
            text: qsTr("Show Add-Ons Column")
            checked: page.showAddOns
            onToggled: page.showAddOns = checked
        }

        SettingsCheckBox {
            width: parent.width
            text: qsTr("Show Size Column")
            checked: page.showSize
            onToggled: page.showSize = checked
        }

        SettingsCheckBox {
            width: parent.width
            text: qsTr("Show File Types Column")
            checked: page.showTypes
            onToggled: page.showTypes = checked
        }

        SettingsCheckBox {
            width: parent.width
            text: qsTr("Show Play Time Column")
            checked: page.showPlayTime
            onToggled: page.showPlayTime = checked
        }

        SettingsCheckBox {
            width: parent.width
            text: qsTr("Show Path Column")
            checked: page.showPath
            onToggled: page.showPath = checked
        }

        RowLayout {
            width: parent.width
            spacing: 8

            Text {
                Layout.preferredWidth: 150
                Layout.maximumWidth: 150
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
            width: parent.width
            spacing: 8

            Text {
                Layout.preferredWidth: 150
                Layout.maximumWidth: 150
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
            width: parent.width
            spacing: 8

            Text {
                Layout.preferredWidth: 150
                Layout.maximumWidth: 150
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
    }

    SettingsCard {
        spacing: 8
        title: qsTr("Performance Overlay")

        Text {
            width: parent.width
            text: qsTr("Items (checked items are drawn in this order; drag a row to reorder):")
            color: theme.text
            font.pixelSize: theme.fontSize
            wrapMode: Text.WordWrap
        }

        Rectangle {
            id: overlayListBox

            width: parent.width
            height: overlayList.height + 8
            radius: 6
            color: theme.base
            border.width: 1
            border.color: theme.mid
            clip: true

            ListView {
                id: overlayList

                x: 2
                y: 4
                width: parent.width - 4
                height: contentHeight
                interactive: false
                spacing: 2
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: overlayModel

                delegate: Rectangle {
                    id: overlayRow

                    required property int index
                    required property string key
                    required property string label
                    required property bool checked

                    width: overlayList.width
                    height: 34
                    radius: 4
                    color: uiRoot.selectedOverlayIndex === index
                           ? theme.highlight
                           : (rowHover.hovered ? theme.alternateBase : "transparent")

                    HoverHandler {
                        id: rowHover
                    }

                    MouseArea {
                        anchors.fill: parent
                        onClicked: uiRoot.selectedOverlayIndex = overlayRow.index
                    }

                    SettingsCheckBox {
                        id: overlayCheck

                        x: 24
                        width: parent.width - 28
                        anchors.verticalCenter: parent.verticalCenter
                        text: overlayRow.label
                        checked: overlayRow.checked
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
                                    color: overlayRow.index === uiRoot.selectedOverlayIndex
                                           ? theme.highlightedText : theme.disabledText
                                }
                            }
                        }

                        MouseArea {
                            id: gripMouse

                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor

                            property int dragFrom: -1

                            onPressed: function(mouse) {
                                dragFrom = overlayRow.index;
                                uiRoot.selectedOverlayIndex = overlayRow.index;
                                uiRoot.overlayDropTarget = overlayRow.index;
                            }

                            onPositionChanged: function(mouse) {
                                if (!pressed || dragFrom < 0) {
                                    return;
                                }
                                const pos = mapToItem(overlayList, mouse.x, mouse.y);
                                const target = Math.max(0, Math.min(overlayModel.count - 1,
                                                                   Math.floor(pos.y / 36)));
                                uiRoot.overlayDropTarget = target;
                            }

                            onReleased: function(mouse) {
                                if (dragFrom >= 0 && uiRoot.overlayDropTarget >= 0
                                        && uiRoot.overlayDropTarget !== dragFrom) {
                                    overlayModel.move(dragFrom, uiRoot.overlayDropTarget);
                                    uiRoot.syncOverlayLayout();
                                }
                                dragFrom = -1;
                                uiRoot.overlayDropTarget = -1;
                            }

                            onCanceled: {
                                dragFrom = -1;
                                uiRoot.overlayDropTarget = -1;
                            }
                        }
                    }
                }
            }

            Rectangle {
                visible: uiRoot.overlayDropTarget >= 0
                x: 2
                y: 4 + uiRoot.overlayDropTarget * 36 - 1
                width: overlayList.width
                height: 2
                radius: 1
                color: theme.highlight
                z: 3
            }

            HoverHandler {
                id: overlayListHover
            }

            SettingsToolTip {
                host: uiRoot
                anchorItem: overlayListBox
                active: overlayListHover.hovered
                text: qsTr("Drag rows to reorder. Checked rows are drawn.")
            }
        }

        RowLayout {
            width: parent.width
            spacing: 8

            Text {
                Layout.preferredWidth: 150
                Layout.maximumWidth: 150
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
                Layout.preferredWidth: 150
                Layout.maximumWidth: 150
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
            width: parent.width
            spacing: 8

            Text {
                Layout.preferredWidth: 150
                Layout.maximumWidth: 150
                Layout.alignment: Qt.AlignVCenter
                text: qsTr("Resolution:")
                color: theme.text
                font.pixelSize: theme.fontSize
            }

            Text {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                Layout.alignment: Qt.AlignVCenter
                horizontalAlignment: Text.AlignRight
                text: page.screenshotWidthText
                color: theme.text
                font.pixelSize: theme.fontSize
                elide: Text.ElideRight
            }

            Item {
                id: heightControl

                Layout.preferredWidth: 180
                Layout.maximumWidth: 180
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
                        border.color: theme.mid
                        radius: 8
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
