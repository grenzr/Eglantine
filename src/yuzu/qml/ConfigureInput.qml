// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

Item {
    id: root

    ControllerCatalog {
        id: catalog
        cButtonPlayer: root.visible && !wizardPanel.open && root.currentModel.actions.includes("c")
                       && root.currentModel.family === "switch2" ? root.currentPlayer : null
    }

    Rectangle {
        anchors.fill: parent
        color: theme.base
    }

    property int activeView: 0
    property int activePlayer: 0
    property var playerTabs: [0]
    property bool keybindsOpen: false
    property bool remapMode: false
    property int remapKind: 0
    property int remapId: -1
    property int remapSecondary: -1
    property string remapActionId: ""
    property string remapLabelText: ""
    property string listeningControl: ""
    property string selectedControl: ""
    property string previewHovered: ""
    property string rowHovered: ""
    property string tuningStick: ""
    property string toastText: ""
    property bool toastError: false
    property bool wizardOpen: false
    property bool hotkeyCaptureActive: false
    property int hotkeyCaptureGroup: -1
    property int hotkeyCaptureAction: -1
    property string hotkeyCaptureActionId: ""
    property string hotkeyCaptureLabel: ""
    property string lastProfileName: ""

    readonly property var hostPage: page
    readonly property bool wide: width >= 900
    readonly property bool compact: width < 820
    readonly property bool reducedMotion: false
    readonly property var playersList: page ? page.players : []
    readonly property var currentPlayer: (activePlayer >= 0 && activePlayer < playersList.length) ? playersList[activePlayer] : null
    readonly property var currentModelId: currentPlayer ? currentPlayer.modelId : "pro"
    readonly property var currentModel: catalog.models[currentModelId] ?? catalog.models.pro
    readonly property var modelIndex: currentPlayer ? currentPlayer.modelIndex : -1
    readonly property var liveState: currentPlayer ? currentPlayer.liveState : ({})
    readonly property var livePressed: catalog.liveButtons(currentModelId, liveState)
    readonly property string hoveredControl: previewHovered.length > 0 ? previewHovered
                                         : (rowHovered.length > 0 ? rowHovered : selectedControl)
    readonly property var colorValues: currentColors()
    readonly property var analog0: analogAt(0)
    readonly property var analog1: analogAt(1)
    readonly property string previewVariant: catalog.models[currentModelId]?.variant ?? "Pro Controller"
    readonly property string effectiveListening: listeningControl.length > 0 && remapKind >= 1 && remapKind <= 4 ? listeningControl : ""

    function analogAt(index) {
        const list = currentPlayer ? currentPlayer.analogData : [];
        if (list && index < list.length) return list[index];
        return { directionTexts: [], modifierText: "", controllerMode: true, deadzone: 0, modifierRange: 50, range: 95 };
    }

    function rawColorAt(playerIndex, index) {
        const fallback = ["#f2f2f2", "#3e3e3e", "#f2f2f2", "#3e3e3e"];
        const adv = page ? page.advanced : null;
        if (!adv) return fallback[index];
        if (typeof adv.playerColorAt === "function") {
            const rev = adv.playerColorsRevision;
            return adv.playerColorAt(playerIndex, index);
        }
        const list = adv.playerColors ?? [];
        const c = list.length ? list[playerIndex < list.length ? playerIndex : 0] : null;
        return c && c[index] ? c[index] : fallback[index];
    }

    function rawColorsFor(playerIndex) {
        return [rawColorAt(playerIndex, 0), rawColorAt(playerIndex, 1),
                rawColorAt(playerIndex, 2), rawColorAt(playerIndex, 3)];
    }

    function colorsForPlayer(playerIndex, modelId) {
        const raw = rawColorsFor(playerIndex);
        return catalog.isDefaultColors(raw) ? catalog.defaultColorsFor(modelId) : raw;
    }

    function currentColors() {
        const c = colorsForPlayer(activePlayer, currentModelId);
        return { lBody: c[0], lBtn: c[1], rBody: c[2], rBtn: c[3], raw: c };
    }

    function syncPlayerColors(playerIndex) {
        const adv = page ? page.advanced : null;
        if (!adv || typeof adv.setPlayerColors !== "function") return;
        const player = playersList[playerIndex];
        if (!player) return;
        const raw = rawColorsFor(playerIndex);
        if (!catalog.isDefaultColors(raw)) return;
        const defaults = catalog.defaultColorsFor(player.modelId);
        if (raw[0].toLowerCase() === defaults[0] && raw[1].toLowerCase() === defaults[1] &&
            raw[2].toLowerCase() === defaults[2] && raw[3].toLowerCase() === defaults[3]) {
            return;
        }
        adv.setPlayerColors(playerIndex, defaults);
    }

    function syncAllPlayerColors() {
        for (let i = 0; i < playersList.length; ++i) {
            syncPlayerColors(i);
        }
    }

    function swatchEntries() {
        const style = currentModel.colors ?? "single";
        if (style === "dual") {
            return [
                { index: 0, label: qsTr("L Body") },
                { index: 1, label: qsTr("L Buttons") },
                { index: 2, label: qsTr("R Body") },
                { index: 3, label: qsTr("R Buttons") }
            ];
        }
        if (style === "left") {
            return [{ index: 0, label: qsTr("L Body") }, { index: 1, label: qsTr("L Buttons") }];
        }
        if (style === "right") {
            return [{ index: 2, label: qsTr("R Body") }, { index: 3, label: qsTr("R Buttons") }];
        }
        return [{ index: 0, label: qsTr("Body") }, { index: 1, label: qsTr("Buttons") }];
    }

    function nativeButtonForAction(action) {
        return catalog.nativeButton(currentModelId, action);
    }

    function showToast(message, error) {
        toastText = message;
        toastError = !!error;
        toastTimer.restart();
    }

    function onActivePlayerChangedInternal() {
        tuningStick = "";
        selectedControl = "";
        previewHovered = "";
        rowHovered = "";
        cancelRemap();
        if (currentPlayer) {
            lastProfileName = currentPlayer.profileOptions?.[currentPlayer.profileIndex]?.text ?? "";
        }
    }

    function addPlayer() {
        if (playerTabs.length >= 4 || playerTabs.length >= playersList.length) return;
        let next = -1;
        for (let i = 0; i < 8; ++i) {
            if (!playerTabs.includes(i)) { next = i; break; }
        }
        if (next < 0) return;
        const nextTabs = playerTabs.slice();
        nextTabs.push(next);
        playerTabs = nextTabs;
        activePlayer = next;
        onActivePlayerChangedInternal();
    }

    function removePlayer(index) {
        if (playerTabs.length <= 1 || index < 0 || index >= playerTabs.length) return;
        const actual = playerTabs[index];
        const p = playersList[actual];
        if (p) {
            p.CancelPolling();
            if (p.connected) p.setConnected(false);
        }
        const nextTabs = playerTabs.slice();
        nextTabs.splice(index, 1);
        playerTabs = nextTabs;
        if (activePlayer === actual) {
            activePlayer = nextTabs[0];
        }
        onActivePlayerChangedInternal();
    }

    function beginRemap(kind, id, secondary, actionId, label) {
        if (!currentPlayer) return;
        cancelRemap();
        remapKind = kind;
        remapId = id;
        remapSecondary = secondary;
        remapActionId = actionId;
        remapLabelText = label;
        listeningControl = actionId;
        selectedControl = actionId;
        if (kind === 1) {
            currentPlayer.configureButton(id);
        } else if (kind === 2) {
            currentPlayer.configureAnalogButton(id, secondary);
        } else if (kind === 3) {
            currentPlayer.configureModifier(id);
        } else if (kind === 4) {
            currentPlayer.configureMotion(id);
        }
    }

    function pickControl(actionId) {
        if (!remapMode || !currentPlayer) return;
        const nativeIdx = nativeButtonForAction(actionId);
        if (nativeIdx < 0) {
            showToast(qsTr("This control cannot be remapped in the emulator"), true);
            return;
        }
        beginRemap(1, nativeIdx, -1, actionId, catalog.actionLabel(currentModelId, actionId));
    }

    function checkListeningFinished() {
        if (!currentPlayer) return;
        if (remapKind === 0) return;
        let text = "";
        if (remapKind === 1) {
            text = (currentPlayer.buttonTexts ?? [])[remapId] ?? "";
        } else if (remapKind === 2) {
            text = ((currentPlayer.analogData ?? [])[remapId]?.directionTexts ?? [])[remapSecondary] ?? "";
        } else if (remapKind === 3) {
            text = (currentPlayer.analogData ?? [])[remapId]?.modifierText ?? "";
        } else if (remapKind === 4) {
            text = (currentPlayer.motionTexts ?? [])[remapId] ?? "";
        }
        if (text.length > 0 && text !== qsTr("[waiting]") && text !== "…" && text !== "...") {
            listeningControl = "";
            remapKind = 0;
            remapId = -1;
            remapSecondary = -1;
            remapActionId = "";
            remapLabelText = "";
        }
    }

    function cancelRemap() {
        if (currentPlayer && remapKind >= 1 && remapKind <= 4) {
            currentPlayer.CancelPolling();
        }
        remapKind = 0;
        remapId = -1;
        remapSecondary = -1;
        remapActionId = "";
        remapLabelText = "";
        listeningControl = "";
        hotkeyCaptureActive = false;
        hotkeyCaptureGroup = -1;
        hotkeyCaptureAction = -1;
        hotkeyCaptureActionId = "";
        hotkeyCaptureLabel = "";
    }

    function finishRemap() {
        cancelRemap();
        remapMode = false;
    }

    function toggleRemapMode() {
        if (remapMode) {
            finishRemap();
        } else {
            remapMode = true;
            selectedControl = "";
            showToast(qsTr("Remap mode: pick a button or a row"), false);
        }
    }

    function startHotkeyCapture(group, action, actionId, label) {
        cancelRemap();
        hotkeyCaptureActive = true;
        hotkeyCaptureGroup = group;
        hotkeyCaptureAction = action;
        hotkeyCaptureActionId = actionId;
        hotkeyCaptureLabel = label;
        listeningControl = actionId;
        selectedControl = actionId;
        remapActionId = actionId;
        remapLabelText = label;
        keyCapture.forceActiveFocus();
    }

    function keyNameFor(key) {
        if (key >= Qt.Key_F1 && key <= Qt.Key_F35) return "F" + (key - Qt.Key_F1 + 1);
        if (key >= Qt.Key_A && key <= Qt.Key_Z) return String.fromCharCode(key);
        if (key >= Qt.Key_0 && key <= Qt.Key_9) return String.fromCharCode(key);
        const names = {};
        names[Qt.Key_Space] = "Space";
        names[Qt.Key_Tab] = "Tab";
        names[Qt.Key_Backspace] = "Backspace";
        names[Qt.Key_Return] = "Return";
        names[Qt.Key_Enter] = "Enter";
        names[Qt.Key_Escape] = "Escape";
        names[Qt.Key_Delete] = "Delete";
        names[Qt.Key_Insert] = "Insert";
        names[Qt.Key_Home] = "Home";
        names[Qt.Key_End] = "End";
        names[Qt.Key_PageUp] = "PgUp";
        names[Qt.Key_PageDown] = "PgDown";
        names[Qt.Key_Up] = "Up";
        names[Qt.Key_Down] = "Down";
        names[Qt.Key_Left] = "Left";
        names[Qt.Key_Right] = "Right";
        names[Qt.Key_Comma] = ",";
        names[Qt.Key_Period] = ".";
        names[Qt.Key_Slash] = "/";
        names[Qt.Key_Backslash] = "\\";
        names[Qt.Key_Semicolon] = ";";
        names[Qt.Key_Apostrophe] = "'";
        names[Qt.Key_BracketLeft] = "[";
        names[Qt.Key_BracketRight] = "]";
        names[Qt.Key_Minus] = "-";
        names[Qt.Key_Equal] = "=";
        names[Qt.Key_QuoteLeft] = "`";
        return names[key] ?? "";
    }

    function sequenceFromKeyEvent(event) {
        const key = event.key;
        if (key === Qt.Key_Control || key === Qt.Key_Shift || key === Qt.Key_Alt || key === Qt.Key_AltGr || key === Qt.Key_Meta) {
            return "";
        }
        let name = keyNameFor(key);
        if (!name.length) return "";
        const mods = [];
        if (event.modifiers & Qt.ControlModifier) mods.push("Ctrl");
        if (event.modifiers & Qt.AltModifier) mods.push("Alt");
        if (event.modifiers & Qt.MetaModifier) mods.push("Meta");
        if (event.modifiers & Qt.ShiftModifier) mods.push("Shift");
        mods.push(name);
        return mods.join("+");
    }

    function handleHotkeyCapture(event) {
        if (!hotkeyCaptureActive) return false;
        if (event.key === Qt.Key_Escape) {
            cancelRemap();
            return true;
        }
        const seq = sequenceFromKeyEvent(event);
        if (!seq.length) return true;
        const conflict = page.hotkeys.assignHotkey(hotkeyCaptureGroup, hotkeyCaptureAction, seq);
        if (conflict.length) {
            showToast(qsTr("%1 is already used by %2").arg(seq).arg(conflict), true);
        } else {
            showToast(qsTr("Hotkey updated to %1").arg(seq), false);
        }
        hotkeyCaptureActive = false;
        hotkeyCaptureGroup = -1;
        hotkeyCaptureAction = -1;
        hotkeyCaptureActionId = "";
        listeningControl = "";
        selectedControl = "";
        return true;
    }

    function openColorDialog(index) {
        if (page && page.advanced) {
            page.advanced.chooseColor(activePlayer, index);
        }
    }

    function playerNameFor(actualIndex) {
        const p = playersList[actualIndex];
        return p ? p.playerName : qsTr("Player %1").arg(actualIndex + 1);
    }

    Component.onCompleted: {
        if (currentPlayer) {
            lastProfileName = currentPlayer.profileOptions?.[currentPlayer.profileIndex]?.text ?? "";
        }
        syncAllPlayerColors();
    }
    onActivePlayerChanged: onActivePlayerChangedInternal()
    onWizardOpenChanged: {
        if (wizardOpen) {
            wizardPanel.selectedModelId = currentModelId;
        }
    }

    Timer {
        id: toastTimer
        interval: 2800
        repeat: false
        onTriggered: root.toastText = ""
    }

    Connections {
        target: hostPage
        function onHotkeyTriggered(name) {
            root.showToast(qsTr("Hotkey: %1").arg(name), false);
        }
    }

    Connections {
        target: root.currentPlayer
        function onBindingsChanged() {
            root.checkListeningFinished();
            if (root.currentPlayer) {
                root.lastProfileName = root.currentPlayer.profileOptions?.[root.currentPlayer.profileIndex]?.text ?? "";
            }
        }
        function onToast(message, error) {
            root.showToast(message, error);
        }
        function onConnectedChanged() {
            if (root.currentPlayer && !root.currentPlayer.connected) {
                root.tuningStick = "";
            }
        }
        function onSelectionChanged() {
            root.syncPlayerColors(root.activePlayer);
        }
        function onPlayerSettingsChanged() {}
    }

    Keys.onPressed: function(event) {
        if (root.hotkeyCaptureActive) {
            if (root.handleHotkeyCapture(event)) event.accepted = true;
        }
    }

    Item {
        id: keyCapture
        anchors.fill: parent
        focus: root.hotkeyCaptureActive
        enabled: root.hotkeyCaptureActive
        visible: root.hotkeyCaptureActive
        z: 200

        Keys.onPressed: function(event) {
            if (root.handleHotkeyCapture(event)) event.accepted = true;
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.topMargin: 10
        anchors.bottomMargin: 10
        anchors.leftMargin: 14
        anchors.rightMargin: 14
        spacing: 8

        Item {
            id: toolbarArea
            Layout.fillWidth: true
            Layout.preferredHeight: toolbarContent.height

            Item {
                id: toolbarContent
                width: parent.width

                Flow {
                    id: leftFlow
                    x: 0
                    y: 0
                    width: root.wide ? parent.width - rightRow.width - 12 : parent.width
                    spacing: 8

                    Rectangle {
                        id: viewTabs
                        width: controllersTab.width + advancedTab.width + 6
                        height: 30
                        radius: 7
                        color: theme.alternateBase
                        border.width: 1
                        border.color: theme.border

                        Rectangle {
                            id: controllersTab
                            x: 2
                            y: 2
                            width: Math.max(76, controllersText.implicitWidth + 20)
                            height: 26
                            radius: 5
                            color: root.activeView === 0 ? theme.button : "transparent"
                            Text {
                                id: controllersText
                                anchors.centerIn: parent
                                text: qsTr("Controllers")
                                color: theme.text
                                font.pixelSize: Math.max(10, theme.fontSize - 1)
                                font.bold: root.activeView === 0
                            }
                            MouseArea {
                                anchors.fill: parent
                                onClicked: root.activeView = 0
                            }
                        }

                        Rectangle {
                            id: advancedTab
                            x: controllersTab.x + controllersTab.width + 2
                            y: 2
                            width: Math.max(76, advancedText.implicitWidth + 20)
                            height: 26
                            radius: 5
                            color: root.activeView === 1 ? theme.button : "transparent"
                            Text {
                                id: advancedText
                                anchors.centerIn: parent
                                text: qsTr("Advanced")
                                color: theme.text
                                font.pixelSize: Math.max(10, theme.fontSize - 1)
                                font.bold: root.activeView === 1
                            }
                            MouseArea {
                                anchors.fill: parent
                                onClicked: {
                                    root.activeView = 1;
                                    root.finishRemap();
                                }
                            }
                        }
                    }

                    Row {
                        id: playerTabsRow
                        visible: root.activeView === 0
                        spacing: 4
                        height: 30

                        Repeater {
                            model: root.playerTabs
                            delegate: Rectangle {
                                id: playerTab
                                required property var modelData
                                required property int index
                                readonly property var player: root.playersList[modelData] ?? null
                                readonly property bool selected: root.activePlayer === modelData
                                width: Math.max(72, tabContent.implicitWidth + (index > 0 ? 28 : 12))
                                height: 28
                                radius: theme.compactRadius
                                color: selected ? theme.button : (tabMouse.containsMouse ? theme.midlight : theme.alternateBase)
                                border.width: 1
                                border.color: selected ? theme.highlight : (tabMouse.containsMouse ? theme.borderLight : theme.border)

                                Row {
                                    id: tabContent
                                    anchors.verticalCenter: parent.verticalCenter
                                    x: 6
                                    spacing: 5

                                    Rectangle {
                                        width: 6
                                        height: 6
                                        radius: 3
                                        anchors.verticalCenter: parent.verticalCenter
                                        color: playerTab.player && playerTab.player.connected ? theme.success : theme.muted
                                    }

                                    Text {
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: root.playerNameFor(playerTab.modelData)
                                        color: theme.text
                                        font.pixelSize: Math.max(10, theme.fontSize - 1)
                                        font.bold: playerTab.selected
                                    }
                                }

                                MouseArea {
                                    id: tabMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    onClicked: {
                                        root.activePlayer = playerTab.modelData;
                                    }
                                }

                                ControlIconButton {
                                    visible: index > 0
                                    anchors.right: parent.right
                                    anchors.rightMargin: 2
                                    anchors.verticalCenter: parent.verticalCenter
                                    icon: "close"
                                    iconSize: 9
                                    buttonSize: 20
                                    toolTip: qsTr("Remove player")
                                    onClicked: {
                                        const tabIndex = root.playerTabs.indexOf(playerTab.modelData);
                                        root.removePlayer(tabIndex);
                                    }
                                }
                            }
                        }

                        ControlIconButton {
                            visible: root.activeView === 0
                            anchors.verticalCenter: parent.verticalCenter
                            icon: "plus"
                            iconSize: 14
                            buttonSize: 28
                            enabled: root.playerTabs.length < 4 && root.playerTabs.length < root.playersList.length
                            toolTip: root.playerTabs.length >= 4 ? qsTr("Maximum of 4 players") : qsTr("Add player")
                            onClicked: root.addPlayer()
                        }
                    }
                }

                Row {
                    id: rightRow
                    x: root.wide ? parent.width - width : 0
                    y: root.wide ? 0 : leftFlow.height + 6
                    spacing: 8
                    height: 30

                    Rectangle {
                        visible: root.activeView === 0
                        width: wizardRow.implicitWidth + 22
                        height: 30
                        radius: theme.compactRadius
                        color: wizardMouse.pressed ? theme.border : (wizardMouse.containsMouse ? theme.highlightHover : theme.highlight)
                        border.width: 1
                        border.color: theme.highlight
                        Row {
                            id: wizardRow
                            anchors.centerIn: parent
                            spacing: 6
                            LucideIcon {
                                anchors.verticalCenter: parent.verticalCenter
                                width: 18
                                height: 18
                                name: "sparkles"
                                color: theme.highlightedText
                            }
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: qsTr("Setup Wizard")
                                color: theme.highlightedText
                                font.pixelSize: Math.max(10, theme.fontSize - 1)
                                font.bold: true
                            }
                        }
                        MouseArea {
                            id: wizardMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: {
                                root.finishRemap();
                                root.wizardOpen = true;
                            }
                        }
                    }

                    Rectangle {
                        visible: root.activeView === 0
                        width: keybindsRow.implicitWidth + 22
                        height: 30
                        radius: theme.compactRadius
                        color: keybindsMouse.pressed ? theme.mid
                               : (root.keybindsOpen ? theme.button
                                                    : (keybindsMouse.containsMouse ? theme.midlight : theme.dark))
                        border.width: 1
                        border.color: root.keybindsOpen ? theme.highlight : (keybindsMouse.containsMouse ? theme.borderLight : theme.border)
                        Row {
                            id: keybindsRow
                            anchors.centerIn: parent
                            spacing: 6
                            LucideIcon {
                                anchors.verticalCenter: parent.verticalCenter
                                width: 14
                                height: 14
                                name: "keyboard"
                                color: theme.buttonText
                            }
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: root.keybindsOpen ? qsTr("Hide Keybinds") : qsTr("Keybinds")
                                color: theme.buttonText
                                font.pixelSize: Math.max(10, theme.fontSize - 1)
                                font.bold: root.keybindsOpen
                            }
                        }
                        MouseArea {
                            id: keybindsMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: {
                                root.keybindsOpen = !root.keybindsOpen;
                                if (!root.keybindsOpen) {
                                    root.finishRemap();
                                    root.selectedControl = "";
                                    root.rowHovered = "";
                                    root.previewHovered = "";
                                }
                            }
                        }
                        HoverHandler { id: keybindsHover }
                        SettingsToolTip {
                            host: root
                            anchorItem: keybindsMouse.parent
                            active: keybindsHover.hovered
                            text: qsTr("Show keybinds and remap mode")
                        }
                    }
                }
                height: root.wide ? Math.max(leftFlow.height, rightRow.height)
                                  : leftFlow.height + 6 + rightRow.height
            }
        }

        Item {
            id: contentArea
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 280

            Item {
                id: controllersView
                anchors.fill: parent
                visible: root.activeView === 0

                ColumnLayout {
                    anchors.fill: parent
                    spacing: 8

                    Item {
                        id: topBarWrap
                        Layout.fillWidth: true
                        Layout.preferredHeight: topBar.height

                        Rectangle {
                            id: topBar
                            width: parent.width
                            height: topBarFlow.height + 12
                            radius: theme.controlRadius
                            color: theme.alternateBase
                            border.width: 1
                            border.color: theme.withAlpha(theme.border, 0.75)

                            Flow {
                                id: topBarFlow
                                x: 10
                                y: 6
                                width: parent.width - 20
                                spacing: 10

                                RowLayout {
                                    spacing: 8

                                    Rectangle {
                                        id: connectPill
                                        readonly property bool connected: root.currentPlayer ? root.currentPlayer.connected : false
                                        readonly property bool scanning: !connected && hostPage && hostPage.advanced ? hostPage.advanced.sw2Scanning : false
                                        implicitWidth: connectRow.implicitWidth + 16
                                        implicitHeight: 28
                                        radius: 14
                                        color: scanning ? theme.withAlpha(theme.highlight, 0.10)
                                               : (connected ? theme.withAlpha(theme.success, 0.10) : theme.dark)
                                        border.width: 1
                                        border.color: scanning ? theme.withAlpha(theme.highlight, 0.6)
                                                               : (connected ? theme.withAlpha(theme.success, 0.45) : theme.border)
                                        opacity: root.currentPlayer ? 1 : 0.5

                                        RowLayout {
                                            id: connectRow
                                            anchors.centerIn: parent
                                            spacing: 7

                                            Text {
                                                text: {
                                                    if (!connectPill.connected) return qsTr("Disconnected");
                                                    if (connectPill.scanning) {
                                                        const rem = hostPage.advanced ? hostPage.advanced.sw2ScanRemainingSeconds : 0;
                                                        return rem > 0 ? qsTr("Searching… %1s").arg(rem) : qsTr("Searching…");
                                                    }
                                                    return qsTr("Connected");
                                                }
                                                color: connectPill.scanning ? theme.highlight : (connectPill.connected ? theme.text : theme.muted)
                                                font.pixelSize: Math.max(10, theme.fontSize - 1)
                                                font.bold: true
                                            }

                                            Rectangle {
                                                width: 26
                                                height: 14
                                                radius: 7
                                                color: connectPill.scanning ? theme.withAlpha(theme.highlight, 0.28)
                                                       : (connectPill.connected ? theme.success : theme.dark)
                                                border.width: 1
                                                border.color: connectPill.scanning ? theme.highlight : (connectPill.connected ? theme.success : theme.border)

                                                Rectangle {
                                                    width: 8
                                                    height: 8
                                                    radius: theme.smallRadius
                                                    anchors.verticalCenter: parent.verticalCenter
                                                    x: (connectPill.connected || connectPill.scanning) ? parent.width - width - 3 : 3
                                                    color: connectPill.scanning ? theme.highlight : (connectPill.connected ? theme.dark : theme.borderLight)
                                                    Behavior on x { NumberAnimation { duration: root.reducedMotion ? 0 : theme.slideDuration; easing.type: Easing.OutBack } }
                                                    SequentialAnimation on scale {
                                                        running: connectPill.scanning && !root.reducedMotion
                                                        loops: Animation.Infinite
                                                        NumberAnimation { from: 1; to: 0.65; duration: 600; easing.type: Easing.InOutSine }
                                                        NumberAnimation { from: 0.65; to: 1; duration: 600; easing.type: Easing.InOutSine }
                                                    }
                                                }
                                            }
                                        }

                                        MouseArea {
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            enabled: root.currentPlayer && root.currentPlayer.connectedCheckable
                                            onClicked: {
                                                if (root.currentPlayer) {
                                                    root.currentPlayer.setConnected(!root.currentPlayer.connected);
                                                }
                                            }
                                        }

                                        HoverHandler { id: connectHover }
                                        SettingsToolTip {
                                            host: root
                                            anchorItem: connectPill
                                            active: connectHover.hovered && root.currentPlayer
                                            text: {
                                                if (!root.currentPlayer) return "";
                                                if (connectPill.scanning) return qsTr("Scanning for controllers…");
                                                if (connectPill.connected) return qsTr("Connected — switch off to disconnect this player");
                                                return qsTr("Disconnected — switch on to connect this player");
                                            }
                                        }
                                    }

                                    Text {
                                        text: root.currentPlayer ? root.currentPlayer.connectionMeta : ""
                                        color: theme.muted
                                        font.pixelSize: Math.max(9, theme.fontSize - 2)
                                        visible: text.length > 0 && root.width >= 620
                                    }
                                }

                                RowLayout {
                                    spacing: 5
                                    Text {
                                        text: qsTr("Device")
                                        color: theme.muted
                                        font.pixelSize: Math.max(9, theme.fontSize - 2)
                                    }
                                    SettingsComboBox {
                                        Layout.preferredWidth: Math.min(170, Math.max(120, root.width * 0.16))
                                        implicitWidth: Math.min(170, Math.max(120, root.width * 0.16))
                                        options: root.currentPlayer ? root.currentPlayer.devices : []
                                        currentIndex: root.currentPlayer ? root.currentPlayer.deviceIndex : -1
                                        enabled: root.currentPlayer && root.currentPlayer.connected
                                        onPopupAboutToOpen: {
                                            if (root.currentPlayer) root.currentPlayer.refreshDevices();
                                        }
                                        onActivated: function(index) {
                                            if (root.currentPlayer) root.currentPlayer.activateDevice(index);
                                        }
                                    }
                                }

                                RowLayout {
                                    spacing: 5
                                    Text {
                                        text: qsTr("Type")
                                        color: theme.muted
                                        font.pixelSize: Math.max(9, theme.fontSize - 2)
                                    }
                                    SettingsComboBox {
                                        Layout.preferredWidth: Math.min(190, Math.max(135, root.width * 0.18))
                                        implicitWidth: Math.min(190, Math.max(135, root.width * 0.18))
                                        options: root.currentPlayer ? root.currentPlayer.models : []
                                        currentIndex: root.currentPlayer ? root.currentPlayer.modelIndex : -1
                                        enabled: root.currentPlayer && root.currentPlayer.connected
                                        onActivated: function(index) {
                                            if (root.currentPlayer) root.currentPlayer.setModel(index);
                                        }
                                    }
                                }

                                Item {
                                    width: 1
                                    height: 28
                                    visible: root.width >= 620
                                    Rectangle {
                                        width: 1
                                        height: 16
                                        anchors.centerIn: parent
                                        color: theme.border
                                    }
                                }

                                RowLayout {
                                    spacing: 4
                                    Text {
                                        text: qsTr("Profile")
                                        color: theme.muted
                                        font.pixelSize: Math.max(9, theme.fontSize - 2)
                                    }
                                    SettingsComboBox {
                                        Layout.preferredWidth: Math.min(130, Math.max(96, root.width * 0.11))
                                        implicitWidth: Math.min(130, Math.max(96, root.width * 0.11))
                                        options: root.currentPlayer ? root.currentPlayer.profileOptions : []
                                        currentIndex: root.currentPlayer ? root.currentPlayer.profileIndex : 0
                                        onActivated: function(index) {
                                            if (root.currentPlayer) {
                                                root.currentPlayer.loadProfile(index);
                                                root.lastProfileName = root.currentPlayer.profileOptions?.[index]?.text ?? "";
                                                root.showToast(qsTr("Profile loaded"), false);
                                            }
                                        }
                                    }
                                    ControlIconButton {
                                        icon: "save"
                                        iconSize: 13
                                        buttonSize: 26
                                        toolTip: qsTr("Save to profile")
                                        onClicked: {
                                            if (root.currentPlayer) {
                                                root.currentPlayer.saveProfile();
                                                root.showToast(qsTr("Profile saved"), false);
                                            }
                                        }
                                    }
                                    ControlIconButton {
                                        icon: "plus"
                                        iconSize: 13
                                        buttonSize: 26
                                        toolTip: qsTr("New profile")
                                        onClicked: {
                                            if (root.currentPlayer) root.currentPlayer.newProfile();
                                        }
                                    }
                                    ControlIconButton {
                                        icon: "trash"
                                        iconSize: 13
                                        buttonSize: 26
                                        danger: true
                                        enabled: root.currentPlayer && root.currentPlayer.profileIndex > 0
                                        toolTip: root.currentPlayer && root.currentPlayer.profileIndex > 0
                                                 ? qsTr("Delete profile") : qsTr("The Default profile cannot be deleted")
                                        onClicked: {
                                            if (root.currentPlayer) {
                                                root.currentPlayer.deleteProfile();
                                                root.showToast(qsTr("Profile deleted"), false);
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }

                    Item {
                        id: workArea
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.minimumHeight: 200

                        readonly property real kbTargetWidth: root.keybindsOpen ? (root.width >= 1200 ? 300 : 292) : 0
                        readonly property real kbTargetHeight: root.compact && root.keybindsOpen
                                                                ? Math.min(340, Math.max(140, workArea.height * 0.46)) : 0

                        Item {
                            id: stageColumn
                            x: 0
                            y: 0
                            width: root.compact ? workArea.width
                                                : workArea.width - kbHost.width - (kbHost.width > 0 ? 10 : 0)
                            height: root.compact ? workArea.height - kbHost.height - (kbHost.height > 0 ? 10 : 0)
                                                 : workArea.height
                            clip: false

                            Item {
                                id: stage
                                anchors.fill: parent
                                clip: true

                                readonly property real maxScale: root.width < 640 ? 0.72
                                                                 : (root.width < 1024 ? 0.9
                                                                    : (root.width < 1280 ? 1.0 : 1.1))
                                readonly property real previewScale: Math.max(0.15, Math.min(maxScale,
                                                                 Math.min(stage.width / 500, stage.height / 336)))

                                Item {
                                    id: previewBox
                                    width: 500 * stage.previewScale
                                    height: 336 * stage.previewScale
                                    anchors.centerIn: parent
                                    anchors.verticalCenterOffset: -4

                                    ControllerCanvas {
                                        anchors.fill: parent
                                        variant: root.previewVariant
                                        colors: root.colorValues
                                        pressedButtons: root.livePressed
                                        liveStick: {
                                            const st = root.liveState;
                                            if (!st || st.buttons === undefined) return { left: { x: 0, y: 0 }, right: { x: 0, y: 0 } };
                                            return { left: { x: st.leftX ?? 0, y: -(st.leftY ?? 0) },
                                                     right: { x: st.rightX ?? 0, y: -(st.rightY ?? 0) } };
                                        }
                                        liveRawStick: {
                                            const st = root.liveState;
                                            if (!st || st.buttons === undefined) return { left: { x: 0, y: 0 }, right: { x: 0, y: 0 } };
                                            return { left: { x: st.leftRawX ?? 0, y: -(st.leftRawY ?? 0) },
                                                     right: { x: st.rightRawX ?? 0, y: -(st.rightRawY ?? 0) } };
                                        }
                                        hoveredId: root.hoveredControl
                                        selectedId: root.selectedControl
                                        listeningId: root.effectiveListening
                                        connected: root.currentPlayer ? root.currentPlayer.connected : true
                                        interactive: true
                                        pickMode: root.remapMode
                                        showBadges: !root.remapMode
                                        leftRange: root.analog0.range ?? 95
                                        leftDeadzone: root.analog0.deadzone ?? 15
                                        rightRange: root.analog1.range ?? 95
                                        rightDeadzone: root.analog1.deadzone ?? 15
                                        tuningStick: root.tuningStick
                                        onControlClicked: function(id) { root.pickControl(id); }
                                        onControlHovered: function(id) { root.previewHovered = id; }
                                        onTuneRequested: function(stick) {
                                            if (root.remapMode) return;
                                            root.tuningStick = root.tuningStick === stick ? "" : stick;
                                        }
                                    }
                                }

                                Text {
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.bottom: parent.bottom
                                    anchors.bottomMargin: 2
                                    horizontalAlignment: Text.AlignHCenter
                                    text: {
                                        if (root.hoveredControl.length > 0) {
                                            const actionLabels = catalog.actions ?? {};
                                            if (Object.prototype.hasOwnProperty.call(actionLabels, root.hoveredControl)) {
                                                const nativeIdx = root.nativeButtonForAction(root.hoveredControl);
                                                if (nativeIdx >= 0 && root.currentPlayer) {
                                                    return catalog.actionLabel(root.currentModelId, root.hoveredControl) + " · " + ((root.currentPlayer.buttonTexts ?? [])[nativeIdx] ?? "");
                                                }
                                                return catalog.actionLabel(root.currentModelId, root.hoveredControl);
                                            }
                                        }
                                        if (root.remapMode) return qsTr("Select a control on the controller to remap it.");
                                        return qsTr("Click buttons or drag sticks to test · Click a stick badge to tune");
                                    }
                                    color: theme.muted
                                    font.pixelSize: Math.max(9, theme.fontSize - 2)
                                    elide: Text.ElideRight
                                }

                                Rectangle {
                                    id: remapBanner
                                    visible: root.remapMode
                                    z: 20
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    y: 4
                                    width: Math.min(parent.width - 12, bannerRow.implicitWidth + 20)
                                    height: 30
                                    radius: 15
                                    color: theme.withAlpha(theme.dark, 0.96)
                                    border.width: 1
                                    border.color: theme.withAlpha(theme.highlight, 0.6)
                                    opacity: root.remapMode ? 1 : 0
                                    Behavior on opacity { NumberAnimation { duration: theme.slideDuration } }

                                    RowLayout {
                                        id: bannerRow
                                        anchors.centerIn: parent
                                        spacing: 8

                                        Rectangle {
                                            width: 6
                                            height: 6
                                            radius: 3
                                            color: theme.highlight
                                            SequentialAnimation on opacity {
                                                running: root.remapMode && !root.reducedMotion
                                                loops: Animation.Infinite
                                                NumberAnimation { from: 1; to: 0.3; duration: 600 }
                                                NumberAnimation { from: 0.3; to: 1; duration: 600 }
                                            }
                                        }

                                        Text {
                                            text: {
                                                if (root.remapLabelText.length > 0 && (root.listeningControl.length > 0 || root.hotkeyCaptureActive)) {
                                                    return qsTr("Press a new key or button for %1").arg(root.remapLabelText);
                                                }
                                                return qsTr("Pick a button, then press a new key or button.");
                                            }
                                            color: theme.text
                                            font.pixelSize: Math.max(9, theme.fontSize - 2)
                                            elide: Text.ElideRight
                                        }

                                        Rectangle {
                                            width: 26
                                            height: 18
                                            radius: theme.smallRadius
                                            color: theme.alternateBase
                                            border.width: 1
                                            border.color: theme.border
                                            visible: root.wide
                                            Text {
                                                anchors.centerIn: parent
                                                text: "Esc"
                                                color: theme.muted
                                                font.pixelSize: Math.max(8, theme.fontSize - 4)
                                            }
                                        }

                                        Rectangle {
                                            width: finishText.implicitWidth + 14
                                            height: 22
                                            radius: 11
                                            color: finishMouse.pressed ? theme.accentPressed : theme.highlight
                                            Text {
                                                id: finishText
                                                anchors.centerIn: parent
                                                text: qsTr("Finish")
                                                color: theme.highlightedText
                                                font.pixelSize: Math.max(9, theme.fontSize - 2)
                                                font.bold: true
                                            }
                                            MouseArea {
                                                id: finishMouse
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                onClicked: root.finishRemap()
                                            }
                                        }
                                    }
                                }

                                Rectangle {
                                    id: tunerPopover
                                    visible: root.tuningStick.length > 0
                                    z: 25
                                    width: 236
                                    height: tunerColumn.implicitHeight + 16
                                    radius: theme.controlRadius
                                    color: theme.alternateBase
                                    border.width: 1
                                    border.color: theme.border
                                    anchors.right: parent.right
                                    anchors.bottom: parent.bottom
                                    anchors.margins: 10
                                    opacity: visible ? 1 : 0
                                    scale: visible ? 1 : 0.96
                                    Behavior on opacity { NumberAnimation { duration: root.reducedMotion ? 0 : theme.transitionDuration } }
                                    Behavior on scale { NumberAnimation { duration: root.reducedMotion ? 0 : theme.transitionDuration } }

                                    ColumnLayout {
                                        id: tunerColumn
                                        anchors.fill: parent
                                        anchors.margins: 8
                                        spacing: 4

                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: 4
                                            Text {
                                                Layout.fillWidth: true
                                                Layout.preferredWidth: 1
                                                text: root.tuningStick === "right" ? qsTr("Right Stick") : qsTr("Left Stick")
                                                color: theme.text
                                                font.pixelSize: Math.max(10, theme.fontSize - 1)
                                                font.bold: true
                                            }
                                            ControlIconButton {
                                                icon: "close"
                                                iconSize: 10
                                                buttonSize: 18
                                                toolTip: qsTr("Close stick tuning")
                                                onClicked: root.tuningStick = ""
                                            }
                                        }

                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: 4
                                            Text {
                                                Layout.fillWidth: true
                                                text: qsTr("Range")
                                                color: theme.muted
                                                font.pixelSize: Math.max(9, theme.fontSize - 2)
                                            }
                                            Text {
                                                text: qsTr("%1%").arg(root.tuningStick === "right" ? root.analog1.range : root.analog0.range)
                                                color: theme.text
                                                font.pixelSize: Math.max(9, theme.fontSize - 2)
                                                font.bold: true
                                            }
                                        }
                                        SettingsSlider {
                                            Layout.fillWidth: true
                                            from: 25
                                            to: 150
                                            stepSize: 1
                                            value: root.tuningStick === "right" ? root.analog1.range : root.analog0.range
                                            onMoved: {
                                                if (root.currentPlayer) root.currentPlayer.setAnalogRange(root.tuningStick === "right" ? 1 : 0, Math.round(value));
                                            }
                                        }

                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: 4
                                            Text {
                                                Layout.fillWidth: true
                                                text: qsTr("Deadzone")
                                                color: theme.muted
                                                font.pixelSize: Math.max(9, theme.fontSize - 2)
                                            }
                                            Text {
                                                text: qsTr("%1%").arg(root.tuningStick === "right" ? root.analog1.deadzone : root.analog0.deadzone)
                                                color: theme.text
                                                font.pixelSize: Math.max(9, theme.fontSize - 2)
                                                font.bold: true
                                            }
                                        }
                                        SettingsSlider {
                                            Layout.fillWidth: true
                                            from: 0
                                            to: 100
                                            stepSize: 1
                                            value: root.tuningStick === "right" ? root.analog1.deadzone : root.analog0.deadzone
                                            onMoved: {
                                                if (root.currentPlayer) root.currentPlayer.setAnalogDeadzone(root.tuningStick === "right" ? 1 : 0, Math.round(value));
                                            }
                                        }

                                        Text {
                                            Layout.fillWidth: true
                                            text: qsTr("Range sets how far the stick travels. Deadzone ignores small movements around the center.")
                                            color: theme.muted
                                            font.pixelSize: Math.max(8, theme.fontSize - 3)
                                            wrapMode: Text.WordWrap
                                        }
                                    }
                                }
                            }
                        }

                        Item {
                            id: kbHost
                            x: root.compact ? 0 : workArea.width - width
                            y: root.compact ? stageColumn.height + 10 : 0
                            width: root.compact ? (root.keybindsOpen ? workArea.width : 0) : workArea.kbTargetWidth
                            height: root.compact ? workArea.kbTargetHeight : workArea.height
                            clip: true
                            opacity: root.keybindsOpen ? 1 : 0

                            Behavior on width { enabled: !root.compact; NumberAnimation { duration: root.reducedMotion ? 0 : 300; easing.type: Easing.OutCubic } }
                            Behavior on height { enabled: root.compact; NumberAnimation { duration: root.reducedMotion ? 0 : 300; easing.type: Easing.OutCubic } }
                            Behavior on opacity { NumberAnimation { duration: root.reducedMotion ? 0 : theme.transitionDuration } }

                            ControllerKeybinds {
                                id: keybinds
                                x: 0
                                y: 0
                                width: root.compact ? workArea.width : Math.min(300, Math.max(292, workArea.width))
                                height: kbHost.height
                                visible: root.keybindsOpen
                                player: root.currentPlayer
                                page: hostPage
                                remapMode: root.remapMode
                                listeningId: root.listeningControl
                                selectedId: root.selectedControl
                                hoveredId: root.rowHovered
                                onRemapToggleRequested: root.toggleRemapMode()
                                onRemapRequested: function(kind, id, secondary, actionId, label) {
                                    root.beginRemap(kind, id, secondary, actionId, label);
                                }
                                onHoverControl: function(id) { root.rowHovered = id; }
                                onSelectControl: function(id) { root.selectedControl = id; }
                                onResetAllRequested: {
                                    if (root.currentPlayer) {
                                        root.currentPlayer.RestoreDefaults();
                                        root.showToast(qsTr("Buttons restored to defaults"), false);
                                    }
                                }
                                onClearAllRequested: {
                                    if (root.currentPlayer) {
                                        root.currentPlayer.ClearAll();
                                        root.showToast(qsTr("Cleared all buttons"), false);
                                    }
                                }
                                onHotkeyRemapRequested: function(group, action, actionId, label) {
                                    root.startHotkeyCapture(group, action, actionId, label);
                                }
                                onHotkeyResetRequested: function(group, action) {
                                    if (hostPage && hostPage.hotkeys) hostPage.hotkeys.resetHotkey(group, action);
                                }
                                onHotkeyClearRequested: function(group, action) {
                                    if (hostPage && hostPage.hotkeys) hostPage.hotkeys.clearHotkey(group, action);
                                }
                                onToast: function(message, error) { root.showToast(message, error); }
                            }
                        }
                    }

                    Item {
                        id: extrasArea
                        Layout.fillWidth: true
                        Layout.preferredHeight: extrasFlow.height

                        Flow {
                            id: extrasFlow
                            x: Math.max(0, (parent.width - Math.min(parent.width, childrenRect.width)) / 2)
                            y: 0
                            width: parent.width
                            spacing: 8

                            Rectangle {
                                id: vibrationPill
                                width: vibrationRow.implicitWidth + 10
                                height: 30
                                radius: 15
                                color: theme.alternateBase
                                border.width: 1
                                border.color: theme.border

                                RowLayout {
                                    id: vibrationRow
                                    anchors.centerIn: parent
                                    spacing: 5

                                    Rectangle {
                                        width: wtoggleRow.implicitWidth + 12
                                        height: 24
                                        radius: 12
                                        color: vibMouse.containsMouse ? theme.midlight : "transparent"

                                        RowLayout {
                                            id: wtoggleRow
                                            anchors.centerIn: parent
                                            spacing: 5
                                            LucideIcon {
                                                width: 14
                                                height: 14
                                                name: "vibrate"
                                                color: theme.muted
                                            }
                                            Text {
                                                text: qsTr("Vibration")
                                                color: theme.text
                                                font.pixelSize: Math.max(10, theme.fontSize - 1)
                                            }
                                            Rectangle {
                                                width: 24
                                                height: 14
                                                radius: 7
                                                color: root.currentPlayer && root.currentPlayer.vibrationEnabled ? theme.highlight : theme.dark
                                                border.width: 1
                                                border.color: root.currentPlayer && root.currentPlayer.vibrationEnabled ? theme.highlight : theme.border
                                                Rectangle {
                                                    width: 8
                                                    height: 8
                                                    radius: theme.smallRadius
                                                    anchors.verticalCenter: parent.verticalCenter
                                                    x: root.currentPlayer && root.currentPlayer.vibrationEnabled ? parent.width - width - 2 : 2
                                                    color: root.currentPlayer && root.currentPlayer.vibrationEnabled ? theme.highlightedText : theme.borderLight
                                                    Behavior on x { NumberAnimation { duration: root.reducedMotion ? 0 : theme.slideDuration; easing.type: Easing.OutBack } }
                                                }
                                            }
                                        }

                                        MouseArea {
                                            id: vibMouse
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            onClicked: {
                                                if (root.currentPlayer) root.currentPlayer.vibrationEnabled = !root.currentPlayer.vibrationEnabled;
                                            }
                                        }
                                        HoverHandler { id: vibHover }
                                        SettingsToolTip {
                                            host: root
                                            anchorItem: vibrationPill
                                            active: vibHover.hovered
                                            text: qsTr("Rumble on controller input for the active player")
                                        }
                                    }

                                    Rectangle { width: 1; height: 14; color: theme.border }

                                    ControlIconButton {
                                        icon: "settings"
                                        iconSize: 13
                                        buttonSize: 22
                                        toolTip: qsTr("Configure vibration strength, accurate vibration and HD rumble")
                                        onClicked: hostPage.openVibrationDialog()
                                    }
                                }
                            }

                            Rectangle {
                                id: gyroPill
                                width: gyroRow.implicitWidth + 10
                                height: 30
                                radius: 15
                                color: theme.alternateBase
                                border.width: 1
                                border.color: theme.border

                                RowLayout {
                                    id: gyroRow
                                    anchors.centerIn: parent
                                    spacing: 5

                                    Rectangle {
                                        width: gtoggleRow.implicitWidth + 12
                                        height: 24
                                        radius: 12
                                        color: gyroMouse.containsMouse ? theme.midlight : "transparent"

                                        RowLayout {
                                            id: gtoggleRow
                                            anchors.centerIn: parent
                                            spacing: 5
                                            LucideIcon {
                                                width: 14
                                                height: 14
                                                name: "rotate-3d"
                                                color: theme.muted
                                            }
                                            Text {
                                                text: qsTr("Gyro")
                                                color: theme.text
                                                font.pixelSize: Math.max(10, theme.fontSize - 1)
                                            }
                                            Rectangle {
                                                width: 24
                                                height: 14
                                                radius: 7
                                                color: hostPage.motionEnabled ? theme.highlight : theme.dark
                                                border.width: 1
                                                border.color: hostPage.motionEnabled ? theme.highlight : theme.border
                                                Rectangle {
                                                    width: 8
                                                    height: 8
                                                    radius: theme.smallRadius
                                                    anchors.verticalCenter: parent.verticalCenter
                                                    x: hostPage.motionEnabled ? parent.width - width - 2 : 2
                                                    color: hostPage.motionEnabled ? theme.highlightedText : theme.borderLight
                                                    Behavior on x { NumberAnimation { duration: root.reducedMotion ? 0 : theme.slideDuration; easing.type: Easing.OutBack } }
                                                }
                                            }
                                        }

                                        MouseArea {
                                            id: gyroMouse
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            onClicked: hostPage.motionEnabled = !hostPage.motionEnabled
                                        }
                                        HoverHandler { id: gyroHover }
                                        SettingsToolTip {
                                            host: root
                                            anchorItem: gyroPill
                                            active: gyroHover.hovered
                                            text: qsTr("Gyro / motion controls for the active player")
                                        }
                                    }

                                    Rectangle { width: 1; height: 14; color: theme.border }

                                    ControlIconButton {
                                        icon: "settings"
                                        iconSize: 13
                                        buttonSize: 22
                                        toolTip: qsTr("Configure motion, gyro input and touch / CemuhookUDP")
                                        onClicked: hostPage.openMotionDialog()
                                    }
                                }
                            }

                            Rectangle {
                                id: colorsPill
                                width: colorsRow.implicitWidth + 18
                                height: 30
                                radius: 15
                                color: theme.alternateBase
                                border.width: 1
                                border.color: theme.border

                                RowLayout {
                                    id: colorsRow
                                    anchors.centerIn: parent
                                    spacing: 6

                                    LucideIcon {
                                        width: 14
                                        height: 14
                                        name: "palette"
                                        color: theme.muted
                                    }
                                    Text {
                                        text: qsTr("Colors")
                                        color: theme.text
                                        font.pixelSize: Math.max(10, theme.fontSize - 1)
                                        font.bold: true
                                    }

                                    Repeater {
                                        model: root.swatchEntries()
                                        delegate: Row {
                                            required property var modelData
                                            spacing: 3
                                            Text {
                                                anchors.verticalCenter: parent.verticalCenter
                                                text: modelData.label
                                                color: theme.muted
                                                font.pixelSize: Math.max(8, theme.fontSize - 3)
                                            }
                                            Rectangle {
                                                width: 16
                                                height: 16
                                                radius: theme.smallRadius
                                                anchors.verticalCenter: parent.verticalCenter
                                                color: root.colorValues.raw[modelData.index] ?? "#888888"
                                                border.width: 1
                                                border.color: swatchMouse.containsMouse ? theme.borderLight : theme.border

                                                MouseArea {
                                                    id: swatchMouse
                                                    anchors.fill: parent
                                                    hoverEnabled: true
                                                    onClicked: root.openColorDialog(modelData.index)
                                                }
                                                HoverHandler { id: swatchHover }
                                                SettingsToolTip {
                                                    host: root
                                                    anchorItem: this.parent
                                                    active: swatchHover.hovered
                                                    text: qsTr("%1 color — click to choose").arg(modelData.label)
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            ControllerAdvancedView {
                id: advancedView
                anchors.fill: parent
                visible: root.activeView === 1
                advanced: hostPage ? hostPage.advanced : null
                controllerPage: hostPage
            }

            Rectangle {
                id: toastPopup
                z: 60
                visible: root.toastText.length > 0
                opacity: visible ? 1 : 0
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                anchors.bottomMargin: root.activeView === 0 ? 44 : 8
                width: Math.min(parent.width - 20, toastTextItem.implicitWidth + 28)
                height: 30
                radius: 15
                color: theme.withAlpha(theme.dark, 0.96)
                border.width: 1
                border.color: root.toastError ? theme.error : theme.border
                Behavior on opacity { NumberAnimation { duration: root.reducedMotion ? 0 : theme.transitionDuration } }

                Text {
                    id: toastTextItem
                    anchors.centerIn: parent
                    text: root.toastText
                    color: root.toastError ? theme.error : theme.text
                    font.pixelSize: Math.max(10, theme.fontSize - 1)
                    elide: Text.ElideRight
                }
            }
        }
    }

    ControllerSetupWizard {
        id: wizardPanel
        anchors.fill: parent
        anchors.margins: 4
        z: 80
        open: root.wizardOpen
        player: root.currentPlayer
        page: hostPage
        onClosed: root.wizardOpen = false
        onFinished: function(modelId) {
            root.wizardOpen = false;
            const model = catalog.models[modelId];
            root.showToast(qsTr("Controller set up: %1").arg(model ? model.label : modelId), false);
        }
        onToast: function(message, error) { root.showToast(message, error); }
    }
}
