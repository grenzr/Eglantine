// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts

Rectangle {
    id: root

    implicitWidth: 360
    implicitHeight: column.implicitHeight + 24
    color: theme.window

    function tryAccept() {
        if (dialog.acceptable) {
            dialog.accept();
        }
    }

    ColumnLayout {
        id: column
        anchors.fill: parent
        anchors.margins: 12
        spacing: 8

        Text {
            Layout.fillWidth: true
            text: dialog.labelText
            color: theme.text
            font.pixelSize: theme.fontSize
            wrapMode: Text.WordWrap
        }

        SettingsTextField {
            id: entry
            objectName: "textEntry"
            Layout.fillWidth: true
            maximumLength: dialog.maxLength
            focus: true
            Keys.onEscapePressed: dialog.reject()
            Keys.onReturnPressed: root.tryAccept()
            Keys.onEnterPressed: root.tryAccept()
            onTextEdited: {
                const result = dialog.edit(text, cursorPosition);
                if (result.text !== text) {
                    text = result.text;
                    cursorPosition = result.cursor;
                }
            }
        }

        Text {
            objectName: "invalidLabel"
            Layout.fillWidth: true
            visible: dialog.invalidCharacters.length > 0
            text: dialog.invalidText
            color: theme.text
            font.pixelSize: theme.fontSize
            wrapMode: Text.WordWrap
        }

        DialogActions {
            targetDialog: dialog
            acceptEnabled: dialog.acceptable
        }
    }
}
