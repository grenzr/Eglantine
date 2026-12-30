// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick

Rectangle {
    id: root

    implicitHeight: Math.max(30, theme.fontSize + 16)
    color: theme.alternateBase
    bottomLeftRadius: statusBar.roundedBottom ? 8 : 0
    bottomRightRadius: statusBar.roundedBottom ? 8 : 0

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        height: 1
        color: theme.border
    }

    Row {
        id: row

        anchors.fill: parent
        anchors.leftMargin: 5
        anchors.rightMargin: 5
        anchors.topMargin: 3
        anchors.bottomMargin: 3
        spacing: 4

        readonly property real fixedWidth: {
            let total = 0;
            for (let i = 0; i < repeater.count; ++i) {
                const item = repeater.itemAt(i);
                if (item && !item.statusItem.stretch && item.visible) {
                    total += item.implicitWidth + spacing;
                }
            }
            return total;
        }

        Repeater {
            id: repeater

            model: statusBar.items

            delegate: Item {
                id: cell

                required property var modelData
                readonly property var statusItem: modelData
                readonly property bool isButton: statusItem.kind === 1
                readonly property bool actionable: (isButton || statusItem.role === "clickable")
                                                   && (statusItem.text.length > 0 || statusItem.toolTip.length > 0)
                readonly property bool isGpu: statusItem.role === "gpu"
                readonly property bool active: statusItem.checkable && statusItem.checked

                visible: statusItem.visible || statusItem.stretch
                enabled: statusItem.enabled
                activeFocusOnTab: actionable && enabled && visible
                objectName: statusItem.objectName + "Delegate"
                height: row.height
                implicitWidth: statusItem.stretch ? 0
                                                  : content.implicitWidth + (isButton ? 14 : 8)
                width: statusItem.stretch ? Math.max(0, row.width - row.fixedWidth) : implicitWidth

                function report() {
                    const point = cell.mapToItem(root, 0, 0);
                    statusItem.setGeometry(point.x, point.y, width, height);
                }

                onXChanged: report()
                onWidthChanged: report()
                Component.onCompleted: report()

                Accessible.role: actionable ? Accessible.Button : Accessible.StaticText
                Accessible.name: statusItem.stretch ? statusBar.message
                                : (statusItem.text.length > 0 ? statusItem.text : statusItem.toolTip)
                Accessible.description: statusItem.toolTip
                Accessible.checkable: statusItem.checkable
                Accessible.checked: statusItem.checked
                Accessible.onPressAction: if (actionable && enabled) statusItem.click()
                Keys.onPressed: function(event) {
                    if (actionable && enabled && (event.key === Qt.Key_Space || event.key === Qt.Key_Return || event.key === Qt.Key_Enter)) {
                        statusItem.click();
                        event.accepted = true;
                    }
                }

                Rectangle {
                    anchors.fill: parent
                    radius: 6
                    color: "transparent"
                    border.width: cell.activeFocus ? 2 : 0
                    border.color: theme.focus
                    z: 1
                }

                Rectangle {
                    anchors.fill: parent
                    visible: cell.isButton
                    radius: theme.compactRadius
                    color: {
                        if (cell.isGpu && cell.statusItem.enabled) {
                            if (cell.active) {
                                return statusBar.gpuAccurateColor.a > 0 ? statusBar.gpuAccurateColor
                                                                        : "transparent";
                            }
                            return statusBar.gpuFastColor.a > 0 ? statusBar.gpuFastColor
                                                                : theme.highlight;
                        }
                        return (mouse.containsMouse && cell.statusItem.enabled) || cell.active
                                ? theme.midlight : "transparent";
                    }
                    border.width: {
                        if (cell.isGpu && cell.statusItem.enabled
                                && statusBar.gpuAccurateColor.a === 0) {
                            return 2;
                        }
                        return (mouse.containsMouse && cell.statusItem.enabled) || cell.active ? 1 : 0;
                    }
                    border.color: {
                        if (cell.isGpu && cell.statusItem.enabled
                                && statusBar.gpuAccurateColor.a === 0) {
                            return cell.active ? theme.highlight : "transparent";
                        }
                        return mouse.containsMouse ? theme.highlight : theme.mid;
                    }
                }

                Row {
                    id: content

                    anchors.centerIn: cell.statusItem.stretch ? undefined : parent
                    anchors.left: cell.statusItem.stretch ? parent.left : undefined
                    anchors.leftMargin: 4
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 4

                    Image {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: cell.statusItem.iconSource.length > 0
                        source: cell.statusItem.iconSource
                        sourceSize: Qt.size(16, 16)
                        width: visible ? 16 : 0
                        height: 16
                        opacity: cell.statusItem.enabled ? 1 : theme.disabledOpacity
                    }

                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: text.length > 0
                        width: cell.statusItem.stretch ? Math.max(0, cell.width - 8) : implicitWidth
                        elide: cell.statusItem.stretch ? Text.ElideRight : Text.ElideNone
                        text: cell.statusItem.stretch ? statusBar.message : cell.statusItem.text
                        font.pixelSize: theme.fontSize
                        color: {
                            if (!cell.statusItem.enabled) {
                                return theme.disabledText;
                            }
                            if (cell.statusItem.textColor.a > 0) {
                                return cell.statusItem.textColor;
                            }
                            if (cell.isGpu) {
                                if (cell.active) {
                                    return statusBar.gpuAccurateText.a > 0 ? statusBar.gpuAccurateText
                                                                           : theme.buttonText;
                                }
                                return statusBar.gpuFastColor.a > 0 ? theme.buttonText
                                                                    : theme.highlightedText;
                            }
                            return cell.isButton ? theme.buttonText : theme.windowText;
                        }
                    }
                }

                MouseArea {
                    id: mouse

                    anchors.fill: parent
                    hoverEnabled: true
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    onExited: cell.statusItem.hideToolTip()
                    cursorShape: cell.isButton || cell.statusItem.role === "clickable"
                                 ? Qt.PointingHandCursor : Qt.ArrowCursor
                    onClicked: function(event) {
                        if (event.button === Qt.RightButton) {
                            cell.statusItem.requestContextMenu(event.x, event.y);
                        } else {
                            cell.statusItem.click();
                        }
                    }
                    onWheel: function(event) {
                        cell.statusItem.scroll(event.angleDelta.y);
                    }
                }

                Timer {
                    interval: 500
                    running: mouse.containsMouse && cell.statusItem.toolTip.length > 0
                    onTriggered: cell.statusItem.showToolTip(mouse.mouseX, mouse.mouseY)
                }
            }
        }
    }
}
