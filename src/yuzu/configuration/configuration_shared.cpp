// SPDX-FileCopyrightText: 2016 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <memory>
#include <type_traits>
#include <vector>
#include <QCoreApplication>
#include "yuzu/configuration/configuration_shared.h"
#include "yuzu/util/qml_message_box.h"

namespace ConfigurationShared {

RestartChoice AskRestart(QWidget* parent, const Settings::RestartChanges& changes,
                         bool game_running) {
    const bool emulator = changes.RequiresEmulatorRestart();
    if (!emulator && (!changes.RequiresGameRestart() || !game_running)) {
        return RestartChoice::Later;
    }

    const auto translate = [](const char* text) {
        return QCoreApplication::translate("ConfigurationShared", text);
    };

    QString text;
    if (emulator) {
        text = translate("Some changed settings take effect only after Eglantine "
                         "restarts.\n\nRestart Eglantine now?");
        if (game_running) {
            text += translate("\n\nRestarting Eglantine stops the running game. You will be "
                              "asked to confirm before unsaved progress is lost.");
        }
    } else {
        text = translate("Some changed settings take effect only after the game restarts."
                         "\n\nRestart the game now? You will be asked to confirm before "
                         "unsaved progress is lost.");
    }

    QmlMessageBox box{parent, QmlMessageBox::Icon::Question, translate("Restart Required"), text};
    box.setObjectName(QStringLiteral("restartRequiredDialog"));
    const int restart = box.AddButton(translate("Restart Now"), QmlMessageBox::Role::Accept,
                                      QStringLiteral("restartNowButton"));
    const int later = box.AddButton(translate("Later"), QmlMessageBox::Role::Reject,
                                    QStringLiteral("restartLaterButton"));
    box.SetDefaultButton(later);
    box.SetEscapeButton(later);
    if (box.Exec() != restart) {
        return RestartChoice::Later;
    }
    return emulator ? RestartChoice::Emulator : RestartChoice::Game;
}

Tab::Tab(std::shared_ptr<std::vector<Tab*>> group, QWidget* parent) : QWidget(parent) {
    if (group != nullptr) {
        group->push_back(this);
    }
}

Tab::~Tab() = default;

}
