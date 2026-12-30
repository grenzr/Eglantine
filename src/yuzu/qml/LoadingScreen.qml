// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts

Rectangle {
    id: root

    readonly property color dimText: theme.withAlpha(theme.windowText, 0.65)
    readonly property color trackColor: Qt.rgba(
        theme.window.r + (theme.windowText.r - theme.window.r) * 0.14,
        theme.window.g + (theme.windowText.g - theme.window.g) * 0.14,
        theme.window.b + (theme.windowText.b - theme.window.b) * 0.14, 1)

    implicitWidth: 640
    implicitHeight: 480
    color: theme.window

    Item {
        id: content
        objectName: "loadingContent"
        anchors.fill: parent
        opacity: loading.contentOpacity

        Image {
            objectName: "heroBackdrop"
            anchors.fill: parent
            visible: loading.hasHero
            source: loading.hasHero ? "image://loading/hero?r=" + loading.imageRevision : ""
            fillMode: Image.PreserveAspectCrop
            cache: false
            smooth: true
            asynchronous: false
        }

        Rectangle {
            anchors.fill: parent
            visible: loading.hasHero
            color: theme.withAlpha(theme.window, 150 / 255)
        }

        Rectangle {
            visible: loading.hasHero
            x: 0
            y: parent.height * 0.6
            width: parent.width
            height: parent.height * 0.4
            gradient: Gradient {
                GradientStop {
                    position: 0
                    color: theme.withAlpha(theme.window, 0)
                }
                GradientStop {
                    position: 1
                    color: theme.window
                }
            }
        }

        Image {
            objectName: "logo"
            x: 30
            y: 30
            visible: loading.hasLogo
            source: loading.hasLogo ? "image://loading/logo?r=" + loading.imageRevision : ""
            cache: false
        }

        Image {
            objectName: "banner"
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.margins: 30
            visible: loading.hasBanner
            source: loading.hasBanner ? "image://loading/banner?r=" + loading.bannerRevision : ""
            cache: false
        }

        ColumnLayout {
            anchors.centerIn: parent
            width: Math.max(0, parent.width - 60)
            spacing: 0

            Image {
                objectName: "gameIcon"
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredWidth: 128
                Layout.preferredHeight: 128
                Layout.bottomMargin: 20
                visible: loading.hasIcon
                source: loading.hasIcon ? "image://loading/icon?r=" + loading.imageRevision : ""
                fillMode: Image.PreserveAspectFit
                cache: false
                smooth: true
            }

            Text {
                objectName: "gameTitle"
                Layout.fillWidth: true
                Layout.bottomMargin: 28
                visible: loading.titleText.length > 0
                text: loading.titleText
                color: theme.windowText
                font.pixelSize: Math.round(theme.fontSize * 1.8)
                font.bold: true
                wrapMode: Text.WordWrap
                horizontalAlignment: Text.AlignHCenter
            }

            Text {
                objectName: "stageLabel"
                Layout.alignment: Qt.AlignHCenter
                Layout.bottomMargin: 12
                Layout.minimumHeight: stageMetrics.height
                text: loading.stageText
                color: root.dimText
                font.pixelSize: Math.round(theme.fontSize * 1.15)
                horizontalAlignment: Text.AlignHCenter

                FontMetrics {
                    id: stageMetrics
                    font.pixelSize: Math.round(theme.fontSize * 1.15)
                }
            }

            Rectangle {
                id: track
                objectName: "loadingProgress"
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredWidth: 420
                Layout.preferredHeight: 6
                Layout.bottomMargin: 10
                radius: height / 2
                color: root.trackColor
                clip: true

                property real phase: 0

                NumberAnimation on phase {
                    running: loading.busy && root.visible
                    from: 0
                    to: 1
                    duration: 1400
                    loops: Animation.Infinite
                }

                Rectangle {
                    readonly property real segment: track.width * 0.3
                    visible: loading.busy || loading.progress > 0
                    x: loading.busy ? -segment + (track.width + segment) * track.phase : 0
                    width: loading.busy ? segment
                                        : Math.max(track.height, track.width * loading.progress)
                    height: track.height
                    radius: track.radius
                    color: theme.highlight
                }
            }

            Text {
                objectName: "detailLabel"
                Layout.alignment: Qt.AlignHCenter
                Layout.minimumWidth: 420
                Layout.minimumHeight: detailMetrics.height
                text: loading.detailText
                color: root.dimText
                font.pixelSize: theme.fontSize
                horizontalAlignment: Text.AlignHCenter

                FontMetrics {
                    id: detailMetrics
                    font.pixelSize: theme.fontSize
                }
            }
        }
    }
}
