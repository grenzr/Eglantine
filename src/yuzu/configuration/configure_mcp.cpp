// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QCheckBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QSpinBox>
#include <QVBoxLayout>

#include "common/settings.h"
#include "yuzu/configuration/configure_mcp.h"

ConfigureMcp::ConfigureMcp(QWidget* parent) : QWidget(parent) {
    auto* layout = new QVBoxLayout(this);
    auto* group = new QGroupBox(tr("MCP Server"), this);
    auto* group_layout = new QVBoxLayout(group);

    auto* intro = new QLabel(
        tr("A local server that lets AI agents and scripts drive and inspect the emulator (Model "
           "Context Protocol). Only programs on this computer can connect."),
        group);
    intro->setWordWrap(true);
    group_layout->addWidget(intro);

    enable = new QCheckBox(tr("Enable MCP Server"), group);
    group_layout->addWidget(enable);

    details = new QWidget(group);
    auto* form = new QFormLayout(details);
    form->setContentsMargins(0, 0, 0, 0);
    port = new QSpinBox(details);
    port->setRange(1, 65535);
    form->addRow(tr("Port:"), port);
    writes = new QCheckBox(tr("Allow Writes (input, memory writes, settings)"), details);
    form->addRow(writes);
    token = new QLineEdit(details);
    token->setEchoMode(QLineEdit::Password);
    token->setPlaceholderText(tr("Optional: clients must send it as a bearer token"));
    form->addRow(tr("Token:"), token);
    group_layout->addWidget(details);

    auto* note = new QLabel(
        tr("Without Allow Writes, agents can look at the emulator and boot, pause or stop games, "
           "but not send input or change memory and settings. Changes apply when you press OK."),
        group);
    note->setWordWrap(true);
    group_layout->addWidget(note);

    layout->addWidget(group);

    auto* debug_group = new QGroupBox(tr("NX2 Debug Server"), this);
    auto* debug_layout = new QVBoxLayout(debug_group);
    auto* debug_intro = new QLabel(
        tr("Starts the live debug server (screenshots, log tail, frame captures, shader rejects, "
           "memory reads and input; adapter tools/nx2/debug_mcp.py) on 127.0.0.1 each time a "
           "game starts. EDEN_NX2_DEBUG_SERVER, when set, takes precedence. Applies at the next "
           "game start."),
        debug_group);
    debug_intro->setWordWrap(true);
    debug_layout->addWidget(debug_intro);
    debug_server = new QCheckBox(tr("Start Debug Session Automatically"), debug_group);
    debug_layout->addWidget(debug_server);
    auto* debug_form = new QFormLayout();
    debug_server_port = new QSpinBox(debug_group);
    debug_server_port->setRange(1, 65535);
    debug_form->addRow(tr("Debug server port:"), debug_server_port);
    debug_layout->addLayout(debug_form);
    layout->addWidget(debug_group);
    layout->addStretch();

    connect(debug_server, &QCheckBox::toggled, debug_server_port, &QWidget::setEnabled);

    connect(enable, &QCheckBox::toggled, this, [this] { UpdateEnabledState(); });
    SetConfiguration();
}

ConfigureMcp::~ConfigureMcp() = default;

void ConfigureMcp::SetConfiguration() {
    enable->setChecked(Settings::values.enable_mcp_server.GetValue());
    port->setValue(Settings::values.mcp_port.GetValue());
    writes->setChecked(Settings::values.mcp_allow_writes.GetValue());
    token->setText(QString::fromStdString(Settings::values.mcp_token.GetValue()));
    debug_server->setChecked(Settings::values.mcp_debug_server.GetValue());
    debug_server_port->setValue(Settings::values.mcp_debug_server_port.GetValue());
    debug_server_port->setEnabled(debug_server->isChecked());
    UpdateEnabledState();
}

void ConfigureMcp::UpdateEnabledState() {
    details->setEnabled(enable->isChecked());
}

void ConfigureMcp::ApplyConfiguration() {
    Settings::values.enable_mcp_server = enable->isChecked();
    Settings::values.mcp_port = static_cast<u16>(port->value());
    Settings::values.mcp_allow_writes = writes->isChecked();
    Settings::values.mcp_token = token->text().toStdString();
    Settings::values.mcp_debug_server = debug_server->isChecked();
    Settings::values.mcp_debug_server_port = static_cast<u16>(debug_server_port->value());
}
