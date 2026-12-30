// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

Rectangle {
    id: root

    property string coordText: ""
    readonly property var bindings: touchFromButton.bindings

    function toDevice(px, py) {
        const w = touchScreen.width;
        const h = touchScreen.height;
        const tx = 0.5 + px * (touchFromButton.screenWidth - 1) / Math.max(1, w - 1);
        const ty = 0.5 + py * (touchFromButton.screenHeight - 1) / Math.max(1, h - 1);
        if (tx >= 0.5 && tx < touchFromButton.screenWidth && ty >= 0.5
                && ty < touchFromButton.screenHeight) {
            return Qt.point(Math.floor(tx), Math.floor(ty));
        }
        return null;
    }

    function coordinateLabel(point) {
        return point ? "X: " + point.x + ", Y: " + point.y : "";
    }

    implicitWidth: 560
    implicitHeight: 620
    color: theme.window
    focus: true

    Keys.onEscapePressed: dialog.reject()
    Keys.onDeletePressed: touchFromButton.deleteBinding()

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 8

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Text {
                text: qsTr("Mapping:")
                color: theme.text
                font.pixelSize: theme.fontSize
            }

            SettingsComboBox {
                objectName: "mapping"
                Layout.fillWidth: true
                enabled: !touchFromButton.polling
                options: touchFromButton.mappings.map(name => ({ text: name }))
                currentIndex: touchFromButton.mappingIndex
                onActivated: function(index) {
                    touchFromButton.mappingIndex = index;
                }
            }

            SettingsButton {
                objectName: "buttonNew"
                text: qsTr("New")
                onClicked: touchFromButton.newMapping()
            }

            SettingsButton {
                objectName: "buttonDelete"
                enabled: touchFromButton.mappings.length > 1
                text: qsTr("Delete")
                onClicked: touchFromButton.deleteMapping()
            }

            SettingsButton {
                objectName: "buttonRename"
                text: qsTr("Rename")
                onClicked: touchFromButton.renameMapping()
            }
        }

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 1
            color: theme.mid
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Text {
                Layout.fillWidth: true
                text: qsTr("Click the bottom area to add a point, then press a button to bind.\nDrag points to change position, or double-click table cells to edit values.")
                textFormat: Text.PlainText
                color: theme.text
                font.pixelSize: theme.fontSize
                wrapMode: Text.WordWrap
            }

            SettingsButton {
                objectName: "buttonDeleteBind"
                enabled: touchFromButton.currentBinding >= 0 && !touchFromButton.polling
                text: qsTr("Delete Point")
                onClicked: touchFromButton.deleteBinding()
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 180
            radius: theme.compactRadius
            color: theme.base
            border.width: 1
            border.color: theme.border
            clip: true

            ListView {
                id: bindingList
                objectName: "bindingList"
                anchors.fill: parent
                anchors.margins: 1
                model: root.bindings
                boundsBehavior: Flickable.StopAtBounds
                headerPositioning: ListView.OverlayHeader
                C.ScrollBar.vertical: C.ScrollBar {}

                readonly property real columnWidth: width / 3

                header: Rectangle {
                    z: 2
                    width: bindingList.width
                    height: 26
                    color: theme.button

                    Row {
                        anchors.fill: parent

                        Repeater {
                            model: [qsTr("Button"), qsTr("X"), qsTr("Y")]

                            delegate: Text {
                                required property string modelData

                                width: bindingList.columnWidth
                                height: 26
                                leftPadding: 8
                                text: modelData
                                color: theme.buttonText
                                font.pixelSize: theme.fontSize
                                font.bold: true
                                verticalAlignment: Text.AlignVCenter
                            }
                        }
                    }
                }

                delegate: Rectangle {
                    id: bindingRow

                    required property var modelData
                    required property int index
                    readonly property bool selected: index === touchFromButton.currentBinding

                    width: bindingList.width
                    height: 28
                    color: selected ? theme.highlight
                                    : (index % 2 === 0 ? theme.base : theme.alternateBase)

                    Row {
                        anchors.fill: parent

                        Text {
                            width: bindingList.columnWidth
                            height: parent.height
                            leftPadding: 8
                            text: bindingRow.modelData.button
                            color: bindingRow.selected ? theme.highlightedText : theme.text
                            font.pixelSize: theme.fontSize
                            verticalAlignment: Text.AlignVCenter
                            elide: Text.ElideRight

                            MouseArea {
                                anchors.fill: parent
                                onClicked: {
                                    root.forceActiveFocus();
                                    touchFromButton.currentBinding = bindingRow.index;
                                }
                                onDoubleClicked: touchFromButton.editBinding(bindingRow.index)
                            }
                        }

                        Repeater {
                            model: [
                                { field: "x", maximum: touchFromButton.screenWidth - 1 },
                                { field: "y", maximum: touchFromButton.screenHeight - 1 }
                            ]

                            delegate: Item {
                                id: coordinateCell

                                required property var modelData
                                property bool editing: false

                                width: bindingList.columnWidth
                                height: bindingRow.height

                                Text {
                                    anchors.fill: parent
                                    leftPadding: 8
                                    visible: !coordinateCell.editing
                                    text: bindingRow.modelData[coordinateCell.modelData.field]
                                    color: bindingRow.selected ? theme.highlightedText : theme.text
                                    font.pixelSize: theme.fontSize
                                    verticalAlignment: Text.AlignVCenter
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    enabled: !coordinateCell.editing
                                    onClicked: {
                                        root.forceActiveFocus();
                                        touchFromButton.currentBinding = bindingRow.index;
                                    }
                                    onDoubleClicked: {
                                        touchFromButton.currentBinding = bindingRow.index;
                                        coordinateCell.editing = true;
                                        editor.text = bindingRow.modelData[coordinateCell.modelData.field];
                                        editor.forceActiveFocus();
                                        editor.selectAll();
                                    }
                                }

                                SettingsTextField {
                                    id: editor
                                    anchors.fill: parent
                                    anchors.margins: 1
                                    visible: coordinateCell.editing
                                    validator: IntValidator {}

                                    function commit() {
                                        if (!coordinateCell.editing) {
                                            return;
                                        }
                                        coordinateCell.editing = false;
                                        const value = Math.max(0, Math.min(coordinateCell.modelData.maximum,
                                                                           parseInt(text) || 0));
                                        const row = bindingRow.modelData;
                                        if (coordinateCell.modelData.field === "x") {
                                            touchFromButton.setCoordinates(bindingRow.index, value, row.y);
                                        } else {
                                            touchFromButton.setCoordinates(bindingRow.index, row.x, value);
                                        }
                                        root.forceActiveFocus();
                                    }

                                    onAccepted: commit()
                                    onActiveFocusChanged: if (!activeFocus) commit()
                                    Keys.onEscapePressed: {
                                        coordinateCell.editing = false;
                                        root.forceActiveFocus();
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            Rectangle {
                id: touchScreen
                objectName: "bottomScreen"
                anchors.horizontalCenter: parent.horizontalCenter
                width: Math.min(parent.width, parent.height * 4 / 3)
                height: Math.min(parent.height, parent.width * 3 / 4)
                color: theme.base
                border.width: 1
                border.color: theme.border

                MouseArea {
                    anchors.fill: parent
                    hoverEnabled: true
                    acceptedButtons: Qt.LeftButton
                    onPositionChanged: function(mouse) {
                        root.coordText = root.coordinateLabel(root.toDevice(mouse.x, mouse.y));
                    }
                    onExited: root.coordText = ""
                    onClicked: function(mouse) {
                        const point = root.toDevice(mouse.x, mouse.y);
                        if (point) {
                            root.forceActiveFocus();
                            touchFromButton.newBinding(point.x, point.y);
                        }
                    }
                }

                Repeater {
                    model: root.bindings

                    delegate: Text {
                        id: dot

                        required property var modelData
                        required property int index
                        readonly property bool selected: index === touchFromButton.currentBinding

                        z: selected ? 2 : 1
                        x: modelData.x * (touchScreen.width - 1) / (touchFromButton.screenWidth - 1)
                           - width / 2 + 0.5
                        y: modelData.y * (touchScreen.height - 1) / (touchFromButton.screenHeight - 1)
                           - height / 2 + 0.5
                        text: "\u00D7"
                        font.family: "monospace"
                        font.pointSize: 20
                        color: selected ? theme.highlight : theme.text

                        MouseArea {
                            property point start
                            property bool dragging: false

                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onPressed: function(mouse) {
                                root.forceActiveFocus();
                                touchFromButton.currentBinding = dot.index;
                                start = mapToItem(touchScreen, mouse.x, mouse.y);
                                dragging = false;
                            }
                            onPositionChanged: function(mouse) {
                                if (!pressed) {
                                    return;
                                }
                                const pos = mapToItem(touchScreen, mouse.x, mouse.y);
                                if (!dragging) {
                                    dragging = Math.abs(pos.x - start.x) + Math.abs(pos.y - start.y)
                                               >= Qt.styleHints.startDragDistance;
                                    if (!dragging) {
                                        return;
                                    }
                                }
                                const clamped = root.toDevice(
                                    Math.max(0, Math.min(touchScreen.width - 1, pos.x)),
                                    Math.max(0, Math.min(touchScreen.height - 1, pos.y)));
                                if (clamped) {
                                    touchFromButton.setCoordinates(dot.index, clamped.x, clamped.y);
                                    root.coordText = root.coordinateLabel(clamped);
                                }
                            }
                            onReleased: dragging = false
                        }
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Text {
                objectName: "coordLabel"
                Layout.fillWidth: true
                text: root.coordText
                color: theme.text
                font.pixelSize: theme.fontSize
            }

            SettingsButton {
                objectName: "okButton"
                text: qsTr("OK")
                onClicked: touchFromButton.ApplyConfiguration()
            }

            SettingsButton {
                objectName: "cancelButton"
                text: qsTr("Cancel")
                onClicked: dialog.reject()
            }
        }
    }
}
