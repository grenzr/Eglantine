// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts

RowLayout {
    id: root

    property Item tooltipHost: null
    property string extraText: ""
    property bool extraVisible: false
    property bool extraEnabled: true

    signal extraClicked()

    spacing: 16

    IconDropZone {
        objectName: "iconDropZone"
        Layout.alignment: Qt.AlignTop
        Layout.preferredWidth: 128
        Layout.preferredHeight: 128
        hasIcon: dialog.hasIcon
        source: "image://nupicon/icon?r=" + dialog.iconRevision
        tooltipHost: root.tooltipHost
        resolveDrop: function(urls) { return dialog.droppedImage(urls); }
        onClicked: dialog.chooseIcon()
        onFileDropped: function(path) { dialog.setIconFromFile(path); }
    }

    ColumnLayout {
        Layout.fillWidth: true
        Layout.alignment: Qt.AlignTop
        spacing: 6

        SettingsButton {
            objectName: "chooseIconButton"
            Layout.fillWidth: true
            text: qsTr("Choose Icon...")
            onClicked: dialog.chooseIcon()
        }

        SettingsButton {
            objectName: "findIconButton"
            Layout.fillWidth: true
            text: dialog.searching ? qsTr("Searching...") : qsTr("Find Icon Online...")
            enabled: !dialog.searching
            onClicked: dialog.findIcon()
        }

        SettingsButton {
            objectName: "extraIconButton"
            Layout.fillWidth: true
            visible: root.extraVisible
            enabled: root.extraEnabled
            text: root.extraText
            onClicked: root.extraClicked()
        }

        Text {
            objectName: "iconHint"
            Layout.fillWidth: true
            text: dialog.iconHint
            color: theme.disabledText
            font.pixelSize: theme.fontSize
            wrapMode: Text.WordWrap
        }
    }
}
