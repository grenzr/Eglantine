// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls.Basic as C
import QtQuick.Layouts

Item {
    id: root

    property int page: 0
    property string selectedTheme: quickStart.baseTheme
    property string selectedLanguage: quickStart.language
    property int selectedGraphicsPath: quickStart.graphicsPath
    property int selectedConsoleMode: quickStart.consoleMode
    property string profileName: quickStart.profileName
    property string profileError: ""
    property string selectedController: quickStart.activeController
    property int importStrategy: 0
    property bool clearShaders: true
    property int importEmulatorIndex: 0

    readonly property int lastPage: quickStart.steps.length - 1
    readonly property bool importing: quickStart.importing
    readonly property bool profileValid: profileError.length === 0

    function indexFor(options, value) {
        for (let i = 0; i < options.length; ++i) {
            if (options[i].value === value) {
                return i;
            }
        }
        return 0;
    }

    function themeIndex() {
        return indexFor(quickStart.themes, root.selectedTheme);
    }

    function languageIndex() {
        return indexFor(quickStart.languages, root.selectedLanguage);
    }

    function graphicsPathIndex() {
        return indexFor(quickStart.graphicsPaths, root.selectedGraphicsPath);
    }

    function consoleModeIndex() {
        return indexFor(quickStart.consoleModes, root.selectedConsoleMode);
    }

    function controllerIndex() {
        return indexFor(quickStart.controllers, root.selectedController);
    }

    function graphicsHint() {
        if (root.selectedGraphicsPath === quickStart.graphicsPaths[1].value) {
            return qsTr("Runs Switch 2 NVN games through VTX-HLE. This high-level graphics path shares GPU work with the host for better performance.\nTakes effect the next time a game starts.");
        }
        return qsTr("Runs games through the emulated GPU. Switch 1 games always use this path; use it if an NVN game has graphical issues.\nTakes effect the next time a game starts.");
    }

    function validateProfile() {
        const name = root.profileName.trim();
        if (name.length === 0) {
            root.profileError = qsTr("Enter a profile name.");
        } else if (name.length > 32) {
            root.profileError = qsTr("Use a shorter profile name (at most 32 bytes).");
        } else {
            root.profileError = "";
        }
    }

    function summaryLines() {
        const lines = [];
        lines.push(qsTr("Theme: %1").arg(quickStart.themes[root.themeIndex()].text));
        lines.push(qsTr("Language: %1").arg(quickStart.languages[root.languageIndex()].text));
        lines.push(qsTr("Graphics path: %1").arg(quickStart.graphicsPaths[root.graphicsPathIndex()].text));
        lines.push(qsTr("Console mode: %1").arg(quickStart.consoleModes[root.consoleModeIndex()].text));
        lines.push(qsTr("Profile: %1").arg(root.profileName.trim()));
        lines.push(qsTr("Game folders: %1").arg(quickStart.gameFolders.length));
        lines.push(qsTr("Games discovered: %1").arg(quickStart.games.length));
        lines.push(qsTr("Player 1 controller: %1").arg(quickStart.controllers[root.controllerIndex()].text));
        lines.push(qsTr("Decryption keys: %1").arg(quickStart.keysPresent ? qsTr("Installed") : qsTr("Not installed")));
        lines.push(qsTr("Firmware: %1").arg(quickStart.firmwareVersion.length > 0 ? quickStart.firmwareVersion : qsTr("Not installed")));
        return lines.join("\n");
    }

    function goTo(index) {
        if (root.importing) {
            return;
        }
        root.page = Math.max(0, Math.min(root.lastPage, index));
        if (root.page === 2) {
            root.validateProfile();
        } else if (root.page === 3) {
            quickStart.refreshGames();
        } else if (root.page === 4) {
            quickStart.refreshControllers();
        } else if (root.page === 5) {
            quickStart.refreshContent();
        }
    }

    function finish() {
        root.validateProfile();
        if (!root.profileValid) {
            return;
        }
        quickStart.finish(root.selectedTheme, root.selectedLanguage, root.selectedGraphicsPath,
                          root.selectedConsoleMode, root.profileName, root.selectedController);
    }

    Rectangle {
        anchors.fill: parent
        color: theme.window
    }

    component Heading: Text {
        Layout.fillWidth: true
        color: theme.text
        font.pixelSize: theme.fontSize + 6
        font.bold: true
        wrapMode: Text.Wrap
    }

    component Subtitle: Text {
        Layout.fillWidth: true
        color: theme.muted
        font.pixelSize: theme.fontSize
        wrapMode: Text.Wrap
    }

    component Body: Text {
        Layout.fillWidth: true
        color: theme.text
        font.pixelSize: theme.fontSize
        wrapMode: Text.Wrap
    }

    component Hint: Text {
        Layout.fillWidth: true
        color: theme.placeholderText
        font.pixelSize: theme.fontSize - 1
        wrapMode: Text.Wrap
    }

    component Card: Rectangle {
        default property alias content: cardLayout.data
        Layout.fillWidth: true
        implicitHeight: cardLayout.implicitHeight + 24
        radius: theme.panelRadius
        color: theme.alternateBase
        border.width: 1
        border.color: theme.border
        ColumnLayout {
            id: cardLayout
            anchors.fill: parent
            anchors.margins: 12
            spacing: 10
        }
    }

    component PageScroll: C.ScrollView {
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        contentWidth: availableWidth
        C.ScrollBar.horizontal.policy: C.ScrollBar.AlwaysOff
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.leftMargin: 8
        anchors.rightMargin: 8
        anchors.topMargin: 16
        anchors.bottomMargin: 16
        spacing: 12

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 16

            ColumnLayout {
                Layout.preferredWidth: 190
                Layout.fillHeight: true
                spacing: 2

                Repeater {
                    model: quickStart.steps
                    delegate: C.Button {
                        id: stepButton
                        required property var modelData
                        required property int index
                        Layout.fillWidth: true
                        enabled: !root.importing
                        implicitHeight: 32
                        flat: true
                        hoverEnabled: true
                        background: Rectangle {
                            radius: 7
                            color: index === root.page ? theme.highlight
                                                      : (stepButton.hovered ? theme.midlight : "transparent")
                        }
                        contentItem: RowLayout {
                            spacing: 8
                            Image {
                                Layout.preferredWidth: 14
                                Layout.preferredHeight: 14
                                sourceSize: Qt.size(width, height)
                                source: theme.iconUrl(modelData.icon, theme.text)
                            }
                            Text {
                                Layout.fillWidth: true
                                text: modelData.name
                                color: index === root.page ? theme.highlightedText : theme.text
                                font.pixelSize: theme.fontSize
                                elide: Text.ElideRight
                            }
                        }
                        onClicked: root.goTo(index)
                    }
                }
                Item {
                    Layout.fillHeight: true
                }
            }

            StackLayout {
                id: pages
                Layout.fillWidth: true
                Layout.fillHeight: true
                currentIndex: root.page

                PageScroll {
                    ColumnLayout {
                        width: parent.width
                        spacing: 12

                        Card {
                            RowLayout {
                                spacing: 14
                                Image {
                                    Layout.preferredWidth: 40
                                    Layout.preferredHeight: 40
                                    sourceSize: Qt.size(width, height)
                                    source: theme.iconUrl("sparkles", theme.text)
                                }
                                ColumnLayout {
                                    Heading {
                                        text: qsTr("Welcome to Eglantine")
                                    }
                                    Body {
                                        text: qsTr("Version %1").arg(quickStart.version)
                                    }
                                    RowLayout {
                                        Body {
                                            Layout.preferredWidth: 80
                                            text: qsTr("Theme")
                                        }
                                        SettingsComboBox {
                                            Layout.preferredWidth: 220
                                            options: quickStart.themes
                                            currentIndex: root.themeIndex()
                                            onActivated: index => {
                                                root.selectedTheme = quickStart.themes[index].value;
                                                quickStart.previewTheme(root.selectedTheme);
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        Body {
                            text: qsTr("Eglantine is an open-source emulator for Nintendo Switch and Nintendo Switch 2 games on Windows, Linux and macOS.")
                        }

                        Card {
                            Repeater {
                                model: [
                                    { icon: "download", text: qsTr("Import saves and settings from another emulator") },
                                    { icon: "settings", text: qsTr("Choose a theme, language and graphics path") },
                                    { icon: "layout-grid", text: qsTr("Add your game folders") },
                                    { icon: "gamepad-2", text: qsTr("Set up Player 1's controller") }
                                ]
                                delegate: RowLayout {
                                    required property var modelData
                                    spacing: 10
                                    Image {
                                        Layout.preferredWidth: 16
                                        Layout.preferredHeight: 16
                                        sourceSize: Qt.size(width, height)
                                        source: theme.iconUrl(modelData.icon, theme.text)
                                    }
                                    Body {
                                        text: modelData.text
                                    }
                                }
                            }
                        }

                        Hint {
                            text: qsTr("Everything can be changed later in Emulation > Configure. You can reopen this guide from Help > Quick Start.")
                        }
                        Item {
                            Layout.fillHeight: true
                        }
                    }
                }

                PageScroll {
                    ColumnLayout {
                        width: parent.width
                        spacing: 12

                        Heading {
                            text: qsTr("Import from another emulator")
                        }
                        Subtitle {
                            text: qsTr("Bring over saves, installed content, game folders and settings from an emulator you already use. Eglantine backs up any existing data before replacing it.")
                        }
                        Body {
                            visible: quickStart.emulators.length === 0
                            text: qsTr("No other emulator data was found on this computer. You can continue and import later from Help > Quick Start.")
                        }
                        Card {
                            visible: quickStart.emulators.length > 0
                            Body {
                                text: qsTr("Emulator")
                            }
                            SettingsComboBox {
                                Layout.fillWidth: true
                                options: quickStart.emulators
                                currentIndex: 0
                                enabled: !quickStart.importing && !quickStart.importDone
                                onActivated: index => root.importEmulatorIndex = quickStart.emulators[index].value
                            }
                            Body {
                                text: qsTr("Method")
                            }
                            SettingsComboBox {
                                Layout.fillWidth: true
                                options: [
                                    { text: qsTr("Copy"), value: 0 },
                                    { text: qsTr("Move"), value: 1 },
                                    { text: qsTr("Share folder"), value: 2 }
                                ]
                                currentIndex: root.importStrategy
                                enabled: !quickStart.importing && !quickStart.importDone
                                onActivated: index => {
                                    root.importStrategy = index;
                                    quickStart.setImportStrategy(index);
                                }
                            }
                            Hint {
                                text: quickStart.importHint
                            }
                            SettingsCheckBox {
                                text: qsTr("Clear shader cache")
                                checked: root.clearShaders
                                enabled: quickStart.clearShadersEnabled
                                onToggled: root.clearShaders = checked
                            }
                            RowLayout {
                                SettingsButton {
                                    text: quickStart.importing ? qsTr("Importing...") : qsTr("Import data")
                                    enabled: !quickStart.importing && !quickStart.importDone && quickStart.emulators.length > 0
                                    onClicked: quickStart.startImport(root.importEmulatorIndex, root.importStrategy, root.clearShaders)
                                }
                                C.BusyIndicator {
                                    Layout.preferredWidth: 20
                                    Layout.preferredHeight: 20
                                    running: quickStart.importing
                                    visible: quickStart.importing
                                }
                                Item {
                                    Layout.fillWidth: true
                                }
                            }
                            Hint {
                                text: quickStart.importStatus
                            }
                        }
                        Item {
                            Layout.fillHeight: true
                        }
                    }
                }

                PageScroll {
                    ColumnLayout {
                        width: parent.width
                        spacing: 12

                        Heading {
                            text: qsTr("Quick settings")
                        }
                        Subtitle {
                            text: qsTr("Choose the basics. These are saved when you finish and can be changed later in Emulation > Configure.")
                        }
                        Card {
                            Body {
                                text: qsTr("Theme")
                            }
                            SettingsComboBox {
                                Layout.fillWidth: true
                                options: quickStart.themes
                                currentIndex: root.themeIndex()
                                onActivated: index => {
                                    root.selectedTheme = quickStart.themes[index].value;
                                    quickStart.previewTheme(root.selectedTheme);
                                }
                            }
                            Body {
                                text: qsTr("Language")
                            }
                            SettingsComboBox {
                                Layout.fillWidth: true
                                options: quickStart.languages
                                currentIndex: root.languageIndex()
                                onActivated: index => root.selectedLanguage = quickStart.languages[index].value
                            }
                        }
                        Card {
                            Body {
                                text: qsTr("Graphics path")
                            }
                            SettingsComboBox {
                                Layout.fillWidth: true
                                options: quickStart.graphicsPaths
                                currentIndex: root.graphicsPathIndex()
                                onActivated: index => root.selectedGraphicsPath = quickStart.graphicsPaths[index].value
                            }
                            Body {
                                text: qsTr("Console mode")
                            }
                            SettingsComboBox {
                                Layout.fillWidth: true
                                options: quickStart.consoleModes
                                currentIndex: root.consoleModeIndex()
                                onActivated: index => root.selectedConsoleMode = quickStart.consoleModes[index].value
                            }
                            Hint {
                                text: root.graphicsHint()
                            }
                        }
                        Card {
                            Body {
                                text: qsTr("Profile name")
                            }
                            C.TextField {
                                id: profileField
                                Layout.fillWidth: true
                                text: quickStart.profileName
                                maximumLength: 64
                                onTextChanged: {
                                    root.profileName = text;
                                    root.validateProfile();
                                }
                            }
                            Text {
                                Layout.fillWidth: true
                                visible: root.profileError.length > 0
                                text: root.profileError
                                color: theme.highlight
                                wrapMode: Text.Wrap
                                font.pixelSize: theme.fontSize - 1
                            }
                            Hint {
                                text: qsTr("The profile name is shown in the emulator and in games that read the user name.")
                            }
                        }
                        Item {
                            Layout.fillHeight: true
                        }
                    }
                }

                PageScroll {
                    ColumnLayout {
                        width: parent.width
                        spacing: 10

                        Heading {
                            text: qsTr("Add your games")
                        }
                        Subtitle {
                            text: qsTr("Add folders containing your games. Supported files include NSP, XCI, NCA, NRO and NX. Eglantine scans each folder and lists what it finds.")
                        }
                        RowLayout {
                            Body {
                                font.bold: true
                                text: qsTr("Game folders")
                            }
                            Item {
                                Layout.fillWidth: true
                            }
                            SettingsButton {
                                text: qsTr("Add Folder...")
                                onClicked: quickStart.addGameFolder()
                            }
                        }
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 150
                            radius: theme.controlRadius
                            color: theme.base
                            border.width: 1
                            border.color: theme.border
                            C.ScrollView {
                                anchors.fill: parent
                                anchors.margins: 6
                                clip: true
                                ColumnLayout {
                                    width: parent.width
                                    Repeater {
                                        model: quickStart.gameFolders
                                        delegate: SettingsCheckBox {
                                            required property var modelData
                                            Layout.fillWidth: true
                                            text: modelData.label
                                            checked: modelData.deepScan
                                            enabled: !modelData.builtIn
                                            onToggled: {
                                                if (!modelData.builtIn) {
                                                    quickStart.setFolderDeepScan(modelData.path, checked);
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                        Hint {
                            text: qsTr("Check a folder to scan its subfolders.")
                        }
                        Hint {
                            text: qsTr("Switch 1 game files need decryption keys. Install them on the Firmware & keys page if Switch 1 games do not appear.")
                        }
                        RowLayout {
                            Body {
                                text: quickStart.gamesSummary
                            }
                            C.BusyIndicator {
                                Layout.preferredWidth: 18
                                Layout.preferredHeight: 18
                                running: quickStart.scanning
                                visible: quickStart.scanning
                            }
                        }
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            Layout.minimumHeight: 120
                            radius: theme.controlRadius
                            color: theme.base
                            border.width: 1
                            border.color: theme.border
                            C.ScrollView {
                                anchors.fill: parent
                                anchors.margins: 6
                                clip: true
                                ListView {
                                    id: gamesList
                                    model: quickStart.games
                                    delegate: Item {
                                        required property var modelData
                                        width: gamesList.width
                                        height: 34
                                        RowLayout {
                                            anchors.fill: parent
                                            Text {
                                                Layout.fillWidth: true
                                                text: modelData.title
                                                color: theme.text
                                                font.pixelSize: theme.fontSize
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                Layout.preferredWidth: 260
                                                text: modelData.path
                                                color: theme.placeholderText
                                                font.pixelSize: theme.fontSize - 1
                                                elide: Text.ElideMiddle
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                PageScroll {
                    ColumnLayout {
                        width: parent.width
                        spacing: 12

                        Heading {
                            text: qsTr("Set up a controller")
                        }
                        Subtitle {
                            text: qsTr("Choose the device for Player 1. The keyboard works out of the box; connect a controller before choosing it. You can remap buttons later in Emulation > Configure > Controls.")
                        }
                        Card {
                            Body {
                                text: qsTr("Player 1 device")
                            }
                            SettingsComboBox {
                                Layout.fillWidth: true
                                objectName: "quickStartControllerCombo"
                                accessibleName: qsTr("Player 1 device")
                                options: quickStart.controllers
                                currentIndex: root.controllerIndex()
                                onActivated: index => root.selectedController = quickStart.controllers[index].value
                            }
                            Hint {
                                text: qsTr("Controllers are detected when you open this page. If you connected one while Eglantine is running, refresh the list.")
                            }
                            RowLayout {
                                Item {
                                    Layout.fillWidth: true
                                }
                                SettingsButton {
                                    text: qsTr("Refresh devices")
                                    onClicked: quickStart.refreshControllers()
                                }
                            }
                        }
                        Item {
                            Layout.fillHeight: true
                        }
                    }
                }

                PageScroll {
                    ColumnLayout {
                        width: parent.width
                        spacing: 12

                        Heading {
                            text: qsTr("Firmware and keys (optional)")
                        }
                        Subtitle {
                            text: qsTr("Switch 2 games do not need keys or firmware. Install them only if you want to use Switch 1 games or features that need them.")
                        }
                        Card {
                            RowLayout {
                                Body {
                                    Layout.preferredWidth: 160
                                    text: qsTr("Decryption keys")
                                }
                                Body {
                                    text: quickStart.keysPresent ? qsTr("Installed") : qsTr("Not installed")
                                }
                            }
                            RowLayout {
                                Body {
                                    Layout.preferredWidth: 160
                                    text: qsTr("Firmware")
                                }
                                Body {
                                    text: quickStart.firmwareVersion.length > 0 ? quickStart.firmwareVersion : qsTr("Not installed")
                                }
                            }
                        }
                        Card {
                            SettingsButton {
                                Layout.fillWidth: true
                                text: qsTr("Install Decryption Keys...")
                                onClicked: quickStart.installKeys()
                            }
                            SettingsButton {
                                Layout.fillWidth: true
                                text: qsTr("Install Firmware from Folder...")
                                onClicked: quickStart.installFirmwareFolder()
                            }
                            SettingsButton {
                                Layout.fillWidth: true
                                text: qsTr("Install Firmware from ZIP...")
                                onClicked: quickStart.installFirmwareZip()
                            }
                        }
                        Hint {
                            text: qsTr("You can also install or change these later from the Tools menu.")
                        }
                        Item {
                            Layout.fillHeight: true
                        }
                    }
                }

                PageScroll {
                    ColumnLayout {
                        width: parent.width
                        spacing: 12

                        RowLayout {
                            spacing: 12
                            Image {
                                Layout.preferredWidth: 28
                                Layout.preferredHeight: 28
                                sourceSize: Qt.size(width, height)
                                source: theme.iconUrl("checked", theme.text)
                            }
                            Heading {
                                text: qsTr("You're all set")
                            }
                        }
                        Subtitle {
                            text: qsTr("Click Finish to save your choices and open Eglantine. You can change these settings at any time.")
                        }
                        Card {
                            Text {
                                Layout.fillWidth: true
                                color: theme.text
                                font.pixelSize: theme.fontSize
                                text: root.summaryLines()
                            }
                        }
                        Hint {
                            text: qsTr("You can reopen this guide from Help > Quick Start.")
                        }
                        Item {
                            Layout.fillHeight: true
                        }
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            SettingsButton {
                text: qsTr("Skip setup")
                visible: root.page < root.lastPage
                enabled: !root.importing
                onClicked: quickStart.skip()
            }
            Item {
                Layout.fillWidth: true
            }
            SettingsButton {
                text: qsTr("Back")
                enabled: !root.importing && root.page > 0
                onClicked: root.goTo(root.page - 1)
            }
            SettingsButton {
                text: root.page === root.lastPage ? qsTr("Finish") : qsTr("Next")
                enabled: !root.importing && (root.page !== 2 || root.profileValid)
                onClicked: {
                    if (root.page === root.lastPage) {
                        root.finish();
                    } else {
                        root.goTo(root.page + 1);
                    }
                }
            }
        }
    }
}
