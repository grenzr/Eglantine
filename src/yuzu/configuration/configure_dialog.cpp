// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: 2016 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <memory>
#include <utility>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QPalette>
#include <QPointer>
#include <QPushButton>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWidget>
#include <QResizeEvent>
#include <QScreen>
#include <QScrollArea>
#include <QTabWidget>
#include <QTimer>
#include <QUrl>
#include "common/logging.h"
#include "common/settings.h"
#include "common/settings_enums.h"
#include "core/core.h"
#include "qt_common/config/uisettings.h"
#include "qt_common/util/vk.h"
#include "ui_configure.h"
#include "yuzu/configuration/configure_applets.h"
#include "yuzu/configuration/configure_audio.h"
#include "yuzu/configuration/configure_cpu.h"
#include "yuzu/configuration/configure_debug_tab.h"
#include "yuzu/configuration/configure_dialog.h"
#include "yuzu/configuration/configure_filesystem.h"
#include "yuzu/configuration/configure_general.h"
#include "yuzu/configuration/configure_frame_generation.h"
#include "yuzu/configuration/configure_graphics.h"
#include "yuzu/configuration/configure_graphics_advanced.h"
#include "yuzu/configuration/configure_graphics_extensions.h"
#include "yuzu/configuration/configure_hotkeys.h"
#include "yuzu/configuration/configure_input.h"
#include "yuzu/configuration/configure_input_player.h"
#include "yuzu/configuration/configure_network.h"
#include "yuzu/configuration/configure_performance.h"
#include "yuzu/configuration/configure_profile_manager.h"
#include "yuzu/configuration/configure_search.h"
#include "yuzu/configuration/setting_row.h"
#include "yuzu/configuration/configure_system.h"
#include "yuzu/configuration/configure_ui.h"
#include "yuzu/configuration/configure_web.h"
#include "yuzu/hotkeys.h"

