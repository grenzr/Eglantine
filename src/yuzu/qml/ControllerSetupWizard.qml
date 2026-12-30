// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

Rectangle {
    id: root

    component PairingGuide: ColumnLayout {
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.leftMargin: 12
        Layout.rightMargin: 18
        spacing: 14

        Item { Layout.fillHeight: true; Layout.preferredHeight: 1 }

        Text {
            text: qsTr("%1 · Pair").arg(root.selectedModel.label)
            color: theme.highlight
            font.pixelSize: Math.max(10, theme.fontSize - 1)
            font.bold: true
        }
        Text {
            Layout.fillWidth: true
            Layout.bottomMargin: 8
            text: root.guide.title
            color: theme.text
            font.pixelSize: theme.fontSize + 5
            font.bold: true
            wrapMode: Text.Wrap
        }

        Repeater {
            model: root.guide.steps
            delegate: RowLayout {
                required property var modelData
                required property int index
                Layout.fillWidth: true
                Layout.topMargin: index === 0 ? 0 : 12
                spacing: 12
                Rectangle {
                    width: 20
                    height: 20
                    radius: theme.panelRadius
                    color: theme.withAlpha(theme.highlight, 0.12)
                    border.width: 1
                    border.color: theme.highlight
                    Text {
                        anchors.fill: parent
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        text: index + 1
                        color: theme.highlight
                        font.pixelSize: 10
                        font.bold: true
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 1
                    Text {
                        Layout.fillWidth: true
                        text: modelData.title
                        color: theme.text
                        font.pixelSize: Math.max(10, theme.fontSize - 1)
                        font.bold: true
                        wrapMode: Text.WordWrap
                    }
                    Text {
                        Layout.fillWidth: true
                        text: modelData.detail
                        color: theme.muted
                        font.pixelSize: Math.max(9, theme.fontSize - 2)
                        wrapMode: Text.WordWrap
                    }
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.topMargin: 10
            implicitHeight: tipText.implicitHeight + 12
            radius: theme.compactRadius
            color: theme.alternateBase
            border.width: 1
            border.color: theme.border
            Text {
                id: tipText
                anchors.fill: parent
                anchors.margins: 6
                text: root.guide.tip
                color: theme.muted
                font.pixelSize: Math.max(9, theme.fontSize - 2)
                wrapMode: Text.WordWrap
            }
        }

        Item { Layout.fillHeight: true; Layout.preferredHeight: 1 }
    }

    ControllerCatalog {
        id: catalog
        cButtonPlayer: root.open && root.selectedModel.family === "switch2"
                       && root.selectedModel.actions.includes("c") ? root.player : null
    }

    property bool open: false
    property var player: null
    property var page: null
    property string selectedModelId: "pro"
    property string chosenDeviceKey: ""
    property bool startedScan: false
    property bool searchingAgain: false
    property bool previewActive: false
    property bool pairJoined: true
    property int currentStep: 0
    property int stepDirection: 1
    property var testedHistory: []
    property var detectedButtons: ({})
    property var pressedLast: ({})
    property var sticksLast: ({ left: false, right: false })
    property int nextHistoryEntry: 0
    property int deviceRevision: 0
    property var localPressed: ({})
    signal finished(string modelId)
    signal closed()
    signal toast(string message, bool error)

    readonly property var selectedModel: catalog.models[selectedModelId] ?? catalog.models.pro
    readonly property bool isSwitch2: selectedModel.family === "switch2"
    readonly property bool isJoyCon2: selectedModelId === "jc2pair" || selectedModelId === "jc2l" || selectedModelId === "jc2r"
    readonly property var models: player ? player.models : []
    readonly property var guide: guideFor(selectedModelId)
    readonly property bool scanning: page && page.advanced ? page.advanced.sw2Scanning : false
    readonly property int scanRemaining: page && page.advanced ? page.advanced.sw2ScanRemainingSeconds : 0
    readonly property string scanBadge: page && page.advanced ? page.advanced.sw2ScannerBadge : ""
    readonly property string scanStatus: page && page.advanced ? page.advanced.sw2StatusText : ""
    readonly property int scanMode: page && page.advanced && page.advanced.sw2Settings ? (page.advanced.sw2Settings.bleScanMode ?? 0) : 0
    readonly property var foundDevice: findDevice()
    readonly property string scanState: (searchingAgain && scanning) ? "searching"
                                         : (foundDevice ? "found" : (scanning ? "searching" : "idle"))
    readonly property string nextLabel: {
        if (currentStep === 0) return qsTr("Continue");
        if (currentStep === 1) {
            if (isSwitch2) {
                return foundDevice ? qsTr("Continue")
                                   : (scanning ? qsTr("Skip search") : qsTr("Continue to test"));
            }
            if (selectedModel.family === "handheld" || selectedModel.family === "legacy") {
                return qsTr("Continue to test");
            }
            return qsTr("It's paired — test it");
        }
        return qsTr("Use this controller");
    }
    readonly property string footnote: {
        if (currentStep === 0) return qsTr("This sets up %1. Nothing changes until you finish.").arg(player ? player.playerName : "");
        if (currentStep === 1) {
            return isSwitch2 ? qsTr("Scanning uses the native Switch 2 BLE / USB driver.")
                             : qsTr("The animation shows where to press on the controller.");
        }
        return qsTr("Fine-tune Range, Deadzone and keybinds on the Controls page afterwards.");
    }
    readonly property var livePressed: catalog.liveButtons(selectedModelId, player?.liveState)
    visible: open || opacity > 0
    opacity: open ? 1 : 0
    scale: open ? 1 : 0.985
    transformOrigin: Item.Center
    color: theme.base
    radius: theme.controlRadius
    border.width: 1
    border.color: theme.border
    clip: true

    Behavior on opacity { NumberAnimation { duration: theme.transitionDuration; easing.type: Easing.OutCubic } }
    Behavior on scale { NumberAnimation { duration: theme.transitionDuration; easing.type: Easing.OutCubic } }

    onOpenChanged: {
        if (open) {
            if (!catalog.models[selectedModelId] || !player) {
                selectedModelId = "pro";
            }
            currentStep = 0;
            stepDirection = 1;
            chosenDeviceKey = "";
            startedScan = false;
            searchingAgain = false;
            previewActive = false;
            testedHistory = [];
            detectedButtons = ({});
            pressedLast = ({});
            sticksLast = ({ left: false, right: false });
            nextHistoryEntry = 0;
            localPressed = ({});
            const candidate = player ? player.modelId : "pro";
            const available = models;
            let found = false;
            for (const m of available) {
                if (m.id === candidate) { selectedModelId = candidate; found = true; break; }
            }
            if (!found && available.length) {
                selectedModelId = available[0].id;
            }
        } else {
            stopScanIfNeeded();
            cancelPreview();
        }
    }
    Component.onDestruction: {
        stopScanIfNeeded();
        cancelPreview();
    }
    onScanningChanged: {
        if (!scanning) {
            searchingAgain = false;
        }
    }
    onCurrentStepChanged: {
        stepContent.opacity = 0.25;
        stepContent.x = 16 * stepDirection;
        stepFade.restart();
    }
    Timer {
        id: stepFade
        interval: 0
        onTriggered: {
            stepContent.opacity = 1;
            stepContent.x = 0;
        }
    }

    function guideFor(id) {
        const model = catalog.models[id] ?? catalog.models.pro;
        const sw2 = model.family === "switch2";
        const g = { family: model.family, title: "", caption: "", steps: [], tip: "", sync: [], leds: [], float: false };
        if (model.family === "legacy") {
            g.title = qsTr("Connect your %1").arg(model.label);
            g.caption = qsTr("Legacy layout handled by the classic controller driver");
            g.steps = [
                { title: qsTr("Connect the controller"), detail: qsTr("Plug in the adapter or connect it over Bluetooth using your computer's settings.") },
                { title: qsTr("Refresh the device list"), detail: qsTr("Select the device above, or keep your current mappings.") },
                { title: qsTr("Test the inputs"), detail: qsTr("Press buttons on the next step to confirm the mapping.") }
            ];
            g.tip = qsTr("Enable All Controllers in Advanced keeps legacy models in the Type list.");
            return g;
        }
        if (id === "handheld") {
            g.title = qsTr("Handheld needs no pairing");
            g.caption = qsTr("Built-in controls are always ready");
            g.steps = [
                { title: qsTr("Nothing to pair"), detail: qsTr("Handheld mode uses the console's built-in controls and screen. It is always ready to go.") },
                { title: qsTr("Detach wireless Joy-Cons first"), detail: qsTr("If you want to use Joy-Cons wirelessly, set up Dual Joycons instead.") },
                { title: qsTr("Test the buttons and sticks next"), detail: qsTr("These controls stay tied to the console for this player.") }
            ];
            g.tip = qsTr("Handheld mode is meant for one player. Docked players keep their own controllers.");
            g.float = true;
            return g;
        }
        if (sw2 && id === "nso_gc") {
            g.title = qsTr("Pair the NSO GameCube Controller");
            g.caption = qsTr("SYNC button pulses · player LED lights up");
            g.steps = [
                { title: qsTr("Wireless NSO controller"), detail: qsTr("Press and hold SYNC for at least one second. The player LED stays lit once it is paired.") },
                { title: qsTr("USB-C pairing"), detail: qsTr("Or connect the controller to this PC with its USB-C cable and press any button to power it on.") },
                { title: qsTr("Wired GameCube controllers"), detail: qsTr("Plug both USB plugs of the GameCube Controller Adapter into this PC, connect the controller, then press any button.") }
            ];
            g.tip = qsTr("Wired GameCube controllers need the adapter; wireless NSO controllers pair over Bluetooth or USB-C.");
            g.sync = [[0, -116]];
            g.leds = [[-10.5, -54], [-3.5, -54], [3.5, -54], [10.5, -54]];
            return g;
        }
        if (id === "gc") {
            g.title = qsTr("Connect your GameCube Controller");
            g.caption = qsTr("Adapter port 1 pulses · player LEDs blink in turn");
            g.steps = [
                { title: qsTr("Plug in the adapter"), detail: qsTr("Connect the GameCube adapter to a USB port. Its port light turns on when it has power.") },
                { title: qsTr("Press Start on port 1"), detail: qsTr("Wait for one short buzz from the rumble motor — that means the adapter has recognized the controller.") },
                { title: qsTr("Hold X + Y if nothing happens"), detail: qsTr("Some adapters switch to Switch mode when X + Y are held while plugging in. Try that if the controller stays silent.") }
            ];
            g.tip = qsTr("Original controllers and WaveBirds both work through the adapter.");
            g.sync = [[0, -116]];
            g.leds = [[-10.5, -54], [-3.5, -54], [3.5, -54], [10.5, -54]];
            return g;
        }
        if (sw2 && id === "jc2pair") {
            g.title = qsTr("Pair both Joy-Con 2 controllers");
            g.caption = qsTr("SYNC buttons pulse · LEDs blink on each Joy-Con 2");
            g.steps = [
                { title: qsTr("Put both Joy-Con 2 in pairing mode"), detail: qsTr("Press and hold SYNC on the side rail of each Joy-Con 2 for at least one second — the LEDs start blinking. The − button marks the left and + marks the right.") },
                { title: qsTr("Keep them together as a pair"), detail: qsTr("Press L + R (or ZL + ZR) together on the two Joy-Cons for a two-handed grip, or hold SL + SR on each for sideways play.") },
                { title: qsTr("Wait for the scan"), detail: qsTr("Eglantine lists the pair as Joy-Con 2 (Pair) once the native scan finds it.") }
            ];
            g.tip = qsTr("Use Split Joy-Con 2 here if the halves were paired separately or to use them individually.");
            g.sync = [[-23, 60], [23, 60]];
            g.leds = [[-52, 106], [-44, 106], [-36, 106], [-28, 106], [28, 106], [36, 106], [44, 106], [52, 106]];
            return g;
        }
        if (id === "jc_dual") {
            g.title = qsTr("Pair both Joy-Cons");
            g.caption = qsTr("Rail buttons pulse · LEDs on each Joy-Con blink");
            g.steps = [
                { title: qsTr("Slide them on — or hold them"), detail: qsTr("Slide both Joy-Cons onto a Joy-Con grip, or hold one in each hand.") },
                { title: qsTr("Press Sync on each Joy-Con"), detail: qsTr("It's the small round button between SL and SR on the rail. Each LED blinks while it waits.") },
                { title: qsTr("Press L + R together"), detail: qsTr("Holding the shoulder buttons on both sides confirms them as one controller for this player.") }
            ];
            g.tip = qsTr("Playing with one Joy-Con each? Set up Left Joycon and Right Joycon separately instead.");
            g.sync = [[-23, 60], [23, 60]];
            g.leds = [[-52, 106], [-44, 106], [-36, 106], [-28, 106], [28, 106], [36, 106], [44, 106], [52, 106]];
            return g;
        }
        if (id === "jc_left" || id === "jc_right" || id === "jc2l" || id === "jc2r") {
            const left = id === "jc_left" || id === "jc2l";
            const side = left ? qsTr("left") : qsTr("right");
            const railX = left ? 155 : -155;
            g.title = sw2 ? qsTr("Pair your Joy-Con 2 (%1)").arg(left ? "L" : "R") : qsTr("Pair your %1 Joycon").arg(side);
            g.caption = qsTr("Sync button on the rail pulses · LEDs blink in turn");
            g.steps = [
                { title: qsTr("Press the Sync button on the rail"), detail: qsTr("It's the small round button between SL and SR. The player LEDs blink while it waits to pair.") },
                { title: qsTr("Hold it sideways and press SL + SR"), detail: qsTr("Turn the Joy-Con so the stick sits under your %1 thumb, then squeeze the rail buttons with your other hand.").arg(side) },
                { title: qsTr("Wait for the LED to stay lit"), detail: qsTr("One solid light means it's paired to this player.") }
            ];
            g.tip = sw2 ? qsTr("Use Split Joy-Con 2 here if the two halves were paired together.")
                        : qsTr("Pair the other Joycon too for two-handed play.");
            g.sync = [[railX, 19]];
            g.leds = [[railX, -36], [railX, -24], [railX, -12], [railX, 0]];
            return g;
        }
        if (sw2) {
            g.title = qsTr("Put Pro Controller 2 in pairing mode");
            g.caption = qsTr("SYNC button pulses · player LEDs blink in turn");
            g.steps = [
                { title: qsTr("Press and hold the SYNC button"), detail: qsTr("It sits on the top edge next to the USB-C port. Hold it for at least one second — the player LEDs light up in turn, then release.") },
                { title: qsTr("Or pair over USB-C"), detail: qsTr("Plug the controller into this PC with a USB-C data cable and press any button (such as A) to power it on and pair it.") },
                { title: qsTr("Wait for Eglantine to find it"), detail: qsTr("The scan searches over Bluetooth and USB for up to 45 s. In auto-stop mode it ends as soon as the controller connects.") }
            ];
            g.tip = qsTr("One player LED stays lit once the controller is paired. Keep the controller close to your PC while scanning.");
        } else {
            g.title = qsTr("Put your Pro Controller in pairing mode");
            g.caption = qsTr("Sync button pulses · player LEDs blink in turn");
            g.steps = [
                { title: qsTr("Press the Sync button"), detail: qsTr("It's on the top edge, next to the USB-C port. The player LEDs start blinking.") },
                { title: qsTr("Let Eglantine find it"), detail: qsTr("Keep the controller close. It appears under Device above as soon as it connects.") },
                { title: qsTr("Press any button to confirm"), detail: qsTr("The first player LED stays lit once the controller is paired to this player.") }
            ];
            g.tip = qsTr("A USB-C cable works too — plug in and skip pairing entirely.");
        }
        g.sync = [[0, -130]];
        g.leds = [[-15, 56], [-5, 56], [5, 56], [15, 56]];
        return g;
    }

    function wizardColors(modelId) {
        const id = modelId || root.selectedModelId;
        const defaults = catalog.defaultColorsFor(id);
        const idx = root.player && root.player.playerIndex >= 0 ? root.player.playerIndex : 0;
        const adv = root.page ? root.page.advanced : null;
        let c = defaults;
        if (adv) {
            if (typeof adv.playerColorAt === "function") {
                const rev = adv.playerColorsRevision;
                c = [adv.playerColorAt(idx, 0), adv.playerColorAt(idx, 1),
                     adv.playerColorAt(idx, 2), adv.playerColorAt(idx, 3)];
            } else {
                const list = adv.playerColors ?? [];
                const arr = list.length ? list[idx < list.length ? idx : 0] : null;
                if (arr && arr.length === 4) c = arr;
            }
            if (catalog.isDefaultColors(c)) c = defaults;
        }
        return { lBody: c[0], lBtn: c[1], rBody: c[2], rBtn: c[3] };
    }

    function requiredPopup() {
        return root;
    }

    function startScanIfNeeded() {
        if (!isSwitch2 || !page || !page.advanced) return;
        if (scanning) {
            page.advanced.restartSw2Scan();
        } else {
            page.advanced.toggleSw2Scan();
            startedScan = true;
        }
    }

    function stopScanIfNeeded() {
        if (startedScan && page && page.advanced && page.advanced.sw2Scanning) {
            page.advanced.toggleSw2Scan();
        }
        startedScan = false;
        searchingAgain = false;
    }

    function kindsCompatible(a, b) {
        const pairs = [
            ["pro", "pro2"], ["jc_dual", "jc2pair"], ["jc_left", "jc2l"],
            ["jc_right", "jc2r"], ["gc", "nso_gc"]
        ];
        return pairs.some(([x, y]) => (a === x && b === y) || (a === y && b === x));
    }

    function modelAvailable(id) {
        const list = root.models ?? [];
        for (let i = 0; i < list.length; ++i) {
            if (list[i].id === id) return true;
        }
        return false;
    }

    function availableDevices() {
        const result = [];
        const seen = {};
        const add = (d) => {
            if (!d || d.group !== "Switch 2") return;
            const dedupe = `${d.kind ?? ""}:${d.port ?? -1}`;
            if (seen[dedupe]) return;
            seen[dedupe] = true;
            result.push(d);
        };
        const playerDevices = player ? (player.devices ?? []) : [];
        for (const d of playerDevices) add(d);
        const advanced = page ? page.advanced : null;
        if (advanced && advanced.sw2Devices) {
            for (const d of advanced.sw2Devices) add(d);
        }
        return result;
    }

    function findDevice() {
        if (!player && !page) return null;
        const rev = root.deviceRevision;
        const devices = root.availableDevices();
        let compatible = null;
        let fallback = null;
        for (let i = 0; i < devices.length; ++i) {
            const d = devices[i];
            if (d.group !== "Switch 2") continue;
            if (d.kind === root.selectedModelId) {
                return { device: d, index: i };
            }
            if (!compatible && root.kindsCompatible(d.kind, root.selectedModelId)) {
                compatible = { device: d, index: i };
            }
            if (!fallback) {
                fallback = { device: d, index: i };
            }
        }
        if (chosenDeviceKey.length) {
            for (let i = 0; i < devices.length; ++i) {
                if (devices[i].key === chosenDeviceKey) {
                    return { device: devices[i], index: i };
                }
            }
        }
        return compatible ?? fallback;
    }

    function adoptFoundDevice() {
        const found = root.foundDevice;
        if (!found || !found.device) return;
        const kind = found.device.kind ?? "";
        if (kind.length > 0 && kind !== root.selectedModelId && root.modelAvailable(kind)) {
            root.selectedModelId = kind;
        }
        if (root.chosenDeviceKey.length === 0) {
            root.chosenDeviceKey = found.device.key;
        }
    }

    function chooseDiscovered(index) {
        const devices = root.availableDevices();
        if (index < 0 || index >= devices.length) return;
        chosenDeviceKey = devices[index].key;
    }

    function scanDevices() {
        if (!player && !page) return [];
        const rev = root.deviceRevision;
        const result = [];
        const devices = root.availableDevices();
        for (let i = 0; i < devices.length; ++i) {
            result.push({ device: devices[i], index: i });
        }
        return result;
    }

    function deviceMeta(device) {
        if (!device) return "";
        return device.text ?? "";
    }

    function mergedPressed() {
        const out = {};
        const live = livePressed;
        for (const k in live) out[k] = true;
        for (const k in localPressed) out[k] = true;
        return out;
    }

    function appendHistory(actionId, label) {
        const entry = ({ entryId: nextHistoryEntry, actionId: actionId, label: label });
        nextHistoryEntry++;
        const next = testedHistory.slice();
        next.push(entry);
        if (next.length > 120) {
            next.splice(0, next.length - 120);
        }
        testedHistory = next;
    }

    function recordTested(id) {
        if (!id || id.length === 0) return;
        if (!(catalog.models[selectedModelId]?.actions ?? []).includes(id)) return;
        if (!root.detectedButtons[id]) {
            const next = Object.assign({}, root.detectedButtons);
            next[id] = true;
            root.detectedButtons = next;
        }
        root.appendHistory(id, catalog.actionLabel(selectedModelId, id));
    }

    function selectedModelIndex() {
        if (!player) return -1;
        const list = player.models ?? [];
        for (let i = 0; i < list.length; ++i) {
            if (list[i].id === selectedModelId) return i;
        }
        return list.length > 0 ? 0 : -1;
    }

    function beginPreviewForTest() {
        if (!player || previewActive) return;
        const modelIdx = selectedModelIndex();
        if (modelIdx < 0) return;
        let deviceIdx = -1;
        if (isSwitch2) {
            const devices = player.devices ?? [];
            if (chosenDeviceKey.length > 0) {
                for (let i = 0; i < devices.length; ++i) {
                    if (devices[i].key === chosenDeviceKey) { deviceIdx = i; break; }
                }
            }
            if (deviceIdx < 0) {
                const f = findDevice();
                if (f && f.device && player) {
                    const playerDevices = player.devices ?? [];
                    for (let i = 0; i < playerDevices.length; ++i) {
                        if (playerDevices[i].key === f.device.key) {
                            deviceIdx = i;
                            break;
                        }
                    }
                }
            }
        }
        if (player.beginSetupPreview(modelIdx, deviceIdx)) {
            previewActive = true;
        }
    }

    function cancelPreview() {
        if (previewActive && player) {
            player.finishSetupPreview(false);
        }
        previewActive = false;
        testedHistory = [];
        detectedButtons = ({});
        pressedLast = ({});
        sticksLast = ({ left: false, right: false });
        localPressed = ({});
        managedTimer.stop();
    }

    function stepTo(nextStep, direction) {
        if (nextStep === currentStep) return;
        if (currentStep === 2) {
            cancelPreview();
        }
        if (currentStep === 1 && nextStep !== 1) {
            stopScanIfNeeded();
        }
        stepDirection = direction >= 0 ? 1 : -1;
        currentStep = nextStep;
        if (currentStep === 1) {
            adoptFoundDevice();
            if (isSwitch2) {
                startScanIfNeeded();
            }
        }
        if (currentStep === 2) {
            testedHistory = [];
            detectedButtons = ({});
            pressedLast = ({});
            sticksLast = ({ left: false, right: false });
            nextHistoryEntry = 0;
            beginPreviewForTest();
        }
        managedTimer.mode = currentStep;
    }

    function closeWizard() {
        stopScanIfNeeded();
        cancelPreview();
        closed();
    }

    function applyController() {
        if (!player) return;
        if (!previewActive) {
            beginPreviewForTest();
        }
        if (previewActive) {
            player.finishSetupPreview(true);
            previewActive = false;
        } else {
            const idx = selectedModelIndex();
            if (idx >= 0) {
                player.setModel(idx);
                player.setConnected(true);
            }
        }
        stopScanIfNeeded();
        finished(selectedModelId);
    }

    Timer {
        id: managedTimer
        property int mode: 0
        interval: mode === 2 ? 16 : 120
        repeat: true
        running: root.open && (mode === 2 || (mode === 1 && root.isSwitch2))
        onTriggered: {
            if (mode === 2) {
                root.sampleTestInput();
            } else if (mode === 1 && root.isSwitch2) {
                root.deviceRevision++;
                root.adoptFoundDevice();
            }
        }
    }

    function sampleTestInput() {
        const current = root.livePressed;
        const prev = root.pressedLast ?? {};
        for (const id in current) {
            if (current[id] && !prev[id]) root.recordTested(id);
        }
        root.pressedLast = Object.assign({}, current);
        const st = root.player ? root.player.liveState : null;
        const leftStick = !!st && st.buttons !== undefined
                          && (Math.abs(st.leftX ?? 0) > 0.18 || Math.abs(st.leftY ?? 0) > 0.18);
        const rightStick = !!st && st.buttons !== undefined
                           && (Math.abs(st.rightX ?? 0) > 0.18 || Math.abs(st.rightY ?? 0) > 0.18);
        const prevSticks = root.sticksLast ?? {};
        if (leftStick && !prevSticks.left) root.appendHistory("stick-left", qsTr("Left Stick"));
        if (rightStick && !prevSticks.right) root.appendHistory("stick-right", qsTr("Right Stick"));
        root.sticksLast = { left: leftStick, right: rightStick };
    }

    Connections {
        target: root.player
        function onSelectionChanged() {
            root.deviceRevision++;
            if (root.open && root.currentStep === 1) {
                root.adoptFoundDevice();
            }
        }
        function onPreviewChanged() {
            if (root.open && root.currentStep === 2) {
                root.sampleTestInput();
            }
        }
    }

    Keys.onPressed: function(event) {
        if (!root.open) return;
        if (event.key === Qt.Key_Escape) {
            root.closeWizard();
            event.accepted = true;
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 14
        spacing: 8

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Text {
                text: qsTr("Controller Setup")
                color: theme.text
                font.pixelSize: theme.fontSize + 4
                font.bold: true
            }

            Row {
                spacing: 4
                Repeater {
                    model: 3
                    delegate: Rectangle {
                        required property int index
                        width: index === root.currentStep ? 18 : 6
                        height: 6
                        radius: 3
                        color: index <= root.currentStep ? theme.highlight : theme.border
                        Behavior on width { NumberAnimation { duration: theme.transitionDuration } }
                        Behavior on color { ColorAnimation { duration: theme.transitionDuration } }
                    }
                }
            }

            Text {
                text: qsTr("Step %1 of 3 · %2").arg(root.currentStep + 1)
                      .arg(root.currentStep === 0 ? qsTr("Choose") : (root.currentStep === 1 ? qsTr("Pair") : qsTr("Test")))
                color: theme.muted
                font.pixelSize: Math.max(10, theme.fontSize - 1)
            }

            Item { Layout.fillWidth: true; Layout.preferredWidth: 1 }

            ControlIconButton {
                icon: "close"
                buttonSize: 26
                toolTip: qsTr("Close setup")
                onClicked: root.closeWizard()
            }
        }

        Item {
            id: stepHost
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true

            Item {
                id: stepContent
                width: parent.width
                height: parent.height
                x: 0
                opacity: 1
                Behavior on x { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }
                Behavior on opacity { NumberAnimation { duration: theme.transitionDuration } }

                Item {
                    anchors.fill: parent
                    visible: root.currentStep === 0

                    ColumnLayout {
                        anchors.fill: parent
                        spacing: 8

                        Text {
                            text: qsTr("Which controller are you setting up for %1?").arg(root.player ? root.player.playerName : "")
                            color: theme.text
                            font.pixelSize: theme.fontSize + 5
                            font.bold: true
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                        }

                        Text {
                            Layout.fillWidth: true
                            text: qsTr("Switch 2 controllers are found with a live Bluetooth / USB scan. Switch 1 controllers pair with the classic sync guides. Everything can be tested before it is applied.")
                            color: theme.muted
                            font.pixelSize: theme.fontSize
                            wrapMode: Text.WordWrap
                        }

                        Flickable {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            contentWidth: width
                            contentHeight: cardsGrid.height + 8
                            boundsBehavior: Flickable.StopAtBounds
                            C.ScrollBar.vertical: C.ScrollBar {}

                            Flow {
                                id: cardsGrid
                                width: parent.width - 6
                                spacing: 8

                                Repeater {
                                    model: root.models
                                    delegate: Rectangle {
                                        id: modelCard
                                        required property var modelData
                                        readonly property bool selected: root.selectedModelId === modelData.id
                                        readonly property int columns: cardsGrid.width >= 980 ? 4 : (cardsGrid.width >= 540 ? 3 : 2)
                                        width: Math.max(112, (cardsGrid.width - cardsGrid.spacing * (columns - 1)) / columns)
                                        height: columns >= 4 ? 128 : 148
                                        radius: theme.controlRadius
                                        color: selected ? theme.button : (cardMouse.containsMouse ? theme.midlight : theme.alternateBase)
                                        border.width: selected ? 2 : 1
                                        border.color: selected ? theme.highlight : (cardMouse.containsMouse ? theme.borderLight : theme.border)

                                        Column {
                                            anchors.fill: parent
                                            anchors.margins: 7
                                            spacing: 3

                                            Item {
                                                width: parent.width
                                                height: modelCard.columns >= 4 ? 58 : 74

                                                ControllerCanvas {
                                                    anchors.fill: parent
                                                    variant: catalog.models[modelCard.modelData.id]?.variant ?? "Pro Controller"
                                                    colors: root.wizardColors(modelCard.modelData.id)
                                                    connected: true
                                                    interactive: false
                                                    showBadges: false
                                                }

                                                Rectangle {
                                                    x: 2
                                                    y: 2
                                                    radius: theme.smallRadius
                                                    color: modelCard.modelData.family === "switch2" ? theme.withAlpha(theme.highlight, 0.14) : theme.dark
                                                    implicitWidth: familyText.implicitWidth + 10
                                                    implicitHeight: familyText.implicitHeight + 4
                                                    Text {
                                                        id: familyText
                                                        anchors.centerIn: parent
                                                        text: {
                                                            const f = modelCard.modelData.family;
                                                            return f === "switch2" ? qsTr("Switch 2") : (f === "handheld" ? qsTr("Handheld") : (f === "legacy" ? qsTr("Legacy") : qsTr("Switch 1")));
                                                        }
                                                        color: modelCard.modelData.family === "switch2" ? theme.highlight : theme.muted
                                                        font.pixelSize: Math.max(8, theme.fontSize - 3)
                                                    }
                                                }
                                            }

                                            RowLayout {
                                                width: parent.width
                                                spacing: 4
                                                Text {
                                                    Layout.fillWidth: true
                                                    Layout.preferredWidth: 1
                                                    text: modelCard.modelData.text
                                                    color: theme.text
                                                    font.pixelSize: Math.max(10, theme.fontSize - 1)
                                                    font.bold: true
                                                    elide: Text.ElideRight
                                                }
                                                Rectangle {
                                                    width: 14
                                                    height: 14
                                                    radius: 7
                                                    color: modelCard.selected ? theme.highlight : "transparent"
                                                    border.width: 1
                                                    border.color: modelCard.selected ? theme.highlight : theme.border
                                                    LucideIcon {
                                                        anchors.centerIn: parent
                                                        visible: modelCard.selected
                                                        width: 10
                                                        height: 10
                                                        name: "check"
                                                        color: theme.highlightedText
                                                        strokeWidth: 3
                                                    }
                                                }
                                            }

                                            Text {
                                                width: parent.width
                                                text: modelCard.modelData.note ?? ""
                                                color: theme.muted
                                                font.pixelSize: Math.max(8, theme.fontSize - 3)
                                                elide: Text.ElideRight
                                            }
                                        }

                                        MouseArea {
                                            id: cardMouse
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            onClicked: {
                                                if (root.selectedModelId !== modelCard.modelData.id) {
                                                    root.selectedModelId = modelCard.modelData.id;
                                                    root.chosenDeviceKey = "";
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                Item {
                    anchors.fill: parent
                    visible: root.currentStep === 1

                    RowLayout {
                        anchors.fill: parent
                        spacing: 12
                        visible: root.isSwitch2

                        Rectangle {
                            Layout.preferredWidth: Math.min(400, parent.width * 0.45)
                            Layout.fillHeight: true
                            radius: theme.controlRadius
                            color: theme.alternateBase
                            border.width: 1
                            border.color: theme.border

                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: 12
                                spacing: 6

                                Item {
                                    Layout.alignment: Qt.AlignHCenter
                                    width: 140
                                    height: 140

                                    Rectangle {
                                        id: orbit
                                        anchors.centerIn: parent
                                        width: 104
                                        height: 104
                                        radius: 52
                                        color: "transparent"
                                        border.width: 1
                                        border.color: root.scanState === "found" ? theme.success : theme.highlight
                                        opacity: 0.45
                                        RotationAnimation on rotation {
                                            running: root.scanState === "searching"
                                            loops: Animation.Infinite
                                            from: 0; to: 360; duration: 2600
                                        }
                                        Rectangle {
                                            x: parent.width / 2 - 3
                                            y: -3
                                            width: 7; height: 7; radius: 3.5
                                            color: root.scanState === "found" ? theme.success : theme.highlight
                                        }
                                    }
                                    Repeater {
                                        model: 3
                                        delegate: Rectangle {
                                            id: radarRing
                                            required property int index
                                            anchors.centerIn: parent
                                            width: 56 + index * 34
                                            height: width
                                            radius: width / 2
                                            color: "transparent"
                                            border.width: 1
                                            border.color: root.scanState === "found" ? theme.success : theme.highlight
                                            opacity: root.scanState === "found" ? 0.55
                                                     : (root.scanState === "searching" ? 0.28 : 0.16)

                                            Rectangle {
                                                anchors.fill: parent
                                                radius: parent.radius
                                                color: "transparent"
                                                border.width: 1
                                                border.color: radarRing.border.color
                                                visible: root.scanState === "searching"
                                                SequentialAnimation on opacity {
                                                    running: root.scanState === "searching"
                                                    loops: Animation.Infinite
                                                    PauseAnimation { duration: radarRing.index * 350 }
                                                    NumberAnimation {
                                                        from: 0.0; to: 0.85; duration: 350
                                                        easing.type: Easing.OutQuad
                                                    }
                                                    NumberAnimation {
                                                        from: 0.85; to: 0.0; duration: 1100
                                                        easing.type: Easing.InQuad
                                                    }
                                                    PauseAnimation { duration: 950 - radarRing.index * 350 }
                                                }
                                            }
                                        }
                                    }
                                    Rectangle {
                                        anchors.centerIn: parent
                                        width: 30; height: 30; radius: 15
                                        color: root.scanState === "found" ? theme.success : theme.highlight
                                        opacity: 0.85
                                        LucideIcon {
                                            anchors.centerIn: parent
                                            visible: root.scanState === "found"
                                            width: 18
                                            height: 18
                                            name: "check"
                                            color: theme.onSuccess
                                            strokeWidth: 3
                                        }
                                    }
                                }

                                Text {
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignHCenter
                                    text: root.scanState === "found" ? qsTr("Paired — %1").arg(root.foundDevice ? root.foundDevice.device.display : "")
                                          : (root.scanState === "searching" ? qsTr("Searching for controllers…") : qsTr("No controller found yet"))
                                    color: theme.text
                                    font.pixelSize: theme.fontSize + 1
                                    font.bold: true
                                    wrapMode: Text.Wrap
                                }

                                Text {
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignHCenter
                                    text: {
                                        if (root.scanState === "found") return root.foundDevice ? root.foundDevice.device.text : "";
                                        if (root.scanState === "searching") {
                                            const modeLabel = root.scanMode === 0 ? qsTr("stops after controllers connect")
                                                            : (root.scanMode === 1 ? qsTr("always searching") : qsTr("manual search"));
                                            if (root.scanRemaining > 0) return qsTr("%1s remaining · %2").arg(root.scanRemaining).arg(modeLabel);
                                            return qsTr("Scanning · %1").arg(modeLabel);
                                        }
                                        return qsTr("The scan stopped. Put the controller in pairing mode and search again, or continue to test anyway.");
                                    }
                                    color: theme.muted
                                    font.pixelSize: Math.max(9, theme.fontSize - 2)
                                    wrapMode: Text.WordWrap
                                }

                                Rectangle {
                                    Layout.fillWidth: true
                                    implicitHeight: 6
                                    radius: 3
                                    color: theme.border
                                    Rectangle {
                                        width: root.scanState === "found" ? parent.width
                                             : (root.scanState === "searching" && root.scanRemaining > 0
                                                ? parent.width * Math.max(0.04, Math.min(1, 1 - root.scanRemaining / 45))
                                                : (root.scanState === "searching" ? parent.width * 0.35 : 0))
                                        height: parent.height
                                        radius: 3
                                        color: root.scanState === "found" ? theme.success : theme.highlight
                                        Behavior on width { NumberAnimation { duration: 240 } }
                                    }
                                }

                                SettingsCheckBox {
                                    Layout.fillWidth: true
                                    visible: root.isSwitch2
                                    text: qsTr("Bond this controller to this PC (replaces its Switch 2 console bond)")
                                    toolTip: qsTr("Stores this PC's Bluetooth address in the controller so later presses reconnect without SYNC. Only use while the controller is in SYNC pairing mode; it replaces the controller's bond to a Switch 2 console.")
                                    checked: root.page && root.page.advanced && root.page.advanced.sw2Settings
                                             ? (root.page.advanced.sw2Settings.bondToHost ?? false) : false
                                    onToggled: {
                                        if (root.page && root.page.advanced) {
                                            root.page.advanced.setSw2Bool("bondToHost", checked);
                                        }
                                    }
                                }

                                RowLayout {
                                    Layout.alignment: Qt.AlignHCenter
                                    spacing: 6

                                    SettingsButton {
                                        visible: root.scanState !== "searching"
                                        text: qsTr("Search again")
                                        onClicked: {
                                            root.searchingAgain = true;
                                            root.startedScan = true;
                                            root.page.advanced.restartSw2Scan();
                                        }
                                    }

                                    SettingsButton {
                                        visible: root.isJoyCon2
                                        text: root.pairJoined ? qsTr("Split Joy-Con 2") : qsTr("Join Joy-Con 2")
                                        onClicked: {
                                            root.pairJoined = !root.pairJoined;
                                            if (root.page && root.page.advanced) root.page.advanced.toggleSw2JoinSplit();
                                            root.chosenDeviceKey = "";
                                            root.searchingAgain = true;
                                            root.page.advanced.restartSw2Scan();
                                            root.startedScan = true;
                                        }
                                    }
                                }

                                Flickable {
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 74
                                    Layout.maximumHeight: 90
                                    visible: root.scanDevices().length > 0
                                    clip: true
                                    contentHeight: scannedList.height
                                    boundsBehavior: Flickable.StopAtBounds
                                    C.ScrollBar.vertical: C.ScrollBar {}

                                    Column {
                                        id: scannedList
                                        width: parent.width - 6
                                        spacing: 3
                                        Repeater {
                                            model: root.scanDevices()
                                            delegate: Rectangle {
                                                required property var modelData
                                                width: scannedList.width
                                                implicitHeight: 24
                                                radius: 5
                                                color: root.chosenDeviceKey === modelData.device.key ? theme.withAlpha(theme.highlight, 0.14) : theme.base
                                                border.width: 1
                                                border.color: root.chosenDeviceKey === modelData.device.key ? theme.highlight : theme.border
                                                Text {
                                                    anchors.left: parent.left
                                                    anchors.leftMargin: 6
                                                    anchors.verticalCenter: parent.verticalCenter
                                                    text: modelData.device.text
                                                    color: theme.text
                                                    font.pixelSize: Math.max(9, theme.fontSize - 2)
                                                    elide: Text.ElideRight
                                                    width: parent.width - 12
                                                }
                                                MouseArea {
                                                    anchors.fill: parent
                                                    onClicked: root.chosenDeviceKey = modelData.device.key
                                                }
                                            }
                                        }
                                    }
                                }

                                Item {
                                    Layout.fillWidth: true
                                    Layout.alignment: Qt.AlignHCenter
                                    Layout.preferredHeight: 112
                                    Layout.minimumHeight: 64
                                    Layout.maximumHeight: 130

                                    ControllerCanvas {
                                        anchors.fill: parent
                                        variant: catalog.models[root.selectedModelId]?.variant ?? "Pro Controller"
                                        colors: root.wizardColors(root.selectedModelId)
                                        connected: true
                                        interactive: false
                                        showBadges: false
                                    }
                                }
                            }
                        }

                        PairingGuide {}
                    }

                    RowLayout {
                        anchors.fill: parent
                        spacing: 12
                        visible: !root.isSwitch2

                        Rectangle {
                            Layout.preferredWidth: Math.min(400, parent.width * 0.45)
                            Layout.fillHeight: true
                            radius: theme.controlRadius
                            color: theme.alternateBase
                            border.width: 1
                            border.color: theme.border

                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: 10
                                spacing: 6

                                Item {
                                    id: guidePreviewBox
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    Layout.minimumHeight: 150

                                    readonly property real previewScale: Math.min(width / 500, height / 336)
                                    readonly property real previewX: (width - 500 * previewScale) / 2
                                    readonly property real previewY: (height - 336 * previewScale) / 2

                                    ControllerCanvas {
                                        x: guidePreviewBox.previewX
                                        y: guidePreviewBox.previewY
                                        width: 500 * guidePreviewBox.previewScale
                                        height: 336 * guidePreviewBox.previewScale
                                        variant: catalog.models[root.selectedModelId]?.variant ?? "Pro Controller"
                                        colors: root.wizardColors(root.selectedModelId)
                                        connected: true
                                        interactive: false
                                        showBadges: false
                                    }

                                    Repeater {
                                        model: root.guide.sync
                                        delegate: Rectangle {
                                            required property var modelData
                                            readonly property real sx: guidePreviewBox.previewX + (modelData[0] + 250) * guidePreviewBox.previewScale
                                            readonly property real sy: guidePreviewBox.previewY + (modelData[1] + 168) * guidePreviewBox.previewScale
                                            x: sx - 7
                                            y: sy - 7
                                            width: 14
                                            height: 14
                                            radius: 7
                                            color: "transparent"
                                            border.width: 1.5
                                            border.color: theme.highlight
                                            SequentialAnimation on scale {
                                                running: root.open && root.selectedModel.family !== "handheld"
                                                loops: Animation.Infinite
                                                NumberAnimation { from: 0.5; to: 1.8; duration: 1600; easing.type: Easing.OutCubic }
                                                NumberAnimation { from: 1.8; to: 0.5; duration: 1 }
                                            }
                                        }
                                    }

                                    Repeater {
                                        model: root.guide.leds
                                        delegate: Rectangle {
                                            required property var modelData
                                            required property int index
                                            x: guidePreviewBox.previewX + (modelData[0] + 250) * guidePreviewBox.previewScale - width / 2
                                            y: guidePreviewBox.previewY + (modelData[1] + 168) * guidePreviewBox.previewScale - height / 2
                                            width: Math.max(3, 6.6 * guidePreviewBox.previewScale)
                                            height: width
                                            radius: width / 2
                                            color: theme.highlight
                                            opacity: 0.25
                                            SequentialAnimation on opacity {
                                                running: root.open && root.selectedModel.family !== "handheld"
                                                loops: Animation.Infinite
                                                PauseAnimation { duration: index * 180 }
                                                NumberAnimation { from: 0.25; to: 1; duration: 260; easing.type: Easing.OutCubic }
                                                NumberAnimation { from: 1; to: 0.25; duration: 520 }
                                            }
                                        }
                                    }
                                }

                                Text {
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignHCenter
                                    text: root.guide.caption
                                    color: theme.muted
                                    font.pixelSize: Math.max(9, theme.fontSize - 2)
                                    wrapMode: Text.WordWrap
                                }
                            }
                        }

                        PairingGuide {}
                    }
                }

                Item {
                    anchors.fill: parent
                    visible: root.currentStep === 2

                    RowLayout {
                        anchors.fill: parent
                        spacing: 12

                        Rectangle {
                            Layout.preferredWidth: Math.min(400, parent.width * 0.45)
                            Layout.fillHeight: true
                            radius: theme.controlRadius
                            color: theme.alternateBase
                            border.width: 1
                            border.color: theme.border

                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: 10
                                spacing: 6

                                ControllerCanvas {
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    Layout.minimumHeight: 160
                                    variant: catalog.models[root.selectedModelId]?.variant ?? "Pro Controller"
                                    colors: root.wizardColors(root.selectedModelId)
                                    pressedButtons: root.mergedPressed()
                                    detectedButtons: root.detectedButtons
                                    liveStick: {
                                        const st = root.player ? root.player.liveState : null;
                                        if (!st || st.buttons === undefined) return { left: { x: 0, y: 0 }, right: { x: 0, y: 0 } };
                                        return { left: { x: st.leftX ?? 0, y: -(st.leftY ?? 0) }, right: { x: st.rightX ?? 0, y: -(st.rightY ?? 0) } };
                                    }
                                    liveRawStick: {
                                        const st = root.player ? root.player.liveState : null;
                                        if (!st || st.buttons === undefined) return { left: { x: 0, y: 0 }, right: { x: 0, y: 0 } };
                                        return { left: { x: st.leftRawX ?? 0, y: -(st.leftRawY ?? 0) }, right: { x: st.rightRawX ?? 0, y: -(st.rightRawY ?? 0) } };
                                    }
                                    leftRange: root.player ? ((root.player.analogData ?? [])[0]?.range ?? 95) : 95
                                    leftDeadzone: root.player ? ((root.player.analogData ?? [])[0]?.deadzone ?? 15) : 15
                                    rightRange: root.player ? ((root.player.analogData ?? [])[1]?.range ?? 95) : 95
                                    rightDeadzone: root.player ? ((root.player.analogData ?? [])[1]?.deadzone ?? 15) : 15
                                    connected: root.player ? root.player.connected : true
                                    interactive: true
                                    showBadges: false
                                    onControlPressed: function(id) {
                                        const next = Object.assign({}, root.localPressed);
                                        next[id] = true;
                                        root.localPressed = next;
                                        root.recordTested(id);
                                    }
                                    onControlReleased: function(id) {
                                        const next = Object.assign({}, root.localPressed);
                                        delete next[id];
                                        root.localPressed = next;
                                    }
                                }

                                Text {
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignHCenter
                                    text: qsTr("Click the buttons in the picture, use your keyboard, or press buttons on the controller.")
                                    color: theme.muted
                                    font.pixelSize: Math.max(9, theme.fontSize - 2)
                                    wrapMode: Text.WordWrap
                                }
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            Layout.leftMargin: 12
                            Layout.rightMargin: 18
                            spacing: 14

                            Text {
                                text: qsTr("%1 · Test").arg(root.selectedModel.label)
                                color: theme.highlight
                                font.pixelSize: Math.max(10, theme.fontSize - 1)
                                font.bold: true
                            }
                            Text {
                                Layout.fillWidth: true
                                Layout.bottomMargin: 8
                                text: qsTr("Give it a quick test")
                                color: theme.text
                                font.pixelSize: theme.fontSize + 5
                                font.bold: true
                                wrapMode: Text.Wrap
                            }
                            Text {
                                Layout.fillWidth: true
                                text: qsTr("Press a few buttons, or move the sticks on the picture. Anything that responds lights up in rose and appears in the history.%1").arg(root.selectedModel.family === "switch2" ? " " + qsTr("The native driver passes Switch 2 buttons, sticks and motion through the same player mapping.") : (root.selectedModelId === "handheld" ? " " + qsTr("Handheld mode uses the console's built-in controls.") : ""))
                                color: theme.muted
                                font.pixelSize: theme.fontSize
                                wrapMode: Text.WordWrap
                            }

                            Rectangle {
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                Layout.topMargin: 10
                                Layout.minimumHeight: 120
                                radius: theme.controlRadius
                                color: theme.alternateBase
                                border.width: 1
                                border.color: root.testedHistory.length > 0 ? theme.withAlpha(theme.success, 0.5) : theme.border

                                ColumnLayout {
                                    anchors.fill: parent
                                    anchors.margins: 10
                                    spacing: 8

                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 8

                                        Rectangle {
                                            width: 18
                                            height: 18
                                            radius: 9
                                            color: root.testedHistory.length > 0 ? theme.withAlpha(theme.success, 0.2) : "transparent"
                                            border.width: 1
                                            border.color: root.testedHistory.length > 0 ? theme.success : theme.border
                                            LucideIcon {
                                                anchors.centerIn: parent
                                                visible: root.testedHistory.length > 0
                                                width: 10
                                                height: 10
                                                name: "check"
                                                color: theme.success
                                                strokeWidth: 3
                                            }
                                            Rectangle {
                                                anchors.centerIn: parent
                                                visible: root.testedHistory.length === 0
                                                width: 4
                                                height: 4
                                                radius: 2
                                                color: theme.muted
                                            }
                                        }
                                        Text {
                                            Layout.fillWidth: true
                                            Layout.preferredWidth: 1
                                            text: root.testedHistory.length > 0 ? qsTr("Input history") : qsTr("Waiting for the first input…")
                                            color: root.testedHistory.length > 0 ? theme.text : theme.muted
                                            font.pixelSize: Math.max(10, theme.fontSize - 1)
                                            font.bold: root.testedHistory.length > 0
                                        }
                                        Text {
                                            visible: root.testedHistory.length > 0
                                            text: qsTr("%1 inputs").arg(root.testedHistory.length)
                                            color: theme.muted
                                            font.pixelSize: Math.max(9, theme.fontSize - 2)
                                        }
                                    }

                                    Rectangle {
                                        Layout.fillWidth: true
                                        implicitHeight: 1
                                        color: theme.border
                                    }

                                    Flickable {
                                        id: historyFlick
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        clip: true
                                        contentWidth: width
                                        contentHeight: historyColumn.height
                                        boundsBehavior: Flickable.StopAtBounds
                                        C.ScrollBar.vertical: C.ScrollBar {}
                                        onContentHeightChanged: contentY = Math.max(0, contentHeight - height)

                                        Column {
                                            id: historyColumn
                                            width: historyFlick.width - 6
                                            spacing: 4

                                            Text {
                                                visible: root.testedHistory.length === 0
                                                width: historyColumn.width
                                                text: qsTr("Press buttons or move the sticks to see each input appear here.")
                                                color: theme.muted
                                                font.pixelSize: Math.max(9, theme.fontSize - 2)
                                                wrapMode: Text.WordWrap
                                            }

                                            Repeater {
                                                model: root.testedHistory
                                                delegate: Rectangle {
                                                    required property var modelData
                                                    width: historyColumn.width
                                                    implicitHeight: 26
                                                    radius: 5
                                                    color: theme.base
                                                    border.width: 1
                                                    border.color: theme.withAlpha(theme.success, 0.35)

                                                    RowLayout {
                                                        anchors.fill: parent
                                                        anchors.leftMargin: 8
                                                        anchors.rightMargin: 8
                                                        spacing: 8

                                                        LucideIcon {
                                                            width: 11
                                                            height: 11
                                                            name: "check"
                                                            color: theme.success
                                                            strokeWidth: 3
                                                        }
                                                        Text {
                                                            Layout.fillWidth: true
                                                            Layout.preferredWidth: 1
                                                            text: modelData.label
                                                            color: theme.text
                                                            font.pixelSize: Math.max(10, theme.fontSize - 1)
                                                            font.bold: true
                                                            elide: Text.ElideRight
                                                        }
                                                        Text {
                                                            text: qsTr("Responding")
                                                            color: theme.muted
                                                            font.pixelSize: Math.max(8, theme.fontSize - 3)
                                                        }
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                            }

                            Text {
                                Layout.fillWidth: true
                                text: qsTr("You can fine-tune Range, Deadzone and keybinds on the Controls page once you finish.")
                                color: theme.muted
                                font.pixelSize: Math.max(9, theme.fontSize - 2)
                                wrapMode: Text.WordWrap
                            }
                        }
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Text {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                text: root.footnote
                color: theme.muted
                font.pixelSize: Math.max(9, theme.fontSize - 2)
                wrapMode: Text.WordWrap
                elide: Text.ElideRight
                maximumLineCount: 2
            }

            SettingsButton {
                visible: root.currentStep > 0
                text: qsTr("Back")
                onClicked: root.stepTo(root.currentStep - 1, -1)
            }

            Rectangle {
                implicitWidth: Math.max(96, nextText.implicitWidth + 26)
                implicitHeight: 30
                radius: theme.compactRadius
                color: nextMouse.pressed ? theme.border : (nextMouse.containsMouse ? theme.highlightHover : theme.highlight)
                border.width: 1
                border.color: theme.highlight

                Text {
                    id: nextText
                    anchors.centerIn: parent
                    text: root.nextLabel
                    color: theme.highlightedText
                    font.pixelSize: theme.fontSize
                    font.bold: true
                }

                MouseArea {
                    id: nextMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: {
                        if (root.currentStep < 2) {
                            root.stepTo(root.currentStep + 1, 1);
                        } else {
                            root.applyController();
                        }
                    }
                }
            }
        }
    }
}
