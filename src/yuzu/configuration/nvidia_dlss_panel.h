// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later


#pragma once

#ifdef EGLANTINE_STREAMLINE

#include <QObject>
#include <QString>

class QWidget;

class NvidiaDlssPanel : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString iconText READ iconText NOTIFY changed)
    Q_PROPERTY(QString downloadText READ downloadText NOTIFY changed)
    Q_PROPERTY(bool downloadVisible READ downloadVisible NOTIFY changed)
    Q_PROPERTY(QString folderToolTip READ folderToolTip NOTIFY changed)

public:
    explicit NvidiaDlssPanel(QWidget* parent);

    void Refresh();

    [[nodiscard]] QString status() const {
        return status_;
    }
    [[nodiscard]] QString iconText() const {
        return icon_text_;
    }
    [[nodiscard]] QString downloadText() const {
        return download_text_;
    }
    [[nodiscard]] bool downloadVisible() const {
        return download_visible_;
    }
    [[nodiscard]] QString folderToolTip() const {
        return folder_tooltip_;
    }

    Q_INVOKABLE void download();
    Q_INVOKABLE void openFolder();

signals:
    void changed();

private:
    QWidget* owner_;
    QString status_;
    QString icon_text_;
    QString download_text_;
    QString folder_tooltip_;
    bool download_visible_{};
};

#endif
