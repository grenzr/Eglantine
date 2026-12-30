// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick

Item {
    id: root

    ControllerVariants {
        id: variantsData
    }

    property string variant: "Pro Controller"
    property var colors: ({"lBody": "#f2f2f2", "lBtn": "#3e3e3e", "rBody": "#f2f2f2", "rBtn": "#3e3e3e"})
    property var pressedButtons: ({})
    property var detectedButtons: ({})
    property string hoveredId: ""
    property string selectedId: ""
    property string listeningId: ""
    property bool connected: true
    property bool interactive: true
    property bool pickMode: false
    property bool showBadges: true
    property int leftRange: 95
    property int leftDeadzone: 15
    property int rightRange: 95
    property int rightDeadzone: 15
    property string tuningStick: ""
    property var liveStick: ({"left": {"x": 0, "y": 0}, "right": {"x": 0, "y": 0}})
    property var liveRawStick: ({"left": {"x": 0, "y": 0}, "right": {"x": 0, "y": 0}})
    property bool showTestTrace: false

    property var pointerPressed: ({})
    property var pointerSticks: ({"left": {"x": 0, "y": 0}, "right": {"x": 0, "y": 0}})
    property string dragStick: ""
    property string localHover: ""
    property bool geometryReady: false
    property var sticks: ({})
    property var hitboxes: []
    property var activeButton: ""
    property string pressedSignature: ""
    property real lastStickLeftX: 0
    property real lastStickLeftY: 0
    property real lastStickRightX: 0
    property real lastStickRightY: 0

    signal controlPressed(string id)
    signal controlReleased(string id)
    signal controlClicked(string id)
    signal controlHovered(string id)
    signal tuneRequested(string stick)

    opacity: connected ? 1 : 0.38
    Behavior on opacity { NumberAnimation { duration: theme.transitionDuration; easing.type: Easing.OutCubic } }

    Component.onCompleted: rebuildGeometry()
    onVariantChanged: {
        if (interactive && connected) {
            variantFade.restart();
        }
    }
    onSpecChanged: rebuildGeometry()
    onWidthChanged: canvas.requestPaint()
    onHeightChanged: canvas.requestPaint()
    onColorsChanged: canvas.requestPaint()
    onPressedButtonsChanged: {
        const map = pressedButtons ?? ({});
        const key = Object.keys(map).filter((k) => map[k]).sort().join(",");
        if (key !== pressedSignature) {
            pressedSignature = key;
            canvas.requestPaint();
        }
    }
    onDetectedButtonsChanged: canvas.requestPaint()
    onLiveStickChanged: {
        const stick = liveStick ?? ({});
        const l = stick.left ?? ({ x: 0, y: 0 });
        const r = stick.right ?? ({ x: 0, y: 0 });
        const lx = Number(l.x ?? 0), ly = Number(l.y ?? 0);
        const rx = Number(r.x ?? 0), ry = Number(r.y ?? 0);
        if (Math.abs(lx - lastStickLeftX) > 0.005 || Math.abs(ly - lastStickLeftY) > 0.005 ||
            Math.abs(rx - lastStickRightX) > 0.005 || Math.abs(ry - lastStickRightY) > 0.005) {
            lastStickLeftX = lx;
            lastStickLeftY = ly;
            lastStickRightX = rx;
            lastStickRightY = ry;
            canvas.requestPaint();
        }
    }
    onHoveredIdChanged: canvas.requestPaint()
    onSelectedIdChanged: canvas.requestPaint()
    onListeningIdChanged: canvas.requestPaint()
    onPickModeChanged: {
        clearPointer();
        canvas.requestPaint();
    }
    onConnectedChanged: {
        if (!connected) {
            clearPointer();
        }
        canvas.requestPaint();
    }
    onLiveRawStickChanged: canvas.requestPaint()
    onTuningStickChanged: canvas.requestPaint()
    onLeftRangeChanged: canvas.requestPaint()
    onLeftDeadzoneChanged: canvas.requestPaint()
    onRightRangeChanged: canvas.requestPaint()
    onRightDeadzoneChanged: canvas.requestPaint()
    onInteractiveChanged: canvas.requestPaint()
    onShowBadgesChanged: canvas.requestPaint()

    readonly property var spec: {
        const all = variantsData.variants;
        return all[root.variant] ?? all["Pro Controller"];
    }

    SequentialAnimation {
        id: variantFade
        NumberAnimation { target: canvas; property: "opacity"; to: 0.35; duration: 1 }
        NumberAnimation { target: canvas; property: "opacity"; to: 1; duration: 200; easing.type: Easing.OutCubic }
    }

    function parseColor(hex, fallback) {
        const m = /^#?([0-9a-f]{6})$/i.exec(String(hex ?? "").trim());
        if (!m) return fallback;
        const n = parseInt(m[1], 16);
        return [(n >> 16) & 255, (n >> 8) & 255, n & 255];
    }

    function toHex(rgb) {
        const h = (v) => Math.max(0, Math.min(255, Math.round(v))).toString(16).padStart(2, "0");
        return "#" + h(rgb[0]) + h(rgb[1]) + h(rgb[2]);
    }

    function shade(rgb, factor) {
        return [rgb[0] * factor, rgb[1] * factor, rgb[2] * factor];
    }

    function mix(rgb, target, t) {
        return [
            rgb[0] + (target[0] - rgb[0]) * t,
            rgb[1] + (target[1] - rgb[1]) * t,
            rgb[2] + (target[2] - rgb[2]) * t
        ];
    }

    function inkFor(rgb) {
        const lin = rgb.map((v) => {
            const c = v / 255;
            return c <= 0.03928 ? c / 12.92 : Math.pow((c + 0.055) / 1.055, 2.4);
        });
        const luminance = 0.2126 * lin[0] + 0.7152 * lin[1] + 0.0722 * lin[2];
        return luminance > 0.42 ? "#1f1418" : "#f8eef1";
    }

    function buildPalette() {
        const c = colors ?? {};
        const lBody = parseColor(c.lBody, [242, 242, 242]);
        const lBtn = parseColor(c.lBtn, [62, 62, 62]);
        const rBody = parseColor(c.rBody ?? c.lBody, lBody);
        const rBtn = parseColor(c.rBtn ?? c.lBtn, lBtn);
        return {
            "--ctrl-l-body": toHex(lBody),
            "--ctrl-r-body": toHex(rBody),
            "--ctrl-l-btn": toHex(lBtn),
            "--ctrl-r-btn": toHex(rBtn),
            "--ctrl-l-btn2": toHex(shade(lBtn, 0.82)),
            "--ctrl-r-btn2": toHex(shade(rBtn, 0.82)),
            "--ctrl-l-btn-ink": inkFor(lBtn),
            "--ctrl-r-btn-ink": inkFor(rBtn),
            "--ctrl-l-body-ink": inkFor(lBody),
            "--ctrl-r-body-ink": inkFor(rBody),
            "--ctrl-l-body-hi": toHex(mix(lBody, [255, 255, 255], 0.09)),
            "--ctrl-l-body-mid": toHex(mix(lBody, [255, 255, 255], 0.19)),
            "--ctrl-r-body-hi": toHex(mix(rBody, [255, 255, 255], 0.09)),
            "--ctrl-r-body-mid": toHex(mix(rBody, [255, 255, 255], 0.19)),
            "--color-accent": String(theme.highlight),
            "--color-on-accent": String(theme.highlightedText),
            "--color-dark": String(theme.dark)
        };
    }

    function identityMatrix() {
        return [1, 0, 0, 1, 0, 0];
    }

    function multiplyMatrix(m, n) {
        return [
            m[0] * n[0] + m[2] * n[1],
            m[1] * n[0] + m[3] * n[1],
            m[0] * n[2] + m[2] * n[3],
            m[1] * n[2] + m[3] * n[3],
            m[0] * n[4] + m[2] * n[5] + m[4],
            m[1] * n[4] + m[3] * n[5] + m[5]
        ];
    }

    function parseTransform(text) {
        let m = identityMatrix();
        if (!text) return m;
        const re = /(translate|scale|matrix)\s*\(([^)]*)\)/g;
        let match;
        while ((match = re.exec(text))) {
            const values = match[2].trim().split(/[\s,]+/).map(Number);
            let t = identityMatrix();
            if (match[1] === "translate") {
                t = [1, 0, 0, 1, values[0] || 0, values.length > 1 ? values[1] : 0];
            } else if (match[1] === "scale") {
                const sx = values[0] ?? 1;
                const sy = values.length > 1 ? values[1] : sx;
                t = [sx, 0, 0, sy, 0, 0];
            } else if (match[1] === "matrix") {
                t = values;
            }
            m = multiplyMatrix(m, t);
        }
        return m;
    }

    function transformPoint(m, x, y) {
        return { x: m[0] * x + m[2] * y + m[4], y: m[1] * x + m[3] * y + m[5] };
    }

    function parsePath(d) {
        const tokens = String(d || "").match(/[a-zA-Z]|[-+]?(?:\d*\.\d+|\d+\.?)(?:[eE][-+]?\d+)?/g) || [];
        const points = [];
        let i = 0;
        let cmd = "";
        let x = 0, y = 0, sx = 0, sy = 0;
        const num = () => Number(tokens[i++]);
        while (i < tokens.length) {
            if (/[a-zA-Z]/.test(tokens[i])) {
                cmd = tokens[i++];
            }
            if (cmd === "M" || cmd === "m") {
                const nx = num();
                const ny = num();
                if (cmd === "M") { x = nx; y = ny; } else { x += nx; y += ny; }
                sx = x; sy = y;
                points.push({ x, y });
                cmd = cmd === "M" ? "L" : "l";
            } else if (cmd === "L" || cmd === "l") {
                const nx = num();
                const ny = num();
                if (cmd === "L") { x = nx; y = ny; } else { x += nx; y += ny; }
                points.push({ x, y });
            } else if (cmd === "H" || cmd === "h") {
                const nx = num();
                x = cmd === "H" ? nx : x + nx;
                points.push({ x, y });
            } else if (cmd === "V" || cmd === "v") {
                const ny = num();
                y = cmd === "V" ? ny : y + ny;
                points.push({ x, y });
            } else if (cmd === "C" || cmd === "c") {
                const x1 = num(), y1 = num(), x2 = num(), y2 = num(), x3 = num(), y3 = num();
                if (cmd === "C") {
                    points.push({ x: x1, y: y1 }, { x: x2, y: y2 }, { x: x3, y: y3 });
                    x = x3; y = y3;
                } else {
                    points.push({ x: x + x1, y: y + y1 }, { x: x + x2, y: y + y2 }, { x: x + x3, y: y + y3 });
                    x += x3; y += y3;
                }
            } else if (cmd === "S" || cmd === "s") {
                const x2 = num(), y2 = num(), x3 = num(), y3 = num();
                if (cmd === "S") {
                    points.push({ x: x2, y: y2 }, { x: x3, y: y3 });
                    x = x3; y = y3;
                } else {
                    points.push({ x: x + x2, y: y + y2 }, { x: x + x3, y: y + y3 });
                    x += x3; y += y3;
                }
            } else if (cmd === "Q" || cmd === "q") {
                const x1 = num(), y1 = num(), x2 = num(), y2 = num();
                if (cmd === "Q") {
                    points.push({ x: x1, y: y1 }, { x: x2, y: y2 });
                    x = x2; y = y2;
                } else {
                    points.push({ x: x + x1, y: y + y1 }, { x: x + x2, y: y + y2 });
                    x += x2; y += y2;
                }
            } else if (cmd === "Z" || cmd === "z") {
                x = sx; y = sy;
                points.push({ x, y });
            } else {
                i++;
            }
        }
        return points;
    }

    function mergeBox(a, b) {
        if (!a) return b;
        if (!b) return a;
        return {
            minX: Math.min(a.minX, b.minX),
            minY: Math.min(a.minY, b.minY),
            maxX: Math.max(a.maxX, b.maxX),
            maxY: Math.max(a.maxY, b.maxY)
        };
    }

    function boundsForNode(node, matrix) {
        const a = node.a || {};
        const transform = parseTransform(a.transform);
        const own = multiplyMatrix(matrix, transform);
        let box = null;
        if (node.t === "circle") {
            const p = transformPoint(own, Number(a.cx || 0), Number(a.cy || 0));
            const scale = Math.max(Math.abs(own[0]), Math.abs(own[3]), Math.abs(own[1]), Math.abs(own[2]));
            const r = Number(a.r || 0) * scale;
            box = { minX: p.x - r, minY: p.y - r, maxX: p.x + r, maxY: p.y + r };
        } else if (node.t === "rect") {
            const x = Number(a.x || 0), y = Number(a.y || 0), w = Number(a.width || 0), h = Number(a.height || 0);
            const pts = [transformPoint(own, x, y), transformPoint(own, x + w, y), transformPoint(own, x + w, y + h), transformPoint(own, x, y + h)];
            box = { minX: Math.min(...pts.map(p => p.x)), minY: Math.min(...pts.map(p => p.y)), maxX: Math.max(...pts.map(p => p.x)), maxY: Math.max(...pts.map(p => p.y)) };
        } else if (node.t === "polygon") {
            const nums = String(a.points || "").trim().split(/[\s,]+/).map(Number);
            const pts = [];
            for (let i = 0; i + 1 < nums.length; i += 2) {
                pts.push(transformPoint(own, nums[i], nums[i + 1]));
            }
            if (pts.length) {
                box = { minX: Math.min(...pts.map(p => p.x)), minY: Math.min(...pts.map(p => p.y)), maxX: Math.max(...pts.map(p => p.x)), maxY: Math.max(...pts.map(p => p.y)) };
            }
        } else if (node.t === "line") {
            const p1 = transformPoint(own, Number(a.x1 || 0), Number(a.y1 || 0));
            const p2 = transformPoint(own, Number(a.x2 || 0), Number(a.y2 || 0));
            box = { minX: Math.min(p1.x, p2.x), minY: Math.min(p1.y, p2.y), maxX: Math.max(p1.x, p2.x), maxY: Math.max(p1.y, p2.y) };
        } else if (node.t === "path") {
            const pts = parsePath(a.d).map((p) => transformPoint(own, p.x, p.y));
            if (pts.length) {
                box = { minX: Math.min(...pts.map(p => p.x)), minY: Math.min(...pts.map(p => p.y)), maxX: Math.max(...pts.map(p => p.x)), maxY: Math.max(...pts.map(p => p.y)) };
            }
        }
        for (const child of node.c || []) {
            box = mergeBox(box, boundsForNode(child, own));
        }
        return box;
    }

    function findStickInNode(node, matrix) {
        const a = node.a || {};
        const own = multiplyMatrix(matrix, parseTransform(a.transform));
        if (node.a && node.a["data-stick"]) {
            let circleNode = null;
            const findCircle = (list) => {
                for (const child of list || []) {
                    if (child.t === "circle" && !circleNode) { circleNode = child; return; }
                    findCircle(child.c);
                    if (circleNode) return;
                }
            };
            findCircle(node.c);
            if (circleNode) {
                const ca = circleNode.a || {};
                const cm = parseTransform(ca.transform);
                const full = multiplyMatrix(own, cm);
                const p = transformPoint(full, Number(ca.cx || 0), Number(ca.cy || 0));
                const scale = Math.max(Math.abs(full[0]), Math.abs(full[3]), Math.abs(full[1]), Math.abs(full[2]));
                return { which: node.a["data-stick"], cx: p.x, cy: p.y, r: Number(ca.r || 0) * scale };
            }
        }
        for (const child of node.c || []) {
            const found = findStickInNode(child, own);
            if (found) return found;
        }
        return null;
    }

    function collectGeometry(nodes, matrix, activeButtonId, boxes, sticksOut) {
        for (const node of nodes || []) {
            const a = node.a || {};
            const own = multiplyMatrix(matrix, parseTransform(a.transform));
            const buttonId = a["data-button"] ? a["data-button"] : activeButtonId;
            if (a["data-stick"]) {
                const stick = findStickInNode(node, matrix);
                if (stick) {
                    sticksOut[stick.which] = stick;
                }
            }
            if (a["data-button"]) {
                const b = boundsForNode(node, matrix);
                if (b) {
                    boxes.push({ id: a["data-button"], stick: a["data-stick"] || "", box: b });
                }
            } else if (node.c && node.c.length) {
                collectGeometry(node.c, own, buttonId, boxes, sticksOut);
            }
        }
    }

    function rebuildGeometry() {
        const boxes = [];
        const stickMap = {};
        collectGeometry(spec.nodes, identityMatrix(), "", boxes, stickMap);
        hitboxes = boxes;
        sticks = stickMap;
        geometryReady = true;
        canvas.requestPaint();
    }

    function scaleInfo() {
        const s = Math.min(width / 500, height / 336);
        return {
            scale: s,
            offsetX: (width - 500 * s) / 2,
            offsetY: (height - 336 * s) / 2
        };
    }

    function toView(itemX, itemY) {
        const info = scaleInfo();
        return { x: (itemX - info.offsetX) / info.scale - 250, y: (itemY - info.offsetY) / info.scale - 168 };
    }

    function badgePosition(stick) {
        return { x: stick.cx + stick.r * 0.7 + 11, y: stick.cy + stick.r * 0.7 + 11 };
    }

    function buttonHit(viewPoint) {
        let best = null;
        let bestDist = Infinity;
        for (let i = hitboxes.length - 1; i >= 0; --i) {
            const entry = hitboxes[i];
            const b = entry.box;
            const pad = entry.stick ? 2 : 4;
            if (viewPoint.x < b.minX - pad || viewPoint.x > b.maxX + pad ||
                viewPoint.y < b.minY - pad || viewPoint.y > b.maxY + pad) {
                continue;
            }
            const cx = (b.minX + b.maxX) / 2;
            const cy = (b.minY + b.maxY) / 2;
            const dist = Math.hypot(viewPoint.x - cx, viewPoint.y - cy);
            if (entry.stick) {
                const stick = sticks[entry.stick];
                if (stick && Math.hypot(viewPoint.x - stick.cx, viewPoint.y - stick.cy) > stick.r * 1.35) {
                    continue;
                }
            }
            if (!best || entry.stick || dist < bestDist) {
                best = entry;
                bestDist = dist;
            }
        }
        return best;
    }

    function isPressed(buttonId) {
        if (!buttonId) return false;
        return !!(pressedButtons && pressedButtons[buttonId]) || !!pointerPressed[buttonId];
    }

    function clearPointer() {
        const had = Object.keys(pointerPressed).length > 0 || dragStick.length > 0;
        const old = Object.keys(pointerPressed);
        pointerPressed = ({});
        pointerSticks = ({"left": {"x": 0, "y": 0}, "right": {"x": 0, "y": 0}});
        dragStick = "";
        if (had) {
            for (const id of old) {
                controlReleased(id);
            }
            canvas.requestPaint();
        }
    }

    function liveOffsetFor(stick) {
        const l = liveStick ?? {};
        const s = l[stick] ?? { x: 0, y: 0 };
        const liveX = Number(s.x ?? 0);
        const liveY = Number(s.y ?? 0);
        const p = pointerSticks[stick] ?? { x: 0, y: 0 };
        let x = liveX + Number(p.x ?? 0);
        let y = -liveY + Number(p.y ?? 0);
        const mag = Math.hypot(x, y);
        if (mag > 1) { x /= mag; y /= mag; }
        return { x, y };
    }

    function rawOffsetFor(stick) {
        const l = liveRawStick ?? {};
        const s = l[stick] ?? { x: 0, y: 0 };
        const liveX = Number(s.x ?? 0);
        const liveY = Number(s.y ?? 0);
        const p = pointerSticks[stick] ?? { x: 0, y: 0 };
        let x = liveX + Number(p.x ?? 0);
        let y = -liveY + Number(p.y ?? 0);
        const mag = Math.hypot(x, y);
        if (mag > 1) { x /= mag; y /= mag; }
        return { x, y };
    }

    function rangePercentFor(stick) {
        return stick === "right" ? rightRange : leftRange;
    }

    function deadzonePercentFor(stick) {
        return stick === "right" ? rightDeadzone : leftDeadzone;
    }

    function rangeFractionFor(stick) {
        return Math.max(0.25, Math.min(2, rangePercentFor(stick) / 100));
    }

    function deadzoneFractionFor(stick) {
        return Math.max(0, Math.min(1, deadzonePercentFor(stick) / 100));
    }

    function rawTestKind(a) {
        if (a["stroke-dasharray"] === "2 3.5") return "range";
        if (a.stroke === "#CC8888" && a["stroke-dasharray"]) return "deadzone";
        if (a.fill === "#AAEEFF" && Number(a.r) <= 3) return "raw";
        if (a.fill === "#4ADE80" && Number(a.r) <= 3) return "cal";
        return "";
    }

    function resolveColor(value, palette, pressed, state) {
        if (!value || value === "none") return value;
        let out = value;
        if (value.indexOf("var(") === 0) {
            const key = value.slice(4, -1).trim();
            out = palette[key] ?? value;
        }
        if (pressed) {
            if (value.indexOf("var(--ctrl-") === 0) {
                if (value.indexOf("-btn-ink") >= 0 || value.indexOf("-body-ink") >= 0) {
                    return palette["--color-on-accent"];
                }
                if (value.indexOf("-btn") >= 0 || value.indexOf("-body") >= 0) {
                    return palette["--color-accent"];
                }
            }
        }
        return out;
    }

    function drawRoundRect(ctx, x, y, w, h, rx) {
        const r = Math.min(rx || 0, Math.abs(w) / 2, Math.abs(h) / 2);
        ctx.beginPath();
        ctx.moveTo(x + r, y);
        ctx.lineTo(x + w - r, y);
        ctx.quadraticCurveTo(x + w, y, x + w, y + r);
        ctx.lineTo(x + w, y + h - r);
        ctx.quadraticCurveTo(x + w, y + h, x + w - r, y + h);
        ctx.lineTo(x + r, y + h);
        ctx.quadraticCurveTo(x, y + h, x, y + h - r);
        ctx.lineTo(x, y + r);
        ctx.quadraticCurveTo(x, y, x + r, y);
        ctx.closePath();
    }

    function tracePath(ctx, d) {
        const tokens = String(d || "").match(/[a-zA-Z]|[-+]?(?:\d*\.\d+|\d+\.?)(?:[eE][-+]?\d+)?/g) || [];
        let i = 0;
        let cmd = "";
        let x = 0, y = 0, sx = 0, sy = 0;
        const num = () => Number(tokens[i++]);
        ctx.beginPath();
        while (i < tokens.length) {
            if (/[a-zA-Z]/.test(tokens[i])) {
                cmd = tokens[i++];
            }
            if (cmd === "M" || cmd === "m") {
                const nx = num(), ny = num();
                if (cmd === "M") { x = nx; y = ny; } else { x += nx; y += ny; }
                sx = x; sy = y;
                ctx.moveTo(x, y);
                cmd = cmd === "M" ? "L" : "l";
            } else if (cmd === "L" || cmd === "l") {
                const nx = num(), ny = num();
                if (cmd === "L") { x = nx; y = ny; } else { x += nx; y += ny; }
                ctx.lineTo(x, y);
            } else if (cmd === "H" || cmd === "h") {
                const nx = num();
                x = cmd === "H" ? nx : x + nx;
                ctx.lineTo(x, y);
            } else if (cmd === "V" || cmd === "v") {
                const ny = num();
                y = cmd === "V" ? ny : y + ny;
                ctx.lineTo(x, y);
            } else if (cmd === "C" || cmd === "c") {
                const x1 = num(), y1 = num(), x2 = num(), y2 = num(), x3 = num(), y3 = num();
                if (cmd === "C") {
                    ctx.bezierCurveTo(x1, y1, x2, y2, x3, y3);
                    x = x3; y = y3;
                } else {
                    ctx.bezierCurveTo(x + x1, y + y1, x + x2, y + y2, x + x3, y + y3);
                    x += x3; y += y3;
                }
            } else if (cmd === "S" || cmd === "s") {
                const x2 = num(), y2 = num(), x3 = num(), y3 = num();
                if (cmd === "S") {
                    ctx.quadraticCurveTo(x2, y2, x3, y3);
                    x = x3; y = y3;
                } else {
                    ctx.quadraticCurveTo(x + x2, y + y2, x + x3, y + y3);
                    x += x3; y += y3;
                }
            } else if (cmd === "Q" || cmd === "q") {
                const x1 = num(), y1 = num(), x2 = num(), y2 = num();
                if (cmd === "Q") {
                    ctx.quadraticCurveTo(x1, y1, x2, y2);
                    x = x2; y = y2;
                } else {
                    ctx.quadraticCurveTo(x + x1, y + y1, x + x2, y + y2);
                    x += x2; y += y2;
                }
            } else if (cmd === "Z" || cmd === "z") {
                ctx.closePath();
                x = sx; y = sy;
            } else {
                i++;
            }
        }
    }

    function drawNodes(ctx, nodes, inherited, buttonId, palette, activeSet) {
        for (const node of nodes || []) {
            const a = node.a || {};
            const style = {
                fill: a.fill !== undefined ? a.fill : inherited.fill,
                stroke: a.stroke !== undefined ? a.stroke : inherited.stroke,
                strokeWidth: a["stroke-width"] !== undefined ? a["stroke-width"] : inherited.strokeWidth,
                opacity: a.opacity !== undefined ? Number(a.opacity) : inherited.opacity,
                fontSize: a["font-size"] !== undefined ? a["font-size"] : inherited.fontSize,
                fontWeight: a["font-weight"] !== undefined ? a["font-weight"] : inherited.fontWeight
            };
            const alternate = a["data-alternate"];
            const ownButton = a["data-button"] || buttonId;
            const className = String(a.class ?? inherited.className ?? "");
            const stickWhich = a["data-stick"] || inherited.stickWhich || "";
            const disabled = a["pointer-events"] === "none" && (!a.fill || a.fill === "none") &&
                             (!a.stroke || a.stroke === "none");
            const pressed = isPressed(ownButton) || isPressed(alternate);
            const detected = ownButton && detectedButtons &&
                             (detectedButtons[ownButton] || (alternate && detectedButtons[alternate]));
            const hovered = ownButton && (ownButton === hoveredId || ownButton === localHover ||
                            alternate === hoveredId || alternate === localHover);
            const listening = ownButton && (ownButton === listeningId || alternate === listeningId);
            const selected = listening || (ownButton && (ownButton === selectedId || alternate === selectedId));
            const isStickThumb = className.split(/\s+/).includes("ctrl-stick-thumb");
            const accentAllowed = !stickWhich || isStickThumb;
            const accentPressed = pressed && accentAllowed;
            const accentHovered = hovered && accentAllowed;
            const accentSelected = selected && accentAllowed;
            const accentListening = listening && accentAllowed;

            ctx.save();
            if (a.transform) {
                const m = parseTransform(a.transform);
                if (m[1] === 0 && m[2] === 0) {
                    ctx.translate(m[4], m[5]);
                    ctx.scale(m[0], m[3]);
                } else {
                    ctx.transform(m[0], m[1], m[2], m[3], m[4], m[5]);
                }
            }
            if (style.opacity !== inherited.opacity && a.opacity !== undefined) {
                ctx.globalAlpha *= Math.max(0, Math.min(1, Number(a.opacity)));
            }
            const projection = a["data-projection"];
            if (projection) {
                const off = liveOffsetFor(ownButton === "l3" ? "left" : "right");
                if (projection === "y") ctx.translate(0, off.y * 9);
                else ctx.translate(off.x * (projection === "-x" ? -9 : 9), 0);
            }
            if (isStickThumb && stickWhich) {
                const off = liveOffsetFor(stickWhich);
                const factor = Math.max(0.5, Math.min(1.5, rangePercentFor(stickWhich) / 95));
                ctx.translate(off.x * 12 * factor, off.y * 12 * factor);
            }

            const isInvisibleHitBase = className.split(/\s+/).includes("ctrl-base")
                && (style.fill === "none" || style.fill === undefined)
                && (style.stroke === "none" || style.stroke === undefined);
            let fillValue = style.fill;
            let strokeValue = style.stroke;
            const isDetectedBase = detected && !accentPressed && !disabled &&
                                    className.split(/\s+/).includes("ctrl-base");
            if (isInvisibleHitBase) {
                if (accentPressed) {
                    fillValue = palette["--color-accent"];
                    strokeValue = palette["--color-accent"];
                } else if (isDetectedBase) {
                    strokeValue = "#fb7185";
                } else if (accentHovered || accentSelected || accentListening) {
                    strokeValue = palette["--color-accent"];
                }
            }
            if (isDetectedBase) {
                strokeValue = "#fb7185";
            }
            const fill = resolveColor(fillValue, palette, accentPressed, className);
            const stroke = resolveColor(strokeValue, palette, accentPressed, className);
            const isAccentStroke = accentPressed || accentHovered || accentSelected;
            const strokeColor = isDetectedBase ? "#fb7185"
                               : (isAccentStroke && stroke && stroke !== "none"
                                      ? palette["--color-accent"]
                                      : stroke);
            const lineWidth = isDetectedBase ? Math.max(2.2, Number(style.strokeWidth || 1) * 2.0)
                                             : Number(style.strokeWidth || 1) *
                                                   (accentListening ? 2.0
                                                                    : (accentSelected || accentHovered ? 1.8 : 1));
            const drawStroke = strokeColor !== "none" && strokeColor !== undefined &&
                               (isDetectedBase || lineWidth > 0);

            if (!disabled && node.t !== "g") {
                ctx.fillStyle = fill || "transparent";
                ctx.strokeStyle = strokeColor || "transparent";
                ctx.lineWidth = lineWidth;
                if (typeof ctx.setLineDash === "function" && a["stroke-dasharray"]) {
                    ctx.setLineDash(String(a["stroke-dasharray"]).split(/[\s,]+/).map(Number));
                } else if (typeof ctx.setLineDash === "function") {
                    ctx.setLineDash([]);
                }
                ctx.globalAlpha = Math.max(0, Math.min(1,
                    inherited.opacity * (a.opacity !== undefined ? Number(a.opacity) : 1)));
                if (a.fill === "none" || a.stroke === "none" || (a.fill === undefined && node.t !== "g" && inherited.fill === undefined)) {
                }
                if (node.t === "polygon") {
                    const nums = String(a.points || "").trim().split(/[\s,]+/).map(Number);
                    if (nums.length >= 4) {
                        ctx.beginPath();
                        ctx.moveTo(nums[0], nums[1]);
                        for (let i = 2; i + 1 < nums.length; i += 2) {
                            ctx.lineTo(nums[i], nums[i + 1]);
                        }
                        ctx.closePath();
                        if (fill !== "none" && fill !== undefined) { ctx.fill(); }
                        if (drawStroke) { ctx.stroke(); }
                    }
                } else if (node.t === "circle") {
                    let cx = Number(a.cx || 0), cy = Number(a.cy || 0), r = Number(a.r || 0);
                    const testKind = rawTestKind(a);
                    if (testKind) {
                        const side = cx < 0 ? "left" : "right";
                        if (testKind === "range") {
                            r = 45 * rangeFractionFor(side);
                        } else if (testKind === "deadzone") {
                            r = 45 * deadzoneFractionFor(side);
                        } else if (testKind === "raw") {
                            const off = rawOffsetFor(side);
                            cx += off.x * 45;
                            cy += off.y * 45;
                        } else if (testKind === "cal") {
                            const off = liveOffsetFor(side);
                            cx += off.x * 45 * rangeFractionFor(side);
                            cy += off.y * 45 * rangeFractionFor(side);
                        }
                    }
                    ctx.beginPath();
                    ctx.arc(cx, cy, r, 0, Math.PI * 2, false);
                    ctx.closePath();
                    if (fill !== "none" && fill !== undefined) { ctx.fill(); }
                    if (drawStroke) { ctx.stroke(); }
                } else if (node.t === "rect") {
                    const x = Number(a.x || 0), y = Number(a.y || 0);
                    const w = Number(a.width || 0), h = Number(a.height || 0);
                    const rx = Number(a.rx || 0);
                    if (rx > 0) {
                        drawRoundRect(ctx, x, y, w, h, rx);
                    } else {
                        ctx.beginPath();
                        ctx.rect(x, y, w, h);
                    }
                    if (fill !== "none" && fill !== undefined) { ctx.fill(); }
                    if (drawStroke) { ctx.stroke(); }
                } else if (node.t === "line") {
                    ctx.beginPath();
                    ctx.moveTo(Number(a.x1 || 0), Number(a.y1 || 0));
                    ctx.lineTo(Number(a.x2 || 0), Number(a.y2 || 0));
                    if (drawStroke) { ctx.stroke(); }
                } else if (node.t === "path") {
                    tracePath(ctx, a.d);
                    if (fill !== "none" && fill !== undefined) { ctx.fill(); }
                    if (drawStroke) { ctx.stroke(); }
                } else if (node.t === "text") {
                    const size = Number(style.fontSize || 10);
                    const weight = style.fontWeight || "400";
                    const anchor = a["text-anchor"] || inherited.textAnchor || "start";
                    const baseline = a["dominant-baseline"] || inherited.baseline || "alphabetic";
                    ctx.font = weight + " " + size + "px " + theme.fontFamily;
                    ctx.textAlign = anchor === "middle" ? "center" : (anchor === "end" ? "right" : "left");
                    ctx.textBaseline = baseline === "central" || baseline === "middle" ? "middle" : "alphabetic";
                    ctx.fillStyle = resolveColor(style.fill, palette, accentPressed, className) || palette["--ctrl-l-btn-ink"];
                    ctx.fillText(String(node.x ?? ""), Number(a.x || 0), Number(a.y || 0));
                }
            }

            if (node.c && node.c.length) {
                const childInherited = {
                    fill: style.fill,
                    stroke: style.stroke,
                    strokeWidth: style.strokeWidth,
                    opacity: Math.max(0, Math.min(1, inherited.opacity * (a.opacity !== undefined ? Number(a.opacity) : 1))),
                    fontSize: style.fontSize,
                    fontWeight: style.fontWeight,
                    className,
                    stickWhich,
                    textAnchor: a["text-anchor"] || inherited.textAnchor,
                    baseline: a["dominant-baseline"] || inherited.baseline
                };
                drawNodes(ctx, node.c, childInherited, ownButton, palette, activeSet);
            }
            ctx.restore();
        }
    }

    function drawTuner(ctx, palette) {
        if (!connected) return;
        for (const which of Object.keys(sticks)) {
            const stick = sticks[which];
            const active = tuningStick === which;
            if (active) {
                const rangeScale = Math.min(1.35, Math.max(0.5, rangePercentFor(which) / 95));
                const deadzoneRadius = stick.r * deadzoneFractionFor(which);
                ctx.save();
                ctx.strokeStyle = palette["--color-accent"];
                ctx.lineWidth = 1.6;
                if (typeof ctx.setLineDash === "function") ctx.setLineDash([3, 3.5]);
                ctx.beginPath();
                ctx.arc(stick.cx, stick.cy, stick.r * rangeScale, 0, Math.PI * 2);
                ctx.stroke();
                ctx.setLineDash([2, 2.5]);
                ctx.lineWidth = 1.3;
                ctx.globalAlpha = 0.35;
                ctx.fillStyle = palette["--color-accent"];
                ctx.beginPath();
                ctx.arc(stick.cx, stick.cy, deadzoneRadius, 0, Math.PI * 2);
                ctx.fill();
                ctx.globalAlpha = 0.9;
                ctx.beginPath();
                ctx.arc(stick.cx, stick.cy, deadzoneRadius, 0, Math.PI * 2);
                ctx.stroke();
                ctx.restore();
            }
            if (!showBadges || pickMode) continue;
            const pos = badgePosition(stick);
            ctx.save();
            ctx.translate(pos.x, pos.y);
            ctx.beginPath();
            ctx.arc(0, 0, 11, 0, Math.PI * 2);
            ctx.fillStyle = active ? palette["--color-accent"] : palette["--color-dark"];
            ctx.fill();
            ctx.strokeStyle = palette["--color-accent"];
            ctx.lineWidth = 1.4;
            ctx.stroke();
            ctx.strokeStyle = active ? palette["--color-on-accent"] : palette["--color-accent"];
            ctx.lineWidth = 1.6;
            ctx.lineCap = "round";
            ctx.beginPath();
            ctx.moveTo(-5.4, -3.4); ctx.lineTo(5.4, -3.4);
            ctx.moveTo(-5.4, 0); ctx.lineTo(5.4, 0);
            ctx.moveTo(-5.4, 3.4); ctx.lineTo(5.4, 3.4);
            ctx.stroke();
            ctx.fillStyle = active ? palette["--color-on-accent"] : palette["--color-accent"];
            for (const knob of [[-2.1, -3.4], [2.3, 0], [-0.8, 3.4]]) {
                ctx.beginPath();
                ctx.arc(knob[0], knob[1], 1.5, 0, Math.PI * 2);
                ctx.fill();
            }
            ctx.restore();
        }
    }

    Canvas {
        id: canvas
        anchors.fill: parent
        renderTarget: Canvas.Image
        antialiasing: true
        opacity: 1

        onPaint: {
            const ctx = getContext("2d");
            const info = scaleInfo();
            ctx.clearRect(0, 0, canvas.width, canvas.height);
            ctx.setTransform(1, 0, 0, 1, 0, 0);
            const palette = buildPalette();
            ctx.save();
            ctx.translate(info.offsetX + 250 * info.scale, info.offsetY + 168 * info.scale);
            ctx.scale(info.scale, info.scale);
            const activeSet = {};
            const baseInherited = {
                fill: undefined,
                stroke: undefined,
                strokeWidth: 1,
                opacity: 1,
                fontSize: "10",
                fontWeight: "400",
                className: "",
                stickWhich: "",
                textAnchor: "start",
                baseline: "alphabetic"
            };
            drawNodes(ctx, spec.nodes, baseInherited, "", palette, activeSet);
            drawTuner(ctx, palette);
            ctx.restore();
        }
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        enabled: root.interactive && root.connected
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton

        function updateHover(x, y) {
            if (mouse.pressed) return;
            const vp = toView(x, y);
            let hovered = "";
            if (root.showBadges && !root.pickMode) {
                for (const which of Object.keys(sticks)) {
                    const pos = badgePosition(sticks[which]);
                    if (Math.hypot(vp.x - pos.x, vp.y - pos.y) <= 13) {
                        hovered = "tune:" + which;
                    }
                }
            }
            if (!hovered.length) {
                const hit = buttonHit(vp);
                hovered = hit ? hit.id : "";
            }
            if (root.localHover !== hovered) {
                root.localHover = hovered;
                root.controlHovered(hovered);
                canvas.requestPaint();
            }
        }

        onPositionChanged: function(mouseEvent) {
            const x = mouseEvent.x;
            const y = mouseEvent.y;
            if (root.dragStick.length > 0 && mouse.pressed) {
                const stick = sticks[root.dragStick];
                if (stick) {
                    const vp = toView(x, y);
                    let dx = (vp.x - stick.cx) / stick.r;
                    let dy = (vp.y - stick.cy) / stick.r;
                    const mag = Math.hypot(dx, dy);
                    if (mag > 1) { dx /= mag; dy /= mag; }
                    const dz = root.deadzoneFractionFor(root.dragStick);
                    if (Math.hypot(dx, dy) < dz) { dx = 0; dy = 0; }
                    const next = {
                        "left": {"x": root.pointerSticks.left.x, "y": root.pointerSticks.left.y},
                        "right": {"x": root.pointerSticks.right.x, "y": root.pointerSticks.right.y}
                    };
                    next[root.dragStick] = { "x": dx, "y": dy };
                    root.pointerSticks = next;
                    canvas.requestPaint();
                }
            }
            updateHover(x, y);
        }

        onPressed: function(mouseEvent) {
            const vp = toView(mouseEvent.x, mouseEvent.y);
            if (root.showBadges && !root.pickMode) {
                for (const which of Object.keys(sticks)) {
                    const pos = badgePosition(sticks[which]);
                    if (Math.hypot(vp.x - pos.x, vp.y - pos.y) <= 13) {
                        root.tuneRequested(which);
                        return;
                    }
                }
            }
            const hit = buttonHit(vp);
            if (!hit) {
                return;
            }
            if (root.pickMode) {
                root.controlClicked(hit.id);
                return;
            }
            const pressed = Object.assign({}, root.pointerPressed);
            pressed[hit.id] = true;
            root.pointerPressed = pressed;
            root.activeButton = hit.id;
            if (hit.stick) {
                root.dragStick = hit.stick;
                const stick = sticks[hit.stick];
                if (stick) {
                    let dx = (vp.x - stick.cx) / stick.r;
                    let dy = (vp.y - stick.cy) / stick.r;
                    const mag = Math.hypot(dx, dy);
                    if (mag > 1) { dx /= mag; dy /= mag; }
                    const dz = root.deadzoneFractionFor(hit.stick);
                    if (Math.hypot(dx, dy) < dz) { dx = 0; dy = 0; }
                    const next = {
                        "left": {"x": root.pointerSticks.left.x, "y": root.pointerSticks.left.y},
                        "right": {"x": root.pointerSticks.right.x, "y": root.pointerSticks.right.y}
                    };
                    next[hit.stick] = { "x": dx, "y": dy };
                    root.pointerSticks = next;
                }
            }
            root.controlPressed(hit.id);
            canvas.requestPaint();
        }

        onReleased: function(mouseEvent) {
            const active = root.activeButton;
            root.activeButton = "";
            root.dragStick = "";
            const pressed = Object.assign({}, root.pointerPressed);
            if (active.length) {
                delete pressed[active];
            }
            root.pointerPressed = pressed;
            root.pointerSticks = ({"left": {"x": 0, "y": 0}, "right": {"x": 0, "y": 0}});
            if (active.length) {
                root.controlReleased(active);
            }
            canvas.requestPaint();
        }

        onExited: {
            if (root.localHover.length) {
                root.localHover = "";
                root.controlHovered("");
                canvas.requestPaint();
            }
        }
    }
}
