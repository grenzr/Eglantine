// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

Rectangle {
    id: root

    ControllerCatalog {
        id: catalog
    }

    component BindingRow: Rectangle {
        required property var modelData
        required property bool pointerInside
        property bool conflict: root.controllerRowConflict(modelData)
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        implicitHeight: 28
        radius: theme.compactRadius
        color: root.hoveredId === modelData.actionId || pointerInside
               ? (conflict ? theme.withAlpha(theme.error, 0.22) : theme.midlight)
               : (root.listeningId === modelData.actionId ? theme.button
                  : (conflict ? theme.withAlpha(theme.error, 0.12) : "transparent"))
        border.width: root.selectedId === modelData.actionId || conflict ? 1 : 0
        border.color: conflict ? theme.error : theme.highlight
    }

    component BindingKey: Rectangle {
        id: keyRoot
        property string text: ""
        property bool conflict: false
        property bool truncated: keyText.truncated

        Layout.preferredHeight: 20
        Layout.maximumWidth: 96
        Layout.preferredWidth: Math.min(96, keyText.implicitWidth + 14)
        implicitHeight: 20
        implicitWidth: Math.min(96, keyText.implicitWidth + 14)
        radius: theme.smallRadius
        color: conflict ? theme.withAlpha(theme.error, 0.16) : theme.button
        border.width: 1
        border.color: conflict ? theme.error : theme.borderLight

        Text {
            id: keyText
            anchors.verticalCenter: parent.verticalCenter
            anchors.left: parent.left
            anchors.leftMargin: 6
            width: Math.min(implicitWidth, Math.max(0, parent.width - 12))
            text: keyRoot.text
            color: keyRoot.conflict ? theme.error : theme.buttonText
            font.pixelSize: Math.max(9, theme.fontSize - 1)
            font.bold: true
            elide: Text.ElideRight
        }
    }

    component BindingListLabel: Text {
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        color: theme.text
        font.pixelSize: theme.fontSize
        font.bold: true
        elide: Text.ElideRight
    }

    component BindingToolTip: SettingsToolTip {
        id: tipRoot
        property Item rowItem: null
        property Item labelItem: null
        property Item keyItem: null
        property bool hovered: false
        property real hoverX: 0

        host: root
        anchorItem: rowItem
        active: hovered && ((labelItem && labelItem.truncated)
                            || (keyItem && keyItem.visible && keyItem.truncated))
        text: {
            if (!active) return "";
            if (keyItem && keyItem.visible && keyItem.truncated
                && hoverX >= keyItem.mapToItem(rowItem, 0, 0).x) {
                return keyItem.text;
            }
            if (labelItem && labelItem.truncated) return labelItem.text;
            if (keyItem && keyItem.truncated) return keyItem.text;
            return "";
        }
    }

    property var player: null
    property var page: null
    property bool remapMode: false
    property string listeningId: ""
    property string selectedId: ""
    property string hoveredId: ""
    property var buttonRows: []
    property var analogRows: []
    property var motionRows: []
    property var hotkeyRows: []
    property int hotkeyRevision: 0

    signal remapRequested(int kind, int id, int secondary, string actionId, string label)
    signal remapToggleRequested()
    signal resetAllRequested()
    signal clearAllRequested()
    signal hotkeyRemapRequested(int groupIndex, int actionIndex, string actionId, string label)
    signal hotkeyResetRequested(int groupIndex, int actionIndex)
    signal hotkeyClearRequested(int groupIndex, int actionIndex)
    signal hoverControl(string id)
    signal selectControl(string id)
    signal toast(string message, bool error)

    radius: theme.controlRadius
    color: theme.alternateBase
    border.width: 1
    border.color: theme.border

    function nativeButtonFor(action) {
        return player ? catalog.nativeButton(player.modelId, action) : -1;
    }

    function placeholderText(text) {
        return !text || text === qsTr("[not set]") || text === qsTr("[waiting]")
            || text === qsTr("[invalid]") || text === qsTr("[unknown]");
    }

    function hotkeyNameCounts() {
        const counts = {};
        for (const row of hotkeyRows) {
            const key = (row.actionObject.hotkey ?? "").trim();
            if (key.length) counts[key] = (counts[key] ?? 0) + 1;
        }
        return counts;
    }

    function controllerTextCounts() {
        const counts = {};
        const rows = [].concat(buttonRows, analogRows, motionRows);
        for (const row of rows) {
            const text = (row.text ?? "").trim();
            if (!placeholderText(text)) counts[text] = (counts[text] ?? 0) + 1;
        }
        return counts;
    }

    function controllerRowConflict(row) {
        if (!row) return false;
        if (row.kind === 1) {
            if ((player?.buttonConflicts ?? [])[row.id]) return true;
        } else if (row.kind === 2) {
            const dirs = (player?.analogData ?? [])[row.id]?.directionConflicts ?? [];
            if (dirs[row.secondary]) return true;
        } else if (row.kind === 3) {
            if ((player?.analogData ?? [])[row.id]?.modifierConflict) return true;
        }
        const text = (row.text ?? "").trim();
        if (!placeholderText(text) && (hotkeyNameCounts()[text] ?? 0) > 0) {
            return true;
        }
        return false;
    }

    function hotkeyRowConflict(row) {
        if (!row) return false;
        const key = (row.actionObject.hotkey ?? "").trim();
        if (!key.length) return false;
        if ((hotkeyNameCounts()[key] ?? 0) > 1) return true;
        return (controllerTextCounts()[key] ?? 0) > 0;
    }

    function refreshRows() {
        if (!player) {
            buttonRows = [];
            analogRows = [];
            motionRows = [];
            return;
        }
        const model = catalog.models[player.modelId] ?? catalog.models.pro;
        const rows = [];
        for (const action of model.actions ?? []) {
            const nativeIdx = nativeButtonFor(action);
            const label = catalog.actionLabel(player.modelId, action);
            if (nativeIdx < 0) {
                rows.push({
                    kind: 0, id: -1, secondary: -1, actionId: action, label: label,
                    text: qsTr("Not remappable"), isDefault: true, enabled: false
                });
                continue;
            }
            const text = (player.buttonTexts ?? [])[nativeIdx] ?? "";
            const enabled = (player.buttonEnabled ?? [])[nativeIdx] ?? true;
            rows.push({
                kind: 1, id: nativeIdx, secondary: -1, actionId: action, label: label,
                text: text, isDefault: player.isDefaultButton(nativeIdx), enabled: enabled
            });
        }
        buttonRows = rows;

        const analog = [];
        const analogInfo = player.analogData ?? [];
        const primaryLabel = player.gameCubeLayout ? qsTr("Control Stick") : qsTr("Left Stick");
        const secondaryLabel = player.gameCubeLayout ? qsTr("C-Stick") : qsTr("Right Stick");
        if (player.showLeftStick) {
            const dirs = [["Up", 0], ["Down", 1], ["Left", 2], ["Right", 3]];
            for (const pair of dirs) {
                const dt = (analogInfo[0]?.directionTexts ?? [])[pair[1]] ?? "";
                analog.push({
                    kind: 2, id: 0, secondary: pair[1],
                    actionId: "lstick-" + pair[0].toLowerCase(),
                    label: primaryLabel + " " + qsTr(pair[0]),
                    text: dt,
                    isDefault: player.isDefaultAnalogDirection(0, pair[1]),
                    enabled: true
                });
            }
            if (!(analogInfo[0]?.controllerMode ?? true)) {
                analog.push({
                    kind: 3, id: 0, secondary: -1,
                    actionId: "lstick-modifier",
                    label: primaryLabel + " " + qsTr("Modifier"),
                    text: analogInfo[0]?.modifierText ?? "",
                    isDefault: player.isDefaultAnalogModifier(0),
                    enabled: true
                });
            }
        }
        if (player.showRightStick) {
            const dirs = [["Up", 0], ["Down", 1], ["Left", 2], ["Right", 3]];
            for (const pair of dirs) {
                const dt = (analogInfo[1]?.directionTexts ?? [])[pair[1]] ?? "";
                analog.push({
                    kind: 2, id: 1, secondary: pair[1],
                    actionId: "rstick-" + pair[0].toLowerCase(),
                    label: secondaryLabel + " " + qsTr(pair[0]),
                    text: dt,
                    isDefault: player.isDefaultAnalogDirection(1, pair[1]),
                    enabled: true
                });
            }
            if (!(analogInfo[1]?.controllerMode ?? true)) {
                analog.push({
                    kind: 3, id: 1, secondary: -1,
                    actionId: "rstick-modifier",
                    label: secondaryLabel + " " + qsTr("Modifier"),
                    text: analogInfo[1]?.modifierText ?? "",
                    isDefault: player.isDefaultAnalogModifier(1),
                    enabled: true
                });
            }
        }
        analogRows = analog;

        const motions = [];
        if (player.showMotionLeft) {
            motions.push({
                kind: 4, id: 0, secondary: -1, actionId: "motion-0",
                label: qsTr("Motion 1"), text: (player.motionTexts ?? [])[0] ?? "",
                isDefault: player.isDefaultMotion(0), enabled: true
            });
        }
        if (player.showMotionRight) {
            motions.push({
                kind: 4, id: 1, secondary: -1, actionId: "motion-1",
                label: qsTr("Motion 2"), text: (player.motionTexts ?? [])[1] ?? "",
                isDefault: player.isDefaultMotion(1), enabled: true
            });
        }
        motionRows = motions;
    }

    function refreshHotkeys() {
        const result = [];
        const ph = page ? page.hotkeys : null;
        if (!ph) {
            hotkeyRows = result;
            return;
        }
        const keys = [
            ["Fullscreen", "Fullscreen"],
            ["Capture Screenshot", "Screenshot"],
            ["Save State", "Save State"],
            ["Load State", "Load State"],
            ["Toggle Framerate Limit", "Speed Limit"]
        ];
        const groups = ph.hotkeyGroups ?? [];
        for (let g = 0; g < groups.length; ++g) {
            const group = groups[g];
            if (group.key !== "Main Window") continue;
            const actions = group.actions ?? [];
            for (const entry of keys) {
                for (let a = 0; a < actions.length; ++a) {
                    const action = actions[a];
                    if (action.key !== entry[0]) continue;
                    result.push({
                        groupIndex: g, actionIndex: a,
                        actionId: "hotkey-" + entry[1],
                        label: qsTr(entry[1]),
                        actionObject: action
                    });
                    break;
                }
            }
            break;
        }
        hotkeyRows = result;
    }

    Component.onCompleted: {
        refreshRows();
        refreshHotkeys();
    }
    onPlayerChanged: refreshRows()
    onPageChanged: {
        refreshRows();
        refreshHotkeys();
    }
    onHotkeyRevisionChanged: refreshHotkeys()

    Connections {
        target: root.player
        function onBindingsChanged() { root.refreshRows(); }
        function onSelectionChanged() { root.refreshRows(); }
        function onLayoutChanged() { root.refreshRows(); }
        function onModelsChanged() { root.refreshRows(); }
    }
    Connections {
        target: root.page && root.page.hotkeys ? root.page.hotkeys : null
        function onHotkeyGroupsChanged() {
            root.hotkeyRevision++;
            root.refreshHotkeys();
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 8
        spacing: 6

        RowLayout {
            Layout.fillWidth: true
            spacing: 6

            Text {
                text: qsTr("Keybinds")
                color: theme.text
                font.pixelSize: theme.fontSize + 1
                font.bold: true
            }

            Rectangle {
                visible: root.player !== null
                radius: theme.controlRadius
                color: theme.button
                implicitHeight: 18
                implicitWidth: playerChip.implicitWidth + 12

                Text {
                    id: playerChip
                    anchors.centerIn: parent
                    text: root.player ? root.player.playerName : ""
                    color: theme.muted
                    font.pixelSize: Math.max(9, theme.fontSize - 2)
                }
            }

            Item { Layout.fillWidth: true; Layout.preferredWidth: 1 }

            Rectangle {
                id: remapButton
                implicitWidth: 64
                implicitHeight: 26
                radius: theme.compactRadius
                color: remapMouse.pressed ? theme.highlight
                                          : (root.remapMode ? theme.highlight
                                                            : (remapMouse.containsMouse ? theme.midlight : theme.button))
                border.width: 1
                border.color: root.remapMode || remapMouse.containsMouse ? theme.highlight : theme.border

                Text {
                    anchors.centerIn: parent
                    text: root.remapMode ? qsTr("Finish") : qsTr("Remap")
                    color: root.remapMode ? theme.highlightedText : theme.buttonText
                    font.pixelSize: Math.max(9, theme.fontSize - 1)
                    font.bold: root.remapMode
                }

                MouseArea {
                    id: remapMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: root.remapToggleRequested()
                }
            }
        }

        Text {
            Layout.fillWidth: true
            text: root.remapMode ? qsTr("Pick a button, then press a new key or button.")
                                 : qsTr("Test inputs here · Hover a row to locate its button.")
            color: theme.muted
            font.pixelSize: Math.max(9, theme.fontSize - 2)
            wrapMode: Text.WordWrap
        }

        Flickable {
            id: flick
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 80
            clip: true
            contentWidth: width
            contentHeight: listColumn.height + 8
            boundsBehavior: Flickable.StopAtBounds
            C.ScrollBar.vertical: C.ScrollBar {}

            Column {
                id: listColumn
                width: flick.width - 4
                spacing: 8

                GridLayout {
                    width: parent.width
                    columns: 2
                    columnSpacing: 4
                    rowSpacing: 3

                    Repeater {
                        model: root.buttonRows
                        delegate: BindingRow {
                            id: kbRow
                            pointerInside: mouseRow.containsMouse
                            opacity: modelData.enabled ? 1 : theme.disabledOpacity

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 5
                                anchors.rightMargin: 3
                                spacing: 4

                                BindingListLabel {
                                    id: kbRowLabel
                                    text: kbRow.modelData.label
                                }

                                BindingKey {
                                    id: kbRowKey
                                    visible: kbRow.modelData.text.length > 0
                                    text: kbRow.modelData.text
                                    conflict: kbRow.conflict
                                }

                                ControlIconButton {
                                    visible: kbRow.modelData.enabled && !kbRow.modelData.isDefault
                                             && root.listeningId !== kbRow.modelData.actionId
                                    icon: "reset"
                                    iconSize: 10
                                    buttonSize: 18
                                    toolTip: qsTr("Restore default for this button")
                                    onClicked: root.resetRow(kbRow.modelData)
                                }
                            }

                            MouseArea {
                                id: mouseRow
                                anchors.fill: parent
                                hoverEnabled: true
                                enabled: kbRow.modelData.enabled
                                onEntered: root.hoverControl(kbRow.modelData.actionId)
                                onExited: {
                                    if (root.selectedId !== kbRow.modelData.actionId)
                                        root.hoverControl("");
                                }
                                onClicked: {
                                    root.selectControl(kbRow.modelData.actionId);
                                    root.hoverControl(kbRow.modelData.actionId);
                                    if (root.remapMode) {
                                        root.remapRequested(1, kbRow.modelData.id, -1,
                                                            kbRow.modelData.actionId,
                                                            kbRow.modelData.label);
                                    }
                                }
                            }

                            HoverHandler { id: kbRowHover }
                            BindingToolTip {
                                rowItem: kbRow
                                labelItem: kbRowLabel
                                keyItem: kbRowKey
                                hovered: kbRowHover.hovered
                                hoverX: kbRowHover.point.position.x
                            }
                        }
                    }
                }

                Text {
                    text: qsTr("Hotkeys")
                    color: theme.muted
                    font.pixelSize: Math.max(9, theme.fontSize - 2)
                    font.bold: true
                }

                GridLayout {
                    width: parent.width
                    columns: 2
                    columnSpacing: 4
                    rowSpacing: 3

                    Repeater {
                        model: root.hotkeyRows
                        delegate: BindingRow {
                            id: hotkeyRow
                            pointerInside: mouseHotkey.containsMouse
                            conflict: root.hotkeyRowConflict(modelData)

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 5
                                anchors.rightMargin: 3
                                spacing: 4
                                BindingListLabel {
                                    id: hotkeyRowLabel
                                    text: hotkeyRow.modelData.label
                                }
                                BindingKey {
                                    id: hotkeyRowKey
                                    visible: hotkeyRow.modelData.actionObject.hotkey.length > 0
                                    text: hotkeyRow.modelData.actionObject.hotkey
                                    conflict: hotkeyRow.conflict
                                }
                            }
                            MouseArea {
                                id: mouseHotkey
                                anchors.fill: parent
                                hoverEnabled: true
                                onEntered: root.hoverControl(hotkeyRow.modelData.actionId)
                                onExited: {
                                    if (root.selectedId !== hotkeyRow.modelData.actionId)
                                        root.hoverControl("");
                                }
                                onClicked: {
                                    root.selectControl(hotkeyRow.modelData.actionId);
                                    if (root.remapMode) {
                                        root.hotkeyRemapRequested(
                                            hotkeyRow.modelData.groupIndex,
                                            hotkeyRow.modelData.actionIndex,
                                            hotkeyRow.modelData.actionId,
                                            hotkeyRow.modelData.label);
                                    }
                                }
                            }

                            HoverHandler { id: hotkeyRowHover }
                            BindingToolTip {
                                rowItem: hotkeyRow
                                labelItem: hotkeyRowLabel
                                keyItem: hotkeyRowKey
                                hovered: hotkeyRowHover.hovered
                                hoverX: hotkeyRowHover.point.position.x
                            }
                        }
                    }
                }

                Text {
                    visible: root.analogRows.length > 0
                    text: qsTr("Sticks")
                    color: theme.muted
                    font.pixelSize: Math.max(9, theme.fontSize - 2)
                    font.bold: true
                }

                GridLayout {
                    width: parent.width
                    visible: root.analogRows.length > 0
                    columns: 2
                    columnSpacing: 4
                    rowSpacing: 3

                    Repeater {
                        model: root.analogRows
                        delegate: BindingRow {
                            id: analogRow
                            pointerInside: mouseAnalog.containsMouse

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 5
                                anchors.rightMargin: 3
                                spacing: 4

                                BindingListLabel {
                                    id: analogRowLabel
                                    text: analogRow.modelData.label
                                }
                                BindingKey {
                                    id: analogRowKey
                                    visible: analogRow.modelData.text.length > 0
                                    text: analogRow.modelData.text
                                    conflict: analogRow.conflict
                                }
                                ControlIconButton {
                                    visible: !analogRow.modelData.isDefault
                                             && root.listeningId !== analogRow.modelData.actionId
                                    icon: "reset"
                                    iconSize: 10
                                    buttonSize: 18
                                    toolTip: qsTr("Restore default for this direction")
                                    onClicked: root.resetRow(analogRow.modelData)
                                }
                            }

                            MouseArea {
                                id: mouseAnalog
                                anchors.fill: parent
                                hoverEnabled: true
                                onEntered: root.hoverControl(analogRow.modelData.actionId)
                                onExited: {
                                    if (root.selectedId !== analogRow.modelData.actionId)
                                        root.hoverControl("");
                                }
                                onClicked: {
                                    root.selectControl(analogRow.modelData.actionId);
                                    root.hoverControl(analogRow.modelData.actionId);
                                    if (root.remapMode) {
                                        root.remapRequested(analogRow.modelData.kind,
                                                            analogRow.modelData.id,
                                                            analogRow.modelData.secondary,
                                                            analogRow.modelData.actionId,
                                                            analogRow.modelData.label);
                                    }
                                }
                            }

                            HoverHandler { id: analogRowHover }
                            BindingToolTip {
                                rowItem: analogRow
                                labelItem: analogRowLabel
                                keyItem: analogRowKey
                                hovered: analogRowHover.hovered
                                hoverX: analogRowHover.point.position.x
                            }
                        }
                    }
                }

                Text {
                    visible: root.motionRows.length > 0
                    text: qsTr("Motion")
                    color: theme.muted
                    font.pixelSize: Math.max(9, theme.fontSize - 2)
                    font.bold: true
                }

                GridLayout {
                    width: parent.width
                    visible: root.motionRows.length > 0
                    columns: 2
                    columnSpacing: 4
                    rowSpacing: 3

                    Repeater {
                        model: root.motionRows
                        delegate: BindingRow {
                            id: motionRow
                            pointerInside: mouseMotion.containsMouse

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 5
                                anchors.rightMargin: 3
                                spacing: 4
                                BindingListLabel {
                                    id: motionRowLabel
                                    text: motionRow.modelData.label
                                }
                                BindingKey {
                                    id: motionRowKey
                                    visible: motionRow.modelData.text.length > 0
                                    text: motionRow.modelData.text
                                    conflict: motionRow.conflict
                                }
                            }
                            MouseArea {
                                id: mouseMotion
                                anchors.fill: parent
                                hoverEnabled: true
                                onEntered: root.hoverControl(motionRow.modelData.actionId)
                                onExited: {
                                    if (root.selectedId !== motionRow.modelData.actionId)
                                        root.hoverControl("");
                                }
                                onClicked: {
                                    root.selectControl(motionRow.modelData.actionId);
                                    if (root.remapMode) {
                                        root.remapRequested(4, motionRow.modelData.id, -1,
                                                            motionRow.modelData.actionId,
                                                            motionRow.modelData.label);
                                    }
                                }
                            }

                            HoverHandler { id: motionRowHover }
                            BindingToolTip {
                                rowItem: motionRow
                                labelItem: motionRowLabel
                                keyItem: motionRowKey
                                hovered: motionRowHover.hovered
                                hoverX: motionRowHover.point.position.x
                            }
                        }
                    }
                }

            }
        }

        RowLayout {
            visible: root.remapMode
            Layout.fillWidth: true
            spacing: 4

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                implicitHeight: 24
                radius: 5
                color: resetMouse.containsMouse ? theme.midlight : "transparent"
                Text {
                    anchors.centerIn: parent
                    text: qsTr("Reset buttons")
                    color: theme.muted
                    font.pixelSize: Math.max(9, theme.fontSize - 2)
                }
                MouseArea {
                    id: resetMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: root.resetAllRequested()
                }
            }
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                implicitHeight: 24
                radius: 5
                color: clearMouse.containsMouse ? theme.midlight : "transparent"
                Text {
                    anchors.centerIn: parent
                    text: qsTr("Clear buttons")
                    color: clearMouse.containsMouse ? theme.error : theme.muted
                    font.pixelSize: Math.max(9, theme.fontSize - 2)
                }
                MouseArea {
                    id: clearMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: root.clearAllRequested()
                }
            }
        }
    }

    function resetRow(row) {
        if (!player) return;
        if (row.kind === 1) {
            player.resetButtonDefault(row.id);
        } else if (row.kind === 2) {
            player.resetAnalogDefault(row.id);
        } else if (row.kind === 3) {
            player.resetAnalogModifierDefault(row.id);
        } else if (row.kind === 4) {
            player.resetMotionDefault(row.id);
        }
        refreshRows();
        root.toast(qsTr("Restored default binding"), false);
    }
}
