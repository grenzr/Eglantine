// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtWebEngine

Item {
    id: root

    property alias url: view.url
    property alias zoomFactor: view.zoomFactor

    focus: true

    function runScript(token, source) {
        view.runJavaScript(source, function(result) {
            webApplet.scriptFinished(token, result);
        });
    }

    WebEngineView {
        id: view
        objectName: "webView"
        anchors.fill: parent
        focus: true

        settings.localContentCanAccessRemoteUrls: true
        settings.fullScreenSupportEnabled: true
        settings.allowRunningInsecureContent: true
        settings.focusOnNavigationEnabled: true
        settings.allowWindowActivationFromJavaScript: true
        settings.showScrollBars: false

        onWindowCloseRequested: webApplet.windowCloseRequested(view.url)
    }
}