ConfigureDialog::ConfigureDialog(QWidget* parent, HotkeyRegistry& registry_,
                                 InputCommon::InputSubsystem* input_subsystem,
                                 std::vector<VkDeviceInfo::Record>& vk_device_records,
                                 Core::System& system_, bool enable_web_config)
    : QDialog(parent), ui{std::make_unique<Ui::ConfigureDialog>()}, registry(registry_),
      system{system_},
      builder{std::make_unique<ConfigurationShared::Builder>(this, !system_.IsPoweredOn())},
      applets_tab{std::make_unique<ConfigureApplets>(system_, nullptr, *builder, this)},
      audio_tab{std::make_unique<ConfigureAudio>(system_, nullptr, *builder, this)},
      cpu_tab{std::make_unique<ConfigureCpu>(system_, nullptr, *builder, this)},
      debug_tab_tab{std::make_unique<ConfigureDebugTab>(system_, this)},
      filesystem_tab{std::make_unique<ConfigureFilesystem>(this)},
      general_tab{std::make_unique<ConfigureGeneral>(system_, nullptr, *builder, this)},
      graphics_advanced_tab{
          std::make_unique<ConfigureGraphicsAdvanced>(system_, nullptr, *builder, this)},
      graphics_extensions_tab{
          std::make_unique<ConfigureGraphicsExtensions>(system_, nullptr, *builder, this)},
      frame_gen_tab{std::make_unique<ConfigureFrameGeneration>(system_, nullptr, *builder, this)},
      ui_tab{std::make_unique<ConfigureUi>(system_, this)},
      graphics_tab{std::make_unique<ConfigureGraphics>(
          system_, vk_device_records, [&]() { graphics_advanced_tab->ExposeComputeOption(); },
          [this](Settings::AspectRatio ratio, Settings::ResolutionSetup setup) {
              ui_tab->UpdateScreenshotInfo(ratio, setup);
          },
          nullptr, *builder, this)},
      hotkeys_tab{std::make_unique<ConfigureHotkeys>(system_.HIDCore(), this)},
      input_tab{std::make_unique<ConfigureInput>(system_, this)},
      network_tab{std::make_unique<ConfigureNetwork>(system_, this)},
      performance_state{std::make_unique<Performance::State>()},
      performance_gpu_tab{
          std::make_unique<ConfigureGpu>(*performance_state, vk_device_records, this)},
      performance_shaders_tab{
          std::make_unique<ConfigureShaders>(system_, *builder, vk_device_records, this)},
      performance_ram_tab{std::make_unique<ConfigureRam>(system_, *builder, this)},
      profile_tab{std::make_unique<ConfigureProfileManager>(system_, this)},
      system_tab{std::make_unique<ConfigureSystem>(system_, nullptr, *builder, this)},
      web_tab{std::make_unique<ConfigureWeb>(this)} {
    Settings::SetConfiguringGlobal(true);

    ui->setupUi(this);
    ui->buttonBox->button(QDialogButtonBox::Ok)
        ->setObjectName(QStringLiteral("configureAcceptButton"));

    input_tab->hide();

    web_tab->SetWebServiceConfigEnabled(enable_web_config);
    hotkeys_tab->Populate(registry);

    input_tab->Initialize(input_subsystem);

    general_tab->SetResetCallback([&] { this->close(); });

    search = std::make_unique<SettingsSearch>(this);
    UpdateSearchColors();
    search->SetActivateHandler([this](int category, int tab, QObject* target) {
        ActivateSearchResult(category, tab, target);
    });
    search_results = std::make_unique<QQuickWidget>(this);
    search_results->setObjectName(QStringLiteral("settingsSearchResults"));
    search_results->setResizeMode(QQuickWidget::SizeRootObjectToView);
    search_results->setClearColor(Qt::transparent);
    search_results->setAttribute(Qt::WA_TranslucentBackground);
    search_results->setFocusPolicy(Qt::NoFocus);
    search_results->rootContext()->setContextProperty(QStringLiteral("settingsSearch"), search.get());
    search_results->setSource(QUrl(QStringLiteral("qrc:/qml/SettingsSearchResults.qml")));
    search_results->hide();
    connect(search.get(), &SettingsSearch::resultsVisibleChanged, this, [this] {
        UpdateSearchPopup();
    });
    connect(search.get(), &SettingsSearch::resultsChanged, this, [this] {
        UpdateSearchPopup();
    });
    connect(ui->categoryStack, &QStackedWidget::currentChanged, this, [this](int) {
        if (search) {
            search->dismiss();
        }
        UpdateSearchPopup();
    });

    SetConfiguration();
    PopulateSelectionList();
    applied_settings = CaptureState();

    connect(ui_tab.get(), &ConfigureUi::LanguageChanged, this, &ConfigureDialog::OnLanguageChanged);
    connect(general_tab.get(), &ConfigureGeneral::ExternalContentDirsChanged, this,
            &ConfigureDialog::ExternalContentDirsChanged);
    connect(general_tab.get(), &ConfigureGeneral::OpenVersionManagerRequested, this, [this] {
        emit OpenVersionManagerRequested();
        accept();
    });
    connect(general_tab.get(), &ConfigureGeneral::LaunchExperimentalBuildRequested, this,
            [this](const QString& install_dir) {
                emit LaunchExperimentalBuildRequested(install_dir);
                accept();
            });
    connect(ui->selectorList, &QListWidget::currentRowChanged, ui->categoryStack,
            &QStackedWidget::setCurrentIndex);

    if (system.IsPoweredOn()) {
        QPushButton* apply_button = ui->buttonBox->addButton(QDialogButtonBox::Apply);
        connect(apply_button, &QAbstractButton::clicked, this,
                &ConfigureDialog::HandleApplyButtonClicked);
    }

    for (auto* button : ui->buttonBox->buttons()) {
        button->setIcon({});
    }

    ui->selectorList->setCurrentRow(0);
    const QSize available = screen()->availableGeometry().size() - QSize{48, 64};
    resize(sizeHint().expandedTo(QSize{1150, 780}).boundedTo(available));

    ui->buttonBox->setFocus();
}

ConfigureDialog::~ConfigureDialog() {
    for (auto* field : findChildren<QQuickWidget*>(QStringLiteral("settingsSearchField"))) {
        delete field;
    }
}

void ConfigureDialog::SetConfiguration() {}

