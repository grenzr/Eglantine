// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts

MetadataForm {
    id: root

    iconAction: qsTr("Remove Icon")
    iconActionVisible: true
    onIconActionClicked: dialog.clearIcon()
    pathName: "pathLabel"
    pathText: dialog.pathText
    onImplicitHeightChanged: dialog.fitHeight(implicitHeight)

    nameActions: IconButton {
        objectName: "localizedToggle"
        iconName: "languages"
        iconSize: 16
        checkable: true
        checked: root.localizedShown
        tooltipHost: root
        toolTip: dialog.localizedSet > 0
                 ? qsTr("Localized names (%1 set)").arg(dialog.localizedSet)
                 : qsTr("Localized names")
        onToggled: root.localizedShown = checked
    }

    localizedEditor: GridLayout {
        objectName: "localizedPanel"
        columns: 2
        columnSpacing: theme.contentPadding
        rowSpacing: theme.spacing

        Repeater {
            model: dialog.localized

            delegate: FormLabel {
                required property var modelData
                required property int index
                Layout.row: index
                Layout.column: 0
                text: modelData.label
            }
        }

        Repeater {
            model: dialog.localized

            delegate: SettingsTextField {
                required property var modelData
                required property int index
                objectName: "localized_" + modelData.tag
                Layout.row: index
                Layout.column: 1
                Layout.fillWidth: true
                text: modelData.text
                placeholderText: dialog.name.trim().length > 0 ? dialog.name.trim()
                                                               : qsTr("Same as Name")
                onTextEdited: dialog.setLocalized(index, text)
            }
        }
    }

    versionControls: [
        FormLabel {
            text: qsTr("Version")
        },

        MetadataField {
            metadata: dialog
            field: "version"
            placeholderText: qsTr("e.g. 1.2.0")
        }
    ]

    Text {
        Layout.fillWidth: true
        text: qsTr("Empty fields remove that metadata. The change is written in place; game data is untouched.")
        color: theme.disabledText
        font.pixelSize: theme.fontSize
        wrapMode: Text.WordWrap
    }

    DialogActions {
        targetDialog: dialog
        acceptName: "saveButton"
        acceptText: qsTr("Save")
    }
}
