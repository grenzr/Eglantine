// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts

MetadataForm {
    id: root

    iconAction: qsTr("Use Detected")
    iconActionVisible: dialog.detectedIcon
    iconActionEnabled: dialog.canReset
    onIconActionClicked: dialog.resetIcon()
    pathName: "pathsLabel"
    pathText: dialog.pathsText
    showDivider: true

    versionControls: [
        FormLabel {
            Layout.alignment: Qt.AlignLeft | Qt.AlignTop
            text: qsTr("Version")
        },

        ColumnLayout {
            Layout.fillWidth: true
            spacing: theme.controlSpacing

            SettingsRadioButton {
                objectName: "versionAuto"
                Layout.fillWidth: true
                text: dialog.versionAutoText
                checked: !dialog.versionManual
                onToggled: if (checked) dialog.versionManual = false
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: theme.spacing

                SettingsRadioButton {
                    objectName: "versionManual"
                    text: qsTr("Set manually:")
                    checked: dialog.versionManual
                    onToggled: {
                        if (checked) {
                            dialog.versionManual = true;
                            versionField.forceActiveFocus();
                        }
                    }
                }

                MetadataField {
                    id: versionField
                    metadata: dialog
                    field: "version"
                    enabled: dialog.versionManual
                    placeholderText: qsTr("e.g. 1.2.0")
                }
            }
        }
    ]

    DialogLabel {
        objectName: "spaceLabel"
        text: dialog.spaceText
    }

    SettingsCheckBox {
        objectName: "lowStorageCheck"
        Layout.fillWidth: true
        text: qsTr("Low storage: delete the original files as they are packed (cannot be undone)")
        checked: dialog.deleteSources
        onToggled: dialog.deleteSources = checked
    }

    DialogActions {
        targetDialog: dialog
        Layout.topMargin: theme.smallSpacing
        cancelFirst: true
        acceptName: "convertButton"
        acceptText: qsTr("Convert")
    }
}
