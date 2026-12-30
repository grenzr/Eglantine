// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts

SettingsTextField {
    required property var metadata
    required property string field

    objectName: field + "Field"
    Layout.fillWidth: true
    text: metadata[field]
    onTextEdited: metadata[field] = text
}
