// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick

Rectangle {
    id: root
    radius: theme.controlRadius
    color: theme.base
    border.width: 1
    border.color: input.activeFocus ? theme.highlight : theme.border

    MouseArea {
        anchors.fill: parent
        onClicked: {
            input.forceActiveFocus();
            if (settingsSearch.query.length > 0) {
                settingsSearch.showResults();
            }
        }
    }

    TextInput {
        id: input
        anchors.fill: parent
        anchors.leftMargin: 5
        anchors.rightMargin: clearButton.visible ? 28 : 5
        verticalAlignment: TextInput.AlignVCenter
        color: theme.text
        selectionColor: theme.highlight
        selectedTextColor: theme.highlightedText
        font.pixelSize: theme.fontSize
        clip: true
        selectByMouse: true
        text: settingsSearch.query
        onTextEdited: {
            if (settingsSearch.query !== text) {
                settingsSearch.query = text;
            }
        }
        onActiveFocusChanged: {
            if (activeFocus && settingsSearch.query.length > 0) {
                settingsSearch.showResults();
            }
        }
        Keys.onEscapePressed: settingsSearch.dismiss()

        Connections {
            target: settingsSearch
            function onQueryChanged() {
                if (input.text !== settingsSearch.query) {
                    input.text = settingsSearch.query;
                }
            }
        }
    }

    Text {
        anchors.left: parent.left
        anchors.leftMargin: 5
        anchors.right: parent.right
        anchors.rightMargin: 5
        anchors.verticalCenter: parent.verticalCenter
        visible: input.text.length === 0
        elide: Text.ElideRight
        text: qsTr("Search settings")
        color: theme.placeholderText
        font.pixelSize: theme.fontSize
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
        color: clearMouse.containsMouse ? theme.highlight : "transparent"

        Text {
            anchors.centerIn: parent
            text: "\u00D7"
            color: clearMouse.containsMouse ? theme.base : theme.text
            font.pixelSize: theme.fontSize
            font.bold: true
        }

        MouseArea {
            id: clearMouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: settingsSearch.clear()
        }
    }
}
