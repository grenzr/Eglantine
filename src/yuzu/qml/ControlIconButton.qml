// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick

Item {
    id: root

    property string icon: "plus"
    property string toolTip: ""
    property bool accent: false
    property bool danger: false
    property bool transparent: false
    property var iconColor: ""
    property real buttonSize: 28
    property int iconSize: 15
    signal clicked()
    signal menuRequested(real globalX, real globalY)

    readonly property string lucideName: {
        if (icon === "close") return "x";
        if (icon === "settings") return "sliders-horizontal";
        if (icon === "reset") return "rotate-ccw";
        if (icon === "vibration") return "vibrate";
        if (icon === "gyro") return "rotate-3d";
        if (icon === "dots") return "ellipsis";
        if (icon === "chevron") return "chevron-right";
        return icon;
    }

    implicitWidth: buttonSize
    implicitHeight: buttonSize
    opacity: enabled ? 1 : 0.45

    Rectangle {
        anchors.fill: parent
        radius: theme.compactRadius
        color: root.transparent ? "transparent"
                                : (mouse.pressed ? theme.mid
                                                 : (mouse.containsMouse ? theme.midlight
                                                                        : (root.accent ? theme.highlight : theme.dark)))
        border.width: root.transparent ? 0 : 1
        border.color: activeFocus ? theme.highlight
                                  : (mouse.containsMouse ? theme.borderLight : theme.border)
    }

    LucideIcon {
        anchors.centerIn: parent
        width: root.iconSize
        height: root.iconSize
        name: root.lucideName
        color: (root.iconColor && String(root.iconColor).length > 0) ? root.iconColor
                                      : (root.accent ? theme.highlightedText
                                                     : (root.danger && mouse.containsMouse ? theme.error
                                                        : (mouse.containsMouse ? theme.text : theme.muted)))
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        enabled: root.enabled
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onClicked: function(ev) {
            if (ev.button === Qt.RightButton) {
                const p = mapToGlobal(ev.x, ev.y);
                root.menuRequested(p.x, p.y);
            } else {
                root.clicked();
            }
        }
    }

    HoverHandler { id: hover }
    SettingsToolTip {
        host: root.parent
        anchorItem: root
        active: hover.hovered && root.toolTip.length > 0
        text: root.toolTip
    }
}
