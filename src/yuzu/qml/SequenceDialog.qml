// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts

Rectangle {
    id: root

    implicitWidth: 320
    implicitHeight: 110
    color: theme.window

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 10

        Rectangle {
            id: captureField
            objectName: "sequenceField"
            Layout.fillWidth: true
            Layout.preferredHeight: 30
            radius: theme.controlRadius
            color: theme.base
            border.width: activeFocus ? 2 : 1
            border.color: activeFocus ? theme.highlight : theme.border
            focus: true
            activeFocusOnTab: false

            Keys.onPressed: function(event) {
                dialog.capture(event.key, event.modifiers, event.text);
                event.accepted = true;
            }
            Keys.onShortcutOverride: function(event) {
                event.accepted = true;
            }

            Text {
                anchors.fill: parent
                anchors.leftMargin: 10
                anchors.rightMargin: 10
                verticalAlignment: Text.AlignVCenter
                text: dialog.sequenceText.length > 0 ? dialog.sequenceText
                                                     : qsTr("Press shortcut")
                color: dialog.sequenceText.length > 0 ? theme.text : theme.placeholderText
                font.pixelSize: theme.fontSize
                elide: Text.ElideRight
            }

            MouseArea {
                anchors.fill: parent
                onClicked: captureField.forceActiveFocus()
            }
        }

        Item {
            Layout.fillHeight: true
        }

        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            spacing: 8

            SettingsButton {
                objectName: "okButton"
                text: qsTr("OK")
                focusPolicy: Qt.NoFocus
                onClicked: dialog.accept()
            }

            SettingsButton {
                objectName: "cancelButton"
                text: qsTr("Cancel")
                focusPolicy: Qt.NoFocus
                onClicked: dialog.reject()
            }
        }
    }
}
