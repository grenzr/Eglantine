// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls.Basic as C
import QtQuick.Layouts

Item {
    id: root

    property Item tooltipHost: null
    readonly property int controlHeight: 30
    readonly property var modeIcons: ["layout-list", "layout-grid", "gallery-horizontal-end"]
    readonly property var modeTips: [qsTranslate("GameListSearchField", "Tree View"),
                                     qsTranslate("GameListSearchField", "Grid View"),
                                     qsTranslate("GameListSearchField", "Carousel View")]

    implicitHeight: controlHeight + 16

    function focusSearch() {
        input.forceActiveFocus();
        input.selectAll();
    }

    LibraryColors {
        id: colors
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 16
        anchors.rightMargin: 16
        anchors.topMargin: 8
        anchors.bottomMargin: 8
        spacing: 8

        Repeater {
            model: 3

            LibraryIconButton {
                required property int index
                Layout.preferredWidth: root.controlHeight
                Layout.preferredHeight: root.controlHeight
                checkable: true
                checked: library.mode === index
                iconSource: theme.iconUrl(root.modeIcons[index], theme.windowText)
                toolTip: root.modeTips[index]
                tooltipHost: root.tooltipHost
                onClicked: {
                    checked = Qt.binding(() => library.mode === index);
                    library.requestMode(index);
                }
            }
        }

        Item {
            Layout.preferredWidth: 8
        }

        SettingsSlider {
            id: sizeSlider
            Layout.preferredWidth: 140
            from: library.minIconSize
            to: library.maxIconSize
            stepSize: 1
            snapMode: C.Slider.SnapAlways
            value: library.iconSize
            hoverEnabled: true
            Accessible.name: sizeTip.text
            onMoved: library.requestIconSize(Math.round(value))

            Connections {
                target: library
                function onAppearanceChanged() {
                    if (!sizeSlider.pressed) {
                        sizeSlider.value = library.iconSize;
                    }
                }
            }

            SettingsToolTip {
                id: sizeTip
                host: root.tooltipHost
                anchorItem: sizeSlider
                active: sizeSlider.hovered || sizeSlider.pressed
                text: (library.fixedIconSize
                       ? qsTranslate("GameListSearchField", "Icon size: %1 px")
                       : qsTranslate("GameListSearchField", "Icon size: %1%"))
                          .arg(Math.round(sizeSlider.value))
            }
        }

        FittedCheckBox {
            objectName: "fixedIconSize"
            text: qsTranslate("GameListSearchField", "Fixed size")
            checked: library.fixedIconSize
            onClicked: {
                checked = Qt.binding(() => library.fixedIconSize);
                library.setFixedIconSize(!library.fixedIconSize);
            }
        }

        SettingsCheckBox {
            visible: library.mode !== 0
            text: qsTranslate("GameListSearchField", "Show Names")
            checked: library.showNames
            onClicked: {
                checked = Qt.binding(() => library.showNames);
                library.toggleShowNames();
            }
        }

        Item {
            Layout.fillWidth: true
        }

        Text {
            visible: library.filterText.length > 0
            text: qsTranslate("GameListSearchField", "%1 of %n result(s)", "", library.totalResults)
                      .arg(library.visibleResults)
            color: theme.withAlpha(theme.windowText, 160 / 255)
            font.pixelSize: theme.fontSize
        }

        C.AbstractButton {
            id: sortButton
            objectName: "gameListSort"
            Layout.preferredHeight: root.controlHeight
            hoverEnabled: true
            implicitWidth: sortRow.implicitWidth + 20
            Accessible.name: sortText.text
            onClicked: {
                const pos = sortButton.mapToItem(null, 0, sortButton.height);
                library.sortMenu(pos.x, pos.y);
            }

            background: Rectangle {
                radius: theme.compactRadius
                color: sortButton.down ? theme.mid : (sortButton.hovered ? theme.midlight : "transparent")
                border.width: sortButton.visualFocus ? 1 : 0
                border.color: theme.highlight
            }

            contentItem: Row {
                id: sortRow
                spacing: 6
                leftPadding: 10
                Image {
                    anchors.verticalCenter: parent.verticalCenter
                    source: theme.iconUrl(library.sortDescending ? "arrow-down-wide-narrow"
                                                               : "arrow-up-narrow-wide", theme.windowText)
                    sourceSize: Qt.size(16, 16)
                }
                Text {
                    id: sortText
                    anchors.verticalCenter: parent.verticalCenter
                    text: library.sortLabel
                    color: theme.windowText
                    font.pixelSize: theme.fontSize
                }
            }
        }

        LibraryIconButton {
            objectName: "customizeHome"
            Layout.preferredWidth: root.controlHeight
            Layout.preferredHeight: root.controlHeight
            checkable: true
            checked: library.customizeOpen
            iconSource: theme.iconUrl("customize", theme.windowText)
            toolTip: qsTranslate("GameListSearchField", "Customize Home Screen")
            tooltipHost: root.tooltipHost
            onClicked: {
                checked = Qt.binding(() => library.customizeOpen);
                library.toggleCustomize();
            }
        }

        Rectangle {
            id: field
            Layout.preferredWidth: 280
            Layout.preferredHeight: root.controlHeight
            radius: theme.compactRadius
            color: theme.base
            border.width: 1
            border.color: input.activeFocus ? theme.highlight : theme.border

            Image {
                id: searchIcon
                anchors.left: parent.left
                anchors.leftMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                source: theme.iconUrl("search", theme.text)
                sourceSize: Qt.size(16, 16)
            }

            TextInput {
                id: input
                objectName: "gameListSearch"
                anchors.left: searchIcon.right
                anchors.leftMargin: 6
                anchors.right: clearButton.visible ? clearButton.left : parent.right
                anchors.rightMargin: 6
                anchors.verticalCenter: parent.verticalCenter
                color: theme.text
                selectionColor: theme.highlight
                selectedTextColor: theme.highlightedText
                font.pixelSize: theme.fontSize
                clip: true
                selectByMouse: true
                text: library.filterText
                Accessible.name: qsTranslate("GameListSearchField", "Search...")
                onTextEdited: library.filterText = text
                Keys.onPressed: (event) => {
                    if (event.key === Qt.Key_Escape) {
                        if (text.length > 0) {
                            library.filterText = "";
                            event.accepted = true;
                        }
                    } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                        if (library.visibleResults === 1 && text.length > 0) {
                            library.searchAccepted();
                            event.accepted = true;
                        }
                    }
                }

                Text {
                    anchors.fill: parent
                    verticalAlignment: Text.AlignVCenter
                    visible: input.text.length === 0
                    text: qsTranslate("GameListSearchField", "Search...")
                    color: theme.placeholderText
                    font.pixelSize: theme.fontSize
                    elide: Text.ElideRight
                }
            }

            Rectangle {
                id: clearButton
                visible: input.text.length > 0
                anchors.right: parent.right
                anchors.rightMargin: 6
                anchors.verticalCenter: parent.verticalCenter
                width: 18
                height: 18
                radius: 9
                color: clearMouse.containsMouse ? theme.highlight : theme.mid

                Text {
                    anchors.centerIn: parent
                    text: "\u00D7"
                    color: theme.base
                    font.pixelSize: 13
                    font.bold: true
                }

                MouseArea {
                    id: clearMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: library.filterText = ""
                }
            }
        }

        Text {
            visible: library.controllerHints.length > 0
            text: library.controllerHints
            color: theme.windowText
            font.pixelSize: theme.fontSize
        }
    }
}
