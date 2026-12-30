// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts

GridLayout {
    id: root

    property QtObject model: null
    property Item tooltipHost: null
    property var entries: model ? model.rows : []
    signal rowToggled(int index, bool checked)

    columns: 4
    columnSpacing: 16
    rowSpacing: theme.controlSpacing

    Text {
        Layout.fillWidth: true
        text: qsTr("Setting")
        color: theme.text
        font.pixelSize: theme.fontSize
        font.bold: true
    }

    Text {
        text: qsTr("Current")
        color: theme.text
        font.pixelSize: theme.fontSize
        font.bold: true
    }

    Item {
        implicitWidth: 1
    }

    Text {
        text: qsTr("Recommended")
        color: theme.text
        font.pixelSize: theme.fontSize
        font.bold: true
    }

    Rectangle {
        Layout.columnSpan: 4
        Layout.fillWidth: true
        implicitHeight: 1
        color: theme.mid
    }

    Repeater {
        model: root.entries

        delegate: SettingsCheckBox {
            required property var modelData
            required property int index
            objectName: "recommendedCheck" + index
            Layout.row: index + 2
            Layout.column: 0
            Layout.fillWidth: true
            text: modelData.label
            checked: modelData.checked
            enabled: !modelData.alreadySet
            toolTip: modelData.toolTip ?? (modelData.alreadySet ? qsTr("Already using the recommended value.") : "")
            tooltipHost: root.tooltipHost
            onToggled: {
                if (root.model)
                    root.model.setChecked(index, checked);
                else
                    root.rowToggled(index, checked);
            }
        }
    }

    Repeater {
        model: root.entries

        delegate: Text {
            required property var modelData
            required property int index
            Layout.row: index + 2
            Layout.column: 1
            text: modelData.current
            color: modelData.alreadySet ? theme.disabledText : theme.text
            font.pixelSize: theme.fontSize
        }
    }

    Repeater {
        model: root.entries

        delegate: Text {
            required property var modelData
            required property int index
            Layout.row: index + 2
            Layout.column: 2
            text: "\u2192"
            color: root.rowActive(index, modelData) ? theme.text : theme.disabledText
            font.pixelSize: theme.fontSize
        }
    }

    Repeater {
        model: root.entries

        delegate: Text {
            required property var modelData
            required property int index
            Layout.row: index + 2
            Layout.column: 3
            text: modelData.recommended
            color: root.rowActive(index, modelData) ? theme.text : theme.disabledText
            font.pixelSize: theme.fontSize
            font.bold: !modelData.alreadySet
        }
    }

    property int selectionRevision: 0

    Connections {
        target: root.model
        function onSelectionChanged() {
            ++root.selectionRevision;
        }
    }

    function rowActive(index, row) {
        selectionRevision;
        return root.model ? root.model.isActive(index) : !row.alreadySet && row.checked;
    }
}
