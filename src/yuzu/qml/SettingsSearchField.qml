// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick

Rectangle {
    id: root
    radius: 6
    color: settingsSearch.inputColor
    border.width: 1
    border.color: input.activeFocus ? settingsSearch.accentColor : settingsSearch.borderColor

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
        anchors.leftMargin: 10
        anchors.rightMargin: clearButton.visible ? 28 : 10
        verticalAlignment: TextInput.AlignVCenter
        color: settingsSearch.textColor
        selectionColor: settingsSearch.accentColor
        selectedTextColor: settingsSearch.inputColor
        font.pixelSize: 13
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
        anchors.leftMargin: 10
        anchors.right: parent.right
        anchors.rightMargin: 28
        anchors.verticalCenter: parent.verticalCenter
        visible: input.text.length === 0
        elide: Text.ElideRight
        text: qsTr("Search settings")
        color: settingsSearch.placeholderColor
        font.pixelSize: 13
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
        color: clearMouse.containsMouse ? settingsSearch.accentColor : settingsSearch.borderColor

        Text {
            anchors.centerIn: parent
            text: "\u00D7"
            color: settingsSearch.inputColor
            font.pixelSize: 13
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
