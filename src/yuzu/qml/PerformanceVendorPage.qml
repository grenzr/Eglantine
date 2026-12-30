// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts

Item {
    id: root

    property var vendorPage
    property string openSwitchesToolTip: ""
    signal openSwitchesRequested()

    width: parent ? parent.width : implicitWidth
    implicitHeight: contentColumn.implicitHeight
    height: visible ? implicitHeight : 0

    Column {
        id: contentColumn
        width: parent.width
        spacing: 8

        Item {
            visible: root.vendorPage && root.vendorPage.warning.length > 0
            width: parent.width
            height: visible ? warningText.implicitHeight + 6 : 0

            Text {
                id: warningText
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                text: root.vendorPage ? root.vendorPage.warning : ""
                color: theme.warning
                font.pixelSize: theme.fontSize
                wrapMode: Text.WordWrap
            }

            HoverHandler {
                id: warningHover
            }

            SettingsToolTip {
                host: root
                anchorItem: warningText
                active: warningHover.hovered
                text: root.vendorPage ? root.vendorPage.warningDetail : ""
            }
        }

        SettingsCard {
            id: optionsCard
            spacing: 4

            RowLayout {
                width: parent.width
                spacing: 12
                Text {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    text: qsTr("Launch argument")
                    color: theme.text
                    font.pixelSize: theme.fontSize
                    font.bold: true
                }
                Text {
                    Layout.preferredWidth: 180
                    text: qsTr("Status")
                    color: theme.text
                    font.pixelSize: theme.fontSize
                    font.bold: true
                }
            }

            Rectangle {
                width: parent.width
                height: 1
                color: theme.mid
            }

            Repeater {
                model: root.vendorPage ? root.vendorPage.features : []
                delegate: PerformanceFeatureRow {
                    required property var modelData
                    required property int index
                    width: parent.width
                    feature: modelData
                    onFeatureToggled: function(checked) {
                        root.vendorPage.setFeatureEnabled(index, checked);
                    }
                }
            }
        }

        RowLayout {
            width: parent.width
            spacing: 8

            SettingsButton {
                id: recommendedButton
                text: qsTr("Select Recommended")
                onClicked: root.vendorPage.selectRecommended()
                HoverHandler {
                    id: recommendedHover
                }
                SettingsToolTip {
                    host: root
                    anchorItem: recommendedButton
                    active: recommendedHover.hovered
                    text: qsTr("Ticks every recommended flag that works with this configuration.")
                }
            }

            SettingsButton {
                id: noneButton
                text: qsTr("Select None")
                onClicked: root.vendorPage.selectNone()
                HoverHandler {
                    id: noneHover
                }
                SettingsToolTip {
                    host: root
                    anchorItem: noneButton
                    active: noneHover.hovered
                    text: qsTr("Unticks every flag on this page.")
                }
            }

            Item {
                Layout.fillWidth: true
            }

            SettingsButton {
                id: openSwitchesButton
                objectName: "openNx2SwitchesButton"
                text: qsTr("Open nx2_switches.txt")
                onClicked: root.openSwitchesRequested()
                HoverHandler {
                    id: openHover
                }
                SettingsToolTip {
                    host: root
                    anchorItem: openSwitchesButton
                    active: openHover.hovered
                    text: root.openSwitchesToolTip
                }
            }
        }

        Text {
            id: footerText
            width: parent.width
            text: qsTr("Hover a flag for details. Saved with OK or Apply; Eglantine offers to restart when a change needs it.")
            color: theme.disabledText
            font.pixelSize: theme.fontSize
            wrapMode: Text.WordWrap

            HoverHandler {
                id: footerHover
            }

            SettingsToolTip {
                host: root
                anchorItem: footerText
                active: footerHover.hovered
                text: root.vendorPage ? root.vendorPage.footerToolTip : ""
            }
        }
    }
}
