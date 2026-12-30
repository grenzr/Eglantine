// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls.Basic as C
import QtQuick.Layouts

Rectangle {
    id: root

    color: theme.window

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 16
        spacing: 12

        C.ScrollView {
            id: scroll

            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            clip: true
            C.ScrollBar.horizontal.policy: C.ScrollBar.AlwaysOff

            ColumnLayout {
                width: scroll.availableWidth
                spacing: 10

                Text {
                    objectName: "crashReportHeading"
                    Layout.fillWidth: true
                    text: crashReport.heading
                    color: theme.text
                    font.pixelSize: theme.fontSize + 6
                    font.bold: true
                    wrapMode: Text.Wrap
                }

                Text {
                    Layout.fillWidth: true
                    visible: crashReport.game.length > 0
                    text: qsTr("Game: %1").arg(crashReport.game)
                    color: theme.text
                    font.pixelSize: theme.fontSize
                    wrapMode: Text.Wrap
                }

                Text {
                    Layout.fillWidth: true
                    text: crashReport.summary
                    color: theme.text
                    font.pixelSize: theme.fontSize
                    wrapMode: Text.Wrap
                }

                Text {
                    Layout.fillWidth: true
                    text: crashReport.manual ? qsTr("What went wrong?")
                                             : qsTr("What were you doing? (optional)")
                    color: theme.text
                    font.pixelSize: theme.fontSize
                    font.bold: true
                }

                C.TextArea {
                    id: descriptionArea
                    objectName: "crashReportDescription"
                    Layout.fillWidth: true
                    Layout.preferredHeight: 96
                    visible: true
                    enabled: !crashReport.busy && !crashReport.sent
                    readOnly: crashReport.busy || crashReport.sent
                    placeholderText: crashReport.manual
                                     ? qsTr("Describe what you saw, for example where and when the visual problem happens...")
                                     : qsTr("Optionally describe what the game was doing when the problem happened...")
                    text: crashReport.description
                    selectByMouse: true
                    wrapMode: TextEdit.Wrap
                    color: theme.text
                    placeholderTextColor: theme.placeholderText
                    selectionColor: theme.highlight
                    selectedTextColor: theme.highlightedText
                    font.pixelSize: theme.fontSize
                    background: Rectangle {
                        color: theme.base
                        radius: theme.controlRadius
                        border.width: 1
                        border.color: descriptionArea.activeFocus ? theme.highlight : theme.mid
                    }
                    onTextChanged: {
                        if (text !== crashReport.description) {
                            crashReport.description = text
                        }
                    }
                }

                Text {
                    Layout.fillWidth: true
                    text: qsTr("Free text is optional and is not redacted. It can identify you, so do not include names, file paths, accounts or other private details.")
                    color: theme.disabledText
                    font.pixelSize: Math.max(10, theme.fontSize - 1)
                    wrapMode: Text.Wrap
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    visible: crashReport.captureStatus.length > 0

                    C.BusyIndicator {
                        Layout.preferredWidth: 18
                        Layout.preferredHeight: 18
                        running: crashReport.capturing
                        visible: crashReport.capturing
                    }

                    Text {
                        objectName: "crashReportCaptureStatus"
                        Layout.fillWidth: true
                        text: crashReport.captureStatus
                        color: theme.text
                        font.pixelSize: theme.fontSize
                        wrapMode: Text.Wrap
                    }
                }

                Text {
                    Layout.fillWidth: true
                    visible: crashReport.attachmentCount > 0
                    text: qsTr("Frame images (choose which ones to attach)")
                    color: theme.text
                    font.pixelSize: theme.fontSize
                    font.bold: true
                }

                Repeater {
                    model: crashReport.attachments

                    delegate: Rectangle {
                        id: attachmentRow
                        required property var modelData
                        required property int index

                        Layout.fillWidth: true
                        implicitHeight: 104
                        radius: theme.controlRadius
                        color: theme.base
                        border.width: 1
                        border.color: theme.mid

                        RowLayout {
                            anchors.fill: parent
                            anchors.margins: 8
                            spacing: 10

                            Rectangle {
                                Layout.preferredWidth: 160
                                Layout.preferredHeight: 88
                                radius: theme.compactRadius
                                color: theme.window
                                clip: true

                                Image {
                                    anchors.fill: parent
                                    anchors.margins: 2
                                    source: "image://crashreport/" + attachmentRow.modelData.imageId
                                    sourceSize.width: 180
                                    sourceSize.height: 100
                                    fillMode: Image.PreserveAspectFit
                                    asynchronous: true
                                    cache: false
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 4

                                Text {
                                    Layout.fillWidth: true
                                    text: attachmentRow.modelData.kind
                                    color: theme.text
                                    font.pixelSize: theme.fontSize
                                    font.bold: true
                                    elide: Text.ElideRight
                                }

                                Text {
                                    Layout.fillWidth: true
                                    text: attachmentRow.modelData.name + " · " + attachmentRow.modelData.size
                                    color: theme.disabledText
                                    font.pixelSize: Math.max(10, theme.fontSize - 1)
                                    elide: Text.ElideRight
                                }

                                SettingsCheckBox {
                                    Layout.fillWidth: true
                                    text: qsTr("Include this image")
                                    toolTip: qsTr("Frame images can show game content, names or other private details. Uncheck to leave this image out.")
                                    tooltipHost: root
                                    enabled: !crashReport.busy && !crashReport.sent
                                    checked: attachmentRow.modelData.included
                                    onToggled: crashReport.setAttachmentIncluded(attachmentRow.index, checked)
                                }
                            }
                        }
                    }
                }

                SettingsCheckBox {
                    objectName: "crashReportIncludeLog"
                    Layout.fillWidth: true
                    visible: crashReport.hasLog
                    text: crashReport.logSummary
                    toolTip: qsTr("Includes the last 256 KiB of eglantine_log.txt. Home folders, user name and IP addresses are redacted; review it with Show report details before sending.")
                    tooltipHost: root
                    enabled: !crashReport.busy && !crashReport.sent
                    checked: crashReport.includeLog
                    onToggled: crashReport.includeLog = checked
                }

                C.TextArea {
                    objectName: "crashReportDetails"
                    Layout.fillWidth: true
                    Layout.preferredHeight: crashReport.detailsVisible ? 260 : 0
                    visible: crashReport.detailsVisible
                    readOnly: true
                    selectByMouse: true
                    text: crashReport.details
                    wrapMode: TextEdit.NoWrap
                    color: theme.text
                    selectionColor: theme.highlight
                    selectedTextColor: theme.highlightedText
                    font.family: "monospace"
                    font.pixelSize: Math.max(10, theme.fontSize - 1)
                    background: Rectangle {
                        color: theme.base
                        radius: theme.controlRadius
                        border.width: 1
                        border.color: theme.mid
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            visible: crashReport.hasStatus

            C.BusyIndicator {
                Layout.preferredWidth: 18
                Layout.preferredHeight: 18
                running: crashReport.busy
                visible: crashReport.busy
            }

            Text {
                objectName: "crashReportStatus"
                Layout.fillWidth: true
                text: crashReport.status
                color: theme.text
                font.pixelSize: theme.fontSize
                wrapMode: Text.Wrap
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            SettingsButton {
                objectName: "crashReportDetailsButton"
                text: crashReport.detailsVisible ? qsTr("Hide report details")
                                                 : qsTr("Show report details")
                enabled: !crashReport.busy
                onClicked: crashReport.toggleDetails()
            }

            SettingsButton {
                objectName: "crashReportPrivacyButton"
                text: qsTr("Privacy")
                enabled: !crashReport.busy
                onClicked: crashReport.openPrivacy()
            }

            Item {
                Layout.fillWidth: true
            }

            SettingsButton {
                id: declineButton
                objectName: "crashReportDeclineButton"
                visible: !crashReport.sent
                text: crashReport.manual ? qsTr("Cancel") : qsTr("Don't send")
                enabled: !crashReport.busy
                onClicked: crashReport.decline()
            }

            SettingsButton {
                objectName: "crashReportSendButton"
                visible: !crashReport.sent
                text: crashReport.sendLabel
                enabled: !crashReport.busy && !crashReport.capturing
                onClicked: crashReport.send()
            }

            SettingsButton {
                objectName: "crashReportCloseButton"
                visible: crashReport.sent
                text: qsTr("Close")
                enabled: !crashReport.busy
                onClicked: crashReport.finish()
            }
        }
    }

    Component.onCompleted: {
        if (crashReport.manual && !crashReport.sent) {
            descriptionArea.forceActiveFocus()
        } else {
            declineButton.forceActiveFocus()
        }
    }
}
