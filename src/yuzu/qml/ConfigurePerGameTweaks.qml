// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts

SettingsPage {
    id: pageRoot

    spacing: theme.contentPadding

    SettingsCard {
        visible: page.hasRecommended
        title: qsTr("Recommended Settings")
        spacing: theme.spacing

        Text {
            width: parent.width
            text: page.recommendedIntro
            color: theme.text
            font.pixelSize: theme.fontSize
            wrapMode: Text.WordWrap
        }

        Rectangle {
            width: parent.width
            height: recommendationGrid.implicitHeight + 2 * theme.spacing
            radius: theme.compactRadius
            color: theme.base
            border.width: 1
            border.color: theme.border

            RecommendedSettingsTable {
                id: recommendationGrid
                objectName: "recommendationGrid"
                x: theme.contentPadding
                y: theme.spacing
                width: parent.width - 2 * x
                enabled: !page.running
                entries: page.recommendations
                tooltipHost: pageRoot
                onRowToggled: (index, checked) => page.setRecommendationChecked(index, checked)
            }
        }

        Text {
            objectName: "recommendedStatus"
            width: parent.width
            visible: page.statusText.length > 0
            text: page.statusText
            color: theme.text
            font.pixelSize: theme.fontSize
            wrapMode: Text.WordWrap
        }

        Item {
            width: parent.width
            height: 30

            Row {
                spacing: theme.spacing

                SettingsButton {
                    objectName: "selectAllButton"
                    text: qsTr("Select All")
                    enabled: !page.running && page.hasChanges
                    onClicked: page.setAllChecked(true)
                }

                SettingsButton {
                    objectName: "selectNoneButton"
                    text: qsTr("Select None")
                    enabled: !page.running && page.hasChanges
                    onClicked: page.setAllChecked(false)
                }
            }

            SettingsButton {
                objectName: "applySelectedButton"
                anchors.right: parent.right
                text: qsTr("Apply Selected")
                enabled: !page.running && page.hasChanges && page.anySelected
                onClicked: page.applySelected()
            }
        }
    }

    SettingsCard {
        visible: page.hasTweaks
        title: qsTr("Game Tweaks")

        Text {
            width: parent.width
            text: qsTr("Options that only affect this game.")
            color: theme.text
            font.pixelSize: theme.fontSize
            wrapMode: Text.WordWrap
        }

        SettingsRows { model: page.tweakRows }
    }

    Item {
        width: 1
        height: 12
    }
}
