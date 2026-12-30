// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Shapes

Item {
    id: root

    property string name: ""
    property color color: theme.text
    property real strokeWidth: 2
    readonly property var pathSource: lucidePaths
    readonly property string pathData: pathSource.paths[name] ?? ""

    LucidePaths {
        id: lucidePaths
    }

    implicitWidth: 16
    implicitHeight: 16

    Shape {
        id: shape
        width: 24
        height: 24
        x: (root.width - width * scale) / 2
        y: (root.height - height * scale) / 2
        scale: Math.min(root.width, root.height) / 24
        transformOrigin: Item.TopLeft
        visible: root.pathData.length > 0

        ShapePath {
            strokeColor: root.color
            strokeWidth: root.strokeWidth
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin

            PathSvg {
                path: root.pathData
            }
        }
    }
}
