// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts

RowLayout {
    id: root

    required property var targetDialog
    property alias acceptName: acceptButton.objectName
    property alias acceptText: acceptButton.text
    property alias acceptEnabled: acceptButton.enabled
    property alias highlighted: acceptButton.highlighted
    property alias acceptFocus: acceptButton.focus
    property alias showCancel: cancelButton.visible
    property bool cancelFirst: false

    Layout.fillWidth: true
    spacing: theme.spacing

    Item {
        Layout.fillWidth: true
    }

    RowLayout {
        spacing: theme.spacing
        layoutDirection: root.cancelFirst ? Qt.RightToLeft : Qt.LeftToRight

        SettingsButton {
            id: acceptButton
            objectName: "okButton"
            text: qsTr("OK")
            onClicked: root.targetDialog.accept()
        }

        SettingsButton {
            id: cancelButton
            objectName: "cancelButton"
            text: qsTr("Cancel")
            onClicked: root.targetDialog.reject()
        }
    }
}
