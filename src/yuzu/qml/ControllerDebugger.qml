// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Eglantine.Items

Rectangle {
    color: theme.window
    focus: true

    ControllerPreview {
        id: preview
        objectName: "controllerPreview"
        anchors.fill: parent
        Component.onCompleted: controllerDialog.attachPreview(preview)
    }
}
