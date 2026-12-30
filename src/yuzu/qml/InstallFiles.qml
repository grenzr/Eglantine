// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

Rectangle {
    id: root

    property real longestName: 0

    implicitWidth: Math.max(420, Math.min(900, longestName * 1.1 + 60))
    implicitHeight: 360
    color: theme.window
    focus: true

    Keys.onEscapePressed: dialog.reject()

    TextMetrics {
        id: metrics
        font.pixelSize: theme.fontSize
    }

    Component.onCompleted: {
        let widest = 0;
        for (const entry of dialog.files) {
            metrics.text = entry.name;
            widest = Math.max(widest, metrics.advanceWidth);
        }
        longestName = widest;
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: theme.contentPadding
        spacing: theme.spacing

        DialogLabel {
            text: qsTr("Please confirm these are the files you wish to install.")
        }

        DialogLabel {
            text: qsTr("Installing an Update or DLC will overwrite the previously installed one.")
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            radius: theme.controlRadius
            color: theme.base
            border.width: 1
            border.color: theme.border

            ListView {
                id: fileList
                objectName: "fileList"
                anchors.fill: parent
                anchors.margins: 6
                clip: true
                model: dialog.files
                spacing: 2
                boundsBehavior: Flickable.StopAtBounds
                C.ScrollBar.vertical: C.ScrollBar {}

                delegate: SettingsCheckBox {
                    required property var modelData
                    required property int index
                    width: fileList.width
                    height: 26
                    text: modelData.name
                    toolTip: modelData.path
                    tooltipHost: root
                    checked: modelData.checked
                    onToggled: dialog.setChecked(index, checked)
                }
            }
        }

        DialogActions {
            targetDialog: dialog
            acceptName: "installButton"
            acceptText: qsTr("Install")
            cancelFirst: true
        }
    }
}