void ConfigureDialog::ApplyConfiguration() {
    general_tab->ApplyConfiguration();
    ui_tab->ApplyConfiguration();
    system_tab->ApplyConfiguration();
    profile_tab->ApplyConfiguration();
    filesystem_tab->ApplyConfiguration();
    input_tab->ApplyConfiguration();
    hotkeys_tab->ApplyConfiguration(registry);
    cpu_tab->ApplyConfiguration();
    graphics_tab->ApplyConfiguration();
    graphics_advanced_tab->ApplyConfiguration();
    graphics_extensions_tab->ApplyConfiguration();
    frame_gen_tab->ApplyConfiguration();
    performance_state->Apply();
    performance_shaders_tab->ApplyConfiguration();
    performance_ram_tab->ApplyConfiguration();
    audio_tab->ApplyConfiguration();
    debug_tab_tab->ApplyConfiguration();
    web_tab->ApplyConfiguration();
    network_tab->ApplyConfiguration();
    applets_tab->ApplyConfiguration();
    system.ApplySettings();
    Settings::LogSettings();

    Settings::SettingsSnapshot current = CaptureState();
    const Settings::RestartChanges changes = Settings::CompareSettings(applied_settings, current);
    applied_settings = std::move(current);
    RequestRestart(changes);
}

Settings::SettingsSnapshot ConfigureDialog::CaptureState() const {
    Settings::SettingsSnapshot snapshot =
        Settings::CaptureSettings({&Settings::values.linkage, &UISettings::values.linkage});
    Settings::CaptureSettingValue(snapshot, "nx2_switches", performance_state->Fingerprint(),
                                  Settings::RestartRequirement::Emulator);
    return snapshot;
}

void ConfigureDialog::RequestRestart(const Settings::RestartChanges& changes) {
    if (!changes.RequiresAnyRestart()) {
        return;
    }
    const auto choice =
        ConfigurationShared::AskRestart(this, changes, system.IsPoweredOn());
    if (choice == ConfigurationShared::RestartChoice::Emulator) {
        emit RestartEmulatorRequested();
    } else if (choice == ConfigurationShared::RestartChoice::Game) {
        emit RestartGameRequested();
    } else {
        return;
    }
    if (isVisible()) {
        reject();
    }
}

void ConfigureDialog::changeEvent(QEvent* event) {
    if (event->type() == QEvent::LanguageChange) {
        RetranslateUI();
    } else if (event->type() == QEvent::PaletteChange ||
               event->type() == QEvent::ApplicationPaletteChange) {
        UpdateSearchColors();
    }

    QDialog::changeEvent(event);
}

void ConfigureDialog::keyPressEvent(QKeyEvent* event) {
    if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) &&
        qobject_cast<QQuickWidget*>(focusWidget()) != nullptr) {
        event->accept();
        return;
    }
    QDialog::keyPressEvent(event);
}

void ConfigureDialog::resizeEvent(QResizeEvent* event) {
    QDialog::resizeEvent(event);
    UpdateSearchPopup();
}

void ConfigureDialog::UpdateSearchColors() {
    if (search) {
        search->SetPalette(palette());
    }
}

void ConfigureDialog::UpdateSearchPopup() {
    if (!search || !search_results) {
        return;
    }
    if (!search->resultsVisible()) {
        search_results->hide();
        return;
    }
    constexpr int popup_width = 380;
    const int count = search->resultCount();
    const int rows = std::min(count, 6);
    const int popup_height = count == 0 ? 64 : 12 + rows * 46;
    auto* tabs = qobject_cast<QTabWidget*>(ui->categoryStack->currentWidget());
    auto* field = tabs != nullptr
                      ? tabs->findChild<QQuickWidget*>(QStringLiteral("settingsSearchField"))
                      : nullptr;
    int x = width() - popup_width - 16;
    int y = 48;
    if (field != nullptr) {
        const QPoint origin = field->mapTo(this, QPoint(0, 0));
        x = origin.x() + field->width() - popup_width;
        y = origin.y() + field->height() + 4;
    }
    x = std::clamp(x, 8, std::max(8, width() - popup_width - 8));
    y = std::clamp(y, 8, std::max(8, height() - popup_height - 8));
    search_results->setGeometry(x, y, popup_width, popup_height);
    search_results->show();
    search_results->raise();
}

