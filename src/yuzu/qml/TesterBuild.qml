// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

Rectangle {
    id: root

    property bool logVisible: false

    implicitWidth: 560
    implicitHeight: content.implicitHeight + 36
    color: theme.window
    focus: true

    onImplicitHeightChanged: dialog.fitHeight(implicitHeight)

    Keys.onEscapePressed: dialog.reject()
    Keys.onReturnPressed: root.pressDefault()
    Keys.onEnterPressed: root.pressDefault()

    function pressDefault() {
        if (dialog.ready && dialog.startEnabled) {
            dialog.startBuilt();
        } else if (dialog.failed) {
            dialog.tryAgain();
        }
    }

    component MonospaceBox: Rectangle {
        id: box

        property alias text: area.text
        property alias area: area

        radius: theme.compactRadius
        color: theme.base
        border.width: 1
        border.color: theme.border

        C.ScrollView {
            anchors.fill: parent
            anchors.margins: 1

            C.TextArea {
                id: area
                readOnly: true
                selectByMouse: true
                wrapMode: TextEdit.NoWrap
                font.family: "monospace"
                font.pixelSize: theme.fontSize
                color: theme.text
                selectionColor: theme.highlight
                selectedTextColor: theme.highlightedText
                background: null
            }
        }
    }

    Connections {
        target: dialog

        function onLogAppended(text) {
            logBox.area.append(text);
        }

        function onLogReplaced(text) {
            logBox.text = text;
            logBox.area.cursorPosition = logBox.area.length;
        }
    }

    ColumnLayout {
        id: content

        anchors.fill: parent
        anchors.leftMargin: 20
        anchors.rightMargin: 20
        anchors.topMargin: 20
        anchors.bottomMargin: 16
        spacing: 10

        Text {
            objectName: "titleLabel"
            Layout.fillWidth: true
            text: dialog.titleText
            color: theme.text
            font.pixelSize: Math.round(theme.fontSize * 1.35)
            font.bold: true
            wrapMode: Text.WordWrap
        }

        TextEdit {
            id: subtitle
            objectName: "subtitleLabel"
            Layout.fillWidth: true
            visible: dialog.subtitle.length > 0
            text: dialog.subtitle
            readOnly: true
            selectByMouse: true
            color: theme.text
            selectionColor: theme.highlight
            selectedTextColor: theme.highlightedText
            font.pixelSize: theme.fontSize
            wrapMode: TextEdit.Wrap

            HoverHandler {
                id: subtitleHover
            }

            SettingsToolTip {
                host: root
                anchorItem: subtitle
                active: subtitleHover.hovered && dialog.subtitleToolTip.length > 0
                text: dialog.subtitleToolTip
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 2
            spacing: 8

            Repeater {
                model: dialog.stages

                delegate: RowLayout {
                    id: stage

                    required property var modelData
                    required property int index

                    spacing: 8

                    Text {
                        visible: stage.index !== 0
                        text: "›"
                        color: theme.disabledText
                        font.pixelSize: theme.fontSize
                    }

                    Text {
                        text: stage.modelData.state === "done" ? "✓ " + stage.modelData.text
                              : (stage.modelData.state === "failed" ? "✕ " + stage.modelData.text
                                                                     : stage.modelData.text)
                        font.pixelSize: theme.fontSize
                        font.bold: stage.modelData.state === "failed"
                                   || stage.modelData.state === "current"
                        color: stage.modelData.state === "done" ? theme.withAlpha(theme.text, 0.6)
                               : stage.modelData.state === "failed" ? theme.error
                               : stage.modelData.state === "current" ? theme.highlight
                               : theme.withAlpha(theme.text, 0.45)
                    }
                }
            }

            Item {
                Layout.fillWidth: true
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            visible: dialog.running
            spacing: 4

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                SettingsProgressBar {
                    objectName: "progressBar"
                    Layout.fillWidth: true
                    showText: false
                    indeterminate: dialog.progressMaximum === 0
                    value: dialog.progressMaximum > 0
                           ? dialog.progressValue / dialog.progressMaximum : 0
                }

                Text {
                    text: dialog.remainingText
                    color: theme.text
                    font.pixelSize: theme.fontSize
                }
            }

            Text {
                objectName: "stepLabel"
                Layout.fillWidth: true
                text: dialog.stepText
                color: theme.text
                font.pixelSize: theme.fontSize
                wrapMode: Text.WordWrap
            }
        }

        TextEdit {
            objectName: "messageLabel"
            Layout.fillWidth: true
            visible: !dialog.running || dialog.message.length > 0
            text: dialog.message
            readOnly: true
            selectByMouse: true
            color: theme.text
            selectionColor: theme.highlight
            selectedTextColor: theme.highlightedText
            font.pixelSize: theme.fontSize
            wrapMode: TextEdit.Wrap
        }

        MonospaceBox {
            objectName: "failureTail"
            Layout.fillWidth: true
            Layout.preferredHeight: Math.ceil(fontMetrics.lineSpacing * 10) + 12
            visible: dialog.failed && dialog.failureTail.length > 0
            text: dialog.failureTail
        }

        FontMetrics {
            id: fontMetrics
            font.family: "monospace"
            font.pixelSize: theme.fontSize
        }

        ColumnLayout {
            Layout.fillWidth: true
            visible: dialog.consentVisible
            spacing: 6

            Text {
                objectName: "consentText"
                Layout.fillWidth: true
                text: dialog.consentText
                color: theme.text
                font.pixelSize: theme.fontSize
                wrapMode: Text.WordWrap
            }

            MonospaceBox {
                Layout.fillWidth: true
                Layout.preferredHeight: 90
                text: dialog.consentItems
            }

            MonospaceBox {
                Layout.fillWidth: true
                Layout.preferredHeight: 60
                visible: dialog.consentCommand.length > 0
                text: dialog.consentCommand
            }
        }

        C.ToolButton {
            id: toggleLog
            objectName: "detailsToggle"
            Layout.alignment: Qt.AlignLeft
            checkable: true
            checked: root.logVisible
            onToggled: root.logVisible = checked
            contentItem: Text {
                text: (toggleLog.checked ? "▾ " : "▸ ") + qsTr("Details")
                color: theme.text
                font.pixelSize: theme.fontSize
                verticalAlignment: Text.AlignVCenter
            }
            background: Rectangle {
                radius: theme.smallRadius
                color: toggleLog.hovered ? theme.alternateBase : "transparent"
            }
        }

        MonospaceBox {
            id: logBox
            objectName: "logBox"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 260
            Layout.preferredHeight: 260
            visible: root.logVisible
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            SettingsCheckBox {
                objectName: "autoLaunchCheck"
                visible: dialog.running
                text: qsTr("Automatically launch the build when done")
                checked: dialog.autoLaunch
                onToggled: dialog.autoLaunch = checked
            }

            SettingsButton {
                visible: dialog.failed
                text: qsTr("Copy Log")
                onClicked: dialog.copyLog()
            }

            SettingsButton {
                visible: dialog.failed
                text: qsTr("Open Log Folder")
                onClicked: dialog.openLogs()
            }

            Item {
                Layout.fillWidth: true
            }

            SettingsButton {
                visible: dialog.consentVisible && dialog.consentCommand.length > 0
                text: qsTr("Copy")
                onClicked: dialog.copyCommand()
            }

            SettingsButton {
                objectName: "declineButton"
                visible: dialog.consentVisible && dialog.declineLabel.length > 0
                text: dialog.declineLabel
                onClicked: dialog.respond(false)
            }

            SettingsButton {
                objectName: "acceptButton"
                visible: dialog.consentVisible && dialog.acceptLabel.length > 0
                text: dialog.acceptLabel
                onClicked: dialog.respond(true)
            }

            SettingsButton {
                objectName: "retryButton"
                visible: dialog.failed
                text: qsTr("Try Again")
                onClicked: dialog.tryAgain()
            }

            SettingsButton {
                id: startButton
                objectName: "launchButton"
                visible: dialog.ready
                enabled: dialog.startEnabled
                text: qsTr("Launch")
                onClicked: dialog.startBuilt()
                onVisibleChanged: if (visible) forceActiveFocus()
            }

            SettingsButton {
                objectName: "cancelButton"
                enabled: dialog.cancelEnabled
                text: dialog.running ? qsTr("Cancel") : qsTr("Close")
                onClicked: dialog.reject()
            }
        }
    }
}
