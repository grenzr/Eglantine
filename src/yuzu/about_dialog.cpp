// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <string>
#include <QUrl>
#include <fmt/ranges.h>
#include "common/scm_rev.h"
#include "yuzu/about_dialog.h"

AboutDialog::AboutDialog(QWidget* parent) : QmlDialog(parent) {
    setObjectName(QStringLiteral("aboutDialog"));
    setWindowTitle(tr("About Eglantine"));

    const std::string build_id{Common::g_build_id};
    const std::string display_name = Common::BuildDisplayName();
    const auto override_build =
        fmt::format(fmt::runtime(std::string(Common::g_title_bar_format_idle)), build_id);
    build_name = QString::fromStdString(override_build.empty() ? display_name : override_build);
    build_details = QString::fromStdString(
        fmt::format("{} | {} | {}", std::string{Common::g_build_version},
                    std::string{Common::g_compiler_id}, std::string{Common::g_build_date}));

    Expose(QStringLiteral("about"), this);
    LoadQml(QUrl{QStringLiteral("qrc:/qml/About.qml")});
}

AboutDialog::~AboutDialog() = default;