void ConfigureDialog::ActivateSearchResult(int category, int tab, QObject* target) {
    if (category < 0 || category >= ui->selectorList->count()) {
        return;
    }
    ui->selectorList->setCurrentRow(category);
    auto* tabs = qobject_cast<QTabWidget*>(ui->categoryStack->widget(category));
    if (tabs == nullptr) {
        return;
    }
    if (tab >= 0 && tab < tabs->count()) {
        tabs->setCurrentIndex(tab);
    }
    QPointer<QObject> target_guard = target;
    QTimer::singleShot(0, this, [this, target_guard] {
        QObject* target_object = target_guard.data();
        if (target_object == nullptr) {
            return;
        }
        if (auto* row = qobject_cast<ConfigurationShared::SettingRow*>(target_object)) {
            auto* view = qobject_cast<QQuickWidget*>(row->parent());
            if (view == nullptr) {
                for (QObject* ancestor = row->parent(); ancestor != nullptr;
                     ancestor = ancestor->parent()) {
                    view = qobject_cast<QQuickWidget*>(ancestor);
                    if (view != nullptr) {
                        break;
                    }
                }
            }
            row->highlight();
            if (view != nullptr) {
                view->setFocus(Qt::OtherFocusReason);
                if (QQuickItem* root = view->rootObject()) {
                    QMetaObject::invokeMethod(
                        root, "revealSetting",
                        Q_ARG(QVariant, QVariant::fromValue(static_cast<QObject*>(row))));
                }
            }
            return;
        }
        auto* widget = qobject_cast<QWidget*>(target_object);
        if (widget == nullptr) {
            return;
        }
        for (QWidget* parent = widget->parentWidget(); parent != nullptr;
             parent = parent->parentWidget()) {
            if (auto* scroll = qobject_cast<QScrollArea*>(parent)) {
                scroll->ensureWidgetVisible(widget, 30, 30);
                break;
            }
        }
        QWidget* focus = widget;
        if (focus->focusPolicy() == Qt::NoFocus) {
            const auto children = focus->findChildren<QWidget*>();
            for (QWidget* child : children) {
                if (child->isVisibleTo(focus) && child->focusPolicy() != Qt::NoFocus) {
                    focus = child;
                    break;
                }
            }
        }
        if (focus->focusPolicy() != Qt::NoFocus) {
            focus->setFocus(Qt::OtherFocusReason);
        }
        HighlightSearchTarget(widget);
    });
}

void ConfigureDialog::HighlightSearchTarget(QWidget* target) {
    if (target == nullptr) {
        return;
    }
    auto* overlay = new QFrame(this);
    overlay->setObjectName(QStringLiteral("settingsSearchHighlight"));
    overlay->setAttribute(Qt::WA_TransparentForMouseEvents);
    overlay->setStyleSheet(
        QStringLiteral("QFrame#settingsSearchHighlight { border: 2px solid %1; border-radius: 4px; "
                       "background: transparent; }")
            .arg(palette().color(QPalette::Highlight).name()));
    const QPoint top_left = target->mapTo(this, QPoint(0, 0));
    const QRect rect = QRect(top_left, target->size()).intersected(contentsRect());
    if (rect.isEmpty()) {
        overlay->deleteLater();
        return;
    }
    overlay->setGeometry(rect.adjusted(-2, -2, 2, 2));
    overlay->show();
    overlay->raise();
    QTimer::singleShot(1200, overlay, &QObject::deleteLater);
}

void ConfigureDialog::RetranslateUI() {
    ui->retranslateUi(this);
    PopulateSelectionList();
}

void ConfigureDialog::HandleApplyButtonClicked() {
    UISettings::values.configuration_applied = true;
    ApplyConfiguration();
}

