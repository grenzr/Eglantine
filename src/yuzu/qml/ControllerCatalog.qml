// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick

QtObject {
    id: catalog

    readonly property var actions: ({"a":"A","b":"B","x":"X","y":"Y","lb":"L","rb":"R","lt":"ZL","rt":"ZR","l3":"L Stick Press","r3":"R Stick Press","dpad-up":"D-Pad Up","dpad-down":"D-Pad Down","dpad-left":"D-Pad Left","dpad-right":"D-Pad Right","minus":"Minus (−)","plus":"Plus (+)","capture":"Capture","guide":"Home","sl":"SL","sr":"SR","c":"C Button","c-up":"C Up","c-down":"C Down","c-left":"C Left","c-right":"C Right","sl-left":"SL (L)","sr-left":"SR (L)","sl-right":"SL (R)","sr-right":"SR (R)"})
    readonly property var defaultBinds: ({"a":"KeyA","b":"KeyB","x":"KeyX","y":"KeyY","lb":"ShiftLeft","rb":"ShiftRight","lt":"BracketLeft","rt":"BracketRight","l3":"Digit1","r3":"Digit2","dpad-up":"ArrowUp","dpad-down":"ArrowDown","dpad-left":"ArrowLeft","dpad-right":"ArrowRight","minus":"KeyQ","plus":"KeyE","capture":"KeyC","guide":"KeyH","sl":"KeyF","sr":"KeyG","c":"KeyV","c-up":"KeyI","c-down":"KeyK","c-left":"KeyJ","c-right":"KeyL"})
    readonly property var hotkeys: ({"fullscreen":"Fullscreen","screenshot":"Screenshot","save-state":"Save State","load-state":"Load State","speed-limit":"Speed Limit"})
    readonly property var hotkeyOrder: (["fullscreen","screenshot","save-state","load-state","speed-limit"])
    readonly property var defaultHotkeys: ({"fullscreen":"F11","screenshot":"F9","save-state":"F5","load-state":"F8","speed-limit":"Tab"})
    readonly property var proActions: (["a","b","x","y","lb","rb","lt","rt","l3","r3","dpad-up","dpad-down","dpad-left","dpad-right","minus","plus","capture","guide"])
    readonly property var pro2Actions: (["a","b","x","y","lb","rb","lt","rt","l3","r3","dpad-up","dpad-down","dpad-left","dpad-right","minus","plus","capture","guide","c"])
    readonly property var gcActions: (["a","b","x","y","dpad-up","dpad-down","dpad-left","dpad-right","lt","rt","rb","plus"])
    readonly property var dualActions: (["a","b","x","y","lb","rb","lt","rt","l3","r3","dpad-up","dpad-down","dpad-left","dpad-right","minus","plus","capture","guide","sl-left","sr-left","sl-right","sr-right"])
    readonly property var leftActions: (["lb","lt","sl","sr","l3","dpad-up","dpad-down","dpad-left","dpad-right","minus","capture"])
    readonly property var rightActions: (["rb","rt","sl","sr","r3","x","y","a","b","plus","guide"])
    readonly property var handheldActions: (["a","b","x","y","lb","rb","lt","rt","l3","r3","dpad-up","dpad-down","dpad-left","dpad-right","minus","plus","capture","guide"])
    readonly property var dual2Actions: (["a","b","x","y","lb","rb","lt","rt","l3","r3","dpad-up","dpad-down","dpad-left","dpad-right","minus","plus","capture","guide","c","sl-left","sr-left","sl-right","sr-right"])
    readonly property var right2Actions: (["rb","rt","sl","sr","r3","x","y","a","b","plus","guide","c"])
    readonly property var pokeballActions: (["l3","a","b","plus"])
    readonly property var nesActions: (["dpad-up","dpad-down","dpad-left","dpad-right","a","b","minus","plus"])
    readonly property var snesActions: (["dpad-up","dpad-down","dpad-left","dpad-right","a","b","x","y","lb","rb","minus","plus"])
    readonly property var n64Actions: (["l3","dpad-up","dpad-down","dpad-left","dpad-right","a","b","lb","rb","lt","plus","c-up","c-down","c-left","c-right"])
    readonly property var genesisActions: (["dpad-up","dpad-down","dpad-left","dpad-right","a","b","c","plus","minus"])
    readonly property var gcLabels: ({"lt":"L Trigger","rt":"R Trigger","rb":"Z Button","plus":"Start / Pause"})
    readonly property var models: ({"pro2":{"label":"Pro Controller 2","family":"switch2","colors":"single","variant":"Pro Controller 2","actions":["a","b","x","y","lb","rb","lt","rt","l3","r3","dpad-up","dpad-down","dpad-left","dpad-right","minus","plus","capture","guide","c"],"note":"Switch 2 · Bluetooth / USB-C"},"jc2pair":{"label":"Joy-Con 2 (Pair)","family":"switch2","variant":"Joy-Con 2 (Pair)","actions":["a","b","x","y","lb","rb","lt","rt","l3","r3","dpad-up","dpad-down","dpad-left","dpad-right","minus","plus","capture","guide","c","sl-left","sr-left","sl-right","sr-right"],"colors":"dual","note":"Switch 2 · grip or attached"},"jc2l":{"label":"Joy-Con 2 (L)","family":"switch2","variant":"Joy-Con 2 (L)","actions":["lb","lt","sl","sr","l3","dpad-up","dpad-down","dpad-left","dpad-right","minus","capture"],"colors":"left","note":"Switch 2 · sideways left"},"jc2r":{"label":"Joy-Con 2 (R)","family":"switch2","variant":"Joy-Con 2 (R)","actions":["rb","rt","sl","sr","r3","x","y","a","b","plus","guide","c"],"colors":"right","note":"Switch 2 · sideways right"},"nso_gc":{"label":"NSO GameCube Controller","family":"switch2","colors":"single","variant":"NSO GameCube Controller","actions":["a","b","x","y","dpad-up","dpad-down","dpad-left","dpad-right","lt","rt","rb","plus"],"labels":{"lt":"L Trigger","rt":"R Trigger","rb":"Z Button","plus":"Start / Pause"},"note":"Switch 2 · USB adapter"},"pro":{"label":"Pro Controller","family":"switch1","colors":"single","variant":"Pro Controller","actions":["a","b","x","y","lb","rb","lt","rt","l3","r3","dpad-up","dpad-down","dpad-left","dpad-right","minus","plus","capture","guide"],"note":"Switch 1 · Bluetooth / USB-C"},"jc_dual":{"label":"Dual Joycons","family":"switch1","variant":"Dual Joycons","actions":["a","b","x","y","lb","rb","lt","rt","l3","r3","dpad-up","dpad-down","dpad-left","dpad-right","minus","plus","capture","guide","sl-left","sr-left","sl-right","sr-right"],"colors":"dual","note":"Switch 1 · grip or held"},"jc_left":{"label":"Left Joycon","family":"switch1","variant":"Left Joycon","actions":["lb","lt","sl","sr","l3","dpad-up","dpad-down","dpad-left","dpad-right","minus","capture"],"colors":"left","note":"Switch 1 · sideways left"},"jc_right":{"label":"Right Joycon","family":"switch1","variant":"Right Joycon","actions":["rb","rt","sl","sr","r3","x","y","a","b","plus","guide"],"colors":"right","note":"Switch 1 · sideways right"},"gc":{"label":"GameCube Controller","family":"switch1","colors":"single","variant":"GameCube Controller","actions":["a","b","x","y","dpad-up","dpad-down","dpad-left","dpad-right","lt","rt","rb","plus"],"labels":{"lt":"L Trigger","rt":"R Trigger","rb":"Z Button","plus":"Start / Pause"},"note":"Switch 1 · adapter or WaveBird"},"handheld":{"label":"Handheld","family":"handheld","variant":"Handheld","actions":["a","b","x","y","lb","rb","lt","rt","l3","r3","dpad-up","dpad-down","dpad-left","dpad-right","minus","plus","capture","guide"],"colors":"dual","note":"Player 1 · console built-in controls","player1Only":true},"pokeball":{"label":"Poke Ball Plus","family":"legacy","colors":"single","variant":"Poke Ball Plus","actions":["l3","a","b","plus"],"legacy":true,"note":"Legacy · requires all controllers"},"nes":{"label":"NES Controller","family":"legacy","colors":"single","variant":"NES Controller","actions":["dpad-up","dpad-down","dpad-left","dpad-right","a","b","minus","plus"],"legacy":true,"note":"Legacy · requires all controllers"},"snes":{"label":"SNES Controller","family":"legacy","colors":"single","variant":"SNES Controller","actions":["dpad-up","dpad-down","dpad-left","dpad-right","a","b","x","y","lb","rb","minus","plus"],"legacy":true,"note":"Legacy · requires all controllers"},"n64":{"label":"N64 Controller","family":"legacy","colors":"single","variant":"N64 Controller","actions":["l3","dpad-up","dpad-down","dpad-left","dpad-right","a","b","lb","rb","lt","plus","c-up","c-down","c-left","c-right"],"legacy":true,"note":"Legacy · requires all controllers"},"genesis":{"label":"Sega Genesis","family":"legacy","colors":"single","variant":"Sega Genesis","actions":["dpad-up","dpad-down","dpad-left","dpad-right","a","b","c","plus","minus"],"legacy":true,"note":"Legacy · requires all controllers"}})
    readonly property var modelOrder: (["pro2","jc2pair","jc2l","jc2r","nso_gc","pro","jc_dual","jc_left","jc_right","gc","handheld","pokeball","nes","snes","n64","genesis"])
    readonly property var familyLabels: ({"switch2":"Switch 2","switch1":"Switch 1","handheld":"Handheld","legacy":"Legacy"})
    readonly property var modelColors: ({
        "pro2": ["#2c2c2c", "#161616", "#2c2c2c", "#161616"],
        "jc2pair": ["#2c2c2c", "#161616", "#2c2c2c", "#161616"],
        "jc2l": ["#2c2c2c", "#161616", "#2c2c2c", "#161616"],
        "jc2r": ["#2c2c2c", "#161616", "#2c2c2c", "#161616"],
        "nso_gc": ["#4a3e8e", "#565462", "#4a3e8e", "#565462"],
        "pro": ["#2e2e2e", "#191919", "#2e2e2e", "#191919"],
        "jc_dual": ["#0ab9e6", "#001e1e", "#ff3c28", "#1e0a0a"],
        "jc_left": ["#0ab9e6", "#001e1e", "#0ab9e6", "#001e1e"],
        "jc_right": ["#ff3c28", "#1e0a0a", "#ff3c28", "#1e0a0a"],
        "gc": ["#4a3e8e", "#565462", "#4a3e8e", "#565462"],
        "handheld": ["#0ab9e6", "#001e1e", "#ff3c28", "#1e0a0a"],
        "pokeball": ["#d83430", "#f0f0f0", "#d83430", "#f0f0f0"],
        "nes": ["#b8b8b8", "#c9322b", "#b8b8b8", "#c9322b"],
        "snes": ["#b5b5b8", "#514689", "#b5b5b8", "#514689"],
        "n64": ["#838387", "#3a3a3e", "#838387", "#3a3a3e"],
        "genesis": ["#202020", "#454545", "#202020", "#454545"]
    })
    readonly property var legacyDefaultColors: (["#0ab9e6", "#001e1e", "#ff3c28", "#1e0a0a"])

    property var cButtonPlayer: null
    property bool cPressed: false
    property Timer cButtonTimer: Timer {
        interval: 16
        repeat: true
        running: !!catalog.cButtonPlayer
        triggeredOnStart: true
        onTriggered: catalog.cPressed = catalog.cButtonPlayer.cButtonPressed()
    }
    onCButtonPlayerChanged: cPressed = cButtonPlayer ? cButtonPlayer.cButtonPressed() : false

    readonly property var nativeActions: [
        "a", "b", "x", "y", "l3", "r3", "lb", "rb", "lt", "rt", "plus", "minus",
        "dpad-left", "dpad-up", "dpad-right", "dpad-down", "sl-left", "sr-left",
        "guide", "capture", "sl-right", "sr-right"
    ]

    function nativeButton(modelId, action) {
        if (action === "sl" || action === "sr") {
            const right = modelId === "jc_right" || modelId === "jc2r";
            action += right ? "-right" : "-left";
        }
        return nativeActions.indexOf(action);
    }

    function liveButtons(modelId, state) {
        if (!state || !state.buttons) return {};
        const result = {};
        for (const id of models[modelId]?.actions ?? []) {
            const index = nativeButton(modelId, id);
            if ((index >= 0 && state.buttons[index]) ||
                (id === "lt" && state.triggers?.[0]) ||
                (id === "rt" && state.triggers?.[1]) ||
                (id === "c" && cPressed)) {
                result[id] = true;
            }
        }
        return result;
    }

    function defaultColorsFor(modelId) {
        return catalog.modelColors[modelId] ?? catalog.modelColors.pro;
    }

    function isDefaultColors(raw) {
        if (!raw || raw.length < 4) return false;
        const values = [raw[0], raw[1], raw[2], raw[3]].map((c) => String(c).toLowerCase());
        const matches = (palette) => palette.every((c, i) => String(c).toLowerCase() === values[i]);
        if (matches(catalog.legacyDefaultColors)) return true;
        return catalog.modelOrder.some((id) => matches(catalog.defaultColorsFor(id)));
    }

    function modelsFor(playerIndex, enableAll) {
        return catalog.modelOrder.filter((id) => {
            const m = catalog.models[id];
            if (m.player1Only && playerIndex !== 0) return false;
            if (m.legacy && !enableAll) return false;
            return true;
        });
    }

    function actionLabel(modelId, action) {
        const model = catalog.models[modelId];
        return (model && model.labels && model.labels[action]) || catalog.actions[action] || action;
    }

    function defaultBindsFor(modelId) {
        const out = {};
        const model = catalog.models[modelId];
        for (const action of (model ? model.actions : [])) {
            if (catalog.defaultBinds[action]) out[action] = catalog.defaultBinds[action];
        }
        return out;
    }
}