void ConfigureDialog::PopulateSelectionList() {
    QList<QWidget*> general_tabs{general_tab.get()};
    if (QWidget* const updates_page = general_tab->UpdatesPage()) {
        general_tabs.push_back(updates_page);
    }
    general_tabs.append({hotkeys_tab.get(), ui_tab.get(), web_tab.get(), debug_tab_tab.get()});

    const std::array<std::pair<QString, QList<QWidget*>>, 7> items{
        {{tr("General"), general_tabs},
         {tr("System"),
          {system_tab.get(), profile_tab.get(), network_tab.get(), filesystem_tab.get(),
           applets_tab.get()}},
         {tr("CPU"), {cpu_tab.get()}},
         {tr("Graphics"),
          {graphics_tab.get(), graphics_advanced_tab.get(), graphics_extensions_tab.get(),
           frame_gen_tab.get()}},
         {tr("Performance"),
          {performance_gpu_tab.get(), performance_shaders_tab.get(), performance_ram_tab.get()}},
         {tr("Audio"), {audio_tab.get()}},
         {tr("Controls"), input_tab->GetSubTabs()}},
    };

    std::vector<SettingsSearch::Page> search_pages;
    int row = -1;
    for (const auto& [name, pages] : items) {
        ++row;
        QTabWidget* tabs = qobject_cast<QTabWidget*>(ui->categoryStack->widget(row));
        if (tabs != nullptr) {
            if (auto* item = ui->selectorList->item(row)) {
                item->setText(name);
            }
            for (int i = 0; i < tabs->count(); ++i) {
                tabs->setTabText(i, pages[i]->accessibleName());
            }
        } else {
            auto* item = new QListWidgetItem(name, ui->selectorList);
            item->setSizeHint(QSize{0, 32});
            tabs = new QTabWidget(ui->categoryStack);
            ui->categoryStack->addWidget(tabs);
            for (auto* page : pages) {
                QWidget* container = page;
                if (!qobject_cast<QScrollArea*>(page)) {
                    auto* scroll = new QScrollArea(tabs);
                    scroll->setFrameShape(QFrame::NoFrame);
                    scroll->setWidgetResizable(true);
                    scroll->viewport()->setBackgroundRole(QPalette::Window);
                    if (auto* layout = page->layout();
                        layout && layout->sizeConstraint() == QLayout::SetDefaultConstraint) {
                        layout->setSizeConstraint(QLayout::SetMinimumSize);
                    }
                    scroll->setWidget(page);
                    container = scroll;
                }
                const int index = tabs->addTab(container, page->accessibleName());
                if (page == profile_tab.get()) {
                    profiles_category = row;
                    profiles_index = index;
                }
            }
            auto* corner = new QWidget(tabs);
            corner->setObjectName(QStringLiteral("settingsSearchCorner"));
            auto* corner_layout = new QHBoxLayout(corner);
            corner_layout->setContentsMargins(0, 2, 8, 2);
            corner_layout->setSpacing(0);
            auto* field = new QQuickWidget(corner);
            field->setObjectName(QStringLiteral("settingsSearchField"));
            field->setFixedSize(250, 28);
            field->setResizeMode(QQuickWidget::SizeRootObjectToView);
            field->setClearColor(Qt::transparent);
            field->setAttribute(Qt::WA_TranslucentBackground);
            field->rootContext()->setContextProperty(QStringLiteral("settingsSearch"), search.get());
            field->setSource(QUrl(QStringLiteral("qrc:/qml/SettingsSearchField.qml")));
            corner_layout->addWidget(field);
            corner->setFixedSize(258, 32);
            tabs->setCornerWidget(corner, Qt::TopRightCorner);
            connect(tabs, &QTabWidget::currentChanged, this, [this](int) {
                if (search) {
                    search->dismiss();
                }
            });
        }
        for (int i = 0; i < pages.size(); ++i) {
            search_pages.push_back({row, i, name, pages[i]->accessibleName(), pages[i]});
        }
    }
    if (search) {
        search->SetPages(std::move(search_pages));
    }
}

void ConfigureDialog::SelectProfilesTab() {
    auto* tabs = static_cast<QTabWidget*>(ui->categoryStack->widget(profiles_category));
    tabs->setCurrentIndex(profiles_index);
    ui->selectorList->setCurrentRow(profiles_category);
}

void ConfigureDialog::OnLanguageChanged(const QString& locale) {
    emit LanguageChanged(locale);
    UISettings::values.is_game_list_reload_pending = true;
    ApplyConfiguration();
    RetranslateUI();
    SetConfiguration();
}
