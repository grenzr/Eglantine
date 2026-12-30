// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QColor>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QQuickWidget>
#include <QRect>
#include <QString>
#include <QTimer>

class QIcon;
class QPixmap;
class SettingsTheme;

class StatusItem : public QObject {
    Q_OBJECT

    Q_PROPERTY(int kind READ kind CONSTANT)
    Q_PROPERTY(QString text READ text NOTIFY changed)
    Q_PROPERTY(QString toolTip READ toolTip NOTIFY changed)
    Q_PROPERTY(bool visible READ isVisible NOTIFY changed)
    Q_PROPERTY(bool enabled READ isEnabled NOTIFY changed)
    Q_PROPERTY(bool checkable READ isCheckable NOTIFY changed)
    Q_PROPERTY(bool checked READ isChecked NOTIFY changed)
    Q_PROPERTY(bool stretch READ stretch CONSTANT)
    Q_PROPERTY(QColor textColor READ textColor NOTIFY changed)
    Q_PROPERTY(QString iconSource READ iconSource NOTIFY changed)
    Q_PROPERTY(QString role READ role CONSTANT)

public:
    enum Kind { Label = 0, Button = 1, Icon = 2 };
    Q_ENUM(Kind)

    explicit StatusItem(Kind kind, const QString& name, const QString& role = {},
                        bool stretch = false, QObject* parent = nullptr);

    [[nodiscard]] int kind() const {
        return kind_;
    }
    [[nodiscard]] QString text() const {
        return text_;
    }
    [[nodiscard]] QString toolTip() const {
        return tool_tip_;
    }
    [[nodiscard]] bool isVisible() const {
        return visible_;
    }
    [[nodiscard]] bool isHidden() const {
        return !visible_;
    }
    [[nodiscard]] bool isEnabled() const {
        return enabled_;
    }
    [[nodiscard]] bool isCheckable() const {
        return checkable_;
    }
    [[nodiscard]] bool isChecked() const {
        return checked_;
    }
    [[nodiscard]] bool stretch() const {
        return stretch_;
    }
    [[nodiscard]] QColor textColor() const {
        return text_color_;
    }
    [[nodiscard]] QString iconSource() const {
        return icon_source_;
    }
    [[nodiscard]] QString role() const {
        return role_;
    }
    [[nodiscard]] QRect geometry() const {
        return geometry_;
    }

    void setText(const QString& text);
    void clear();
    void setToolTip(const QString& tool_tip);
    void setVisible(bool visible);
    void show();
    void hide();
    void setEnabled(bool enabled);
    void setDisabled(bool disabled);
    void setCheckable(bool checkable);
    void setChecked(bool checked);
    void setTextColor(const QColor& color);
    void setIcon(const QIcon& icon);
    void setPixmap(const QPixmap& pixmap);

    [[nodiscard]] QPoint mapToGlobal(const QPoint& local) const;
    void SetView(QWidget* view);

    Q_INVOKABLE void click();
    Q_INVOKABLE void requestContextMenu(qreal x, qreal y);
    Q_INVOKABLE void scroll(int angle_delta);
    Q_INVOKABLE void showToolTip(qreal x, qreal y);
    Q_INVOKABLE void hideToolTip();
    Q_INVOKABLE void setGeometry(qreal x, qreal y, qreal width, qreal height);

signals:
    void changed();
    void clicked();
    void toggled(bool checked);
    void customContextMenuRequested(const QPoint& position);
    void wheelScrolled(int angle_delta);

private:
    QPointer<QWidget> view_;
    QString text_;
    QString tool_tip_;
    QString role_;
    QString icon_source_;
    QColor text_color_{0, 0, 0, 0};
    QRect geometry_;
    Kind kind_;
    bool visible_{true};
    bool enabled_{true};
    bool checkable_{};
    bool checked_{};
    bool stretch_{};
};

class QmlStatusBar : public QQuickWidget {
    Q_OBJECT

    Q_PROPERTY(QList<QObject*> items READ items NOTIFY itemsChanged)
    Q_PROPERTY(QString message READ currentMessage NOTIFY messageChanged)
    Q_PROPERTY(QColor gpuAccurateColor READ gpuAccurateColor NOTIFY badgeChanged)
    Q_PROPERTY(QColor gpuFastColor READ gpuFastColor NOTIFY badgeChanged)
    Q_PROPERTY(QColor gpuAccurateText READ gpuAccurateText NOTIFY badgeChanged)
    Q_PROPERTY(bool roundedBottom READ roundedBottom WRITE setRoundedBottom NOTIFY badgeChanged)

public:
    explicit QmlStatusBar(QWidget* parent);
    ~QmlStatusBar() override;

    StatusItem* AddItem(StatusItem::Kind kind, const QString& name, const QString& role = {},
                        bool stretch = false);
    void AddItem(StatusItem* item);

    [[nodiscard]] QList<QObject*> items() const;
    [[nodiscard]] QString currentMessage() const {
        return message_;
    }

    void showMessage(const QString& message, int timeout = 0);
    void clearMessage();

    void SetBadgeColors(const QColor& accurate, const QColor& fast, const QColor& accurate_text);
    [[nodiscard]] QColor gpuAccurateColor() const {
        return gpu_accurate_;
    }
    [[nodiscard]] QColor gpuFastColor() const {
        return gpu_fast_;
    }
    [[nodiscard]] QColor gpuAccurateText() const {
        return gpu_accurate_text_;
    }
    [[nodiscard]] bool roundedBottom() const {
        return rounded_bottom_;
    }
    void setRoundedBottom(bool rounded);

signals:
    void itemsChanged();
    void messageChanged(const QString& message);
    void badgeChanged();

protected:
    void changeEvent(QEvent* event) override;

private:
    QList<QPointer<StatusItem>> items_;
    SettingsTheme* theme_;
    QTimer message_timer_;
    QString message_;
    QColor gpu_accurate_{0, 0, 0, 0};
    QColor gpu_fast_{0, 0, 0, 0};
    QColor gpu_accurate_text_{0, 0, 0, 0};
    bool rounded_bottom_{};
};

class QmlSliderPopup : public QQuickWidget {
    Q_OBJECT

    Q_PROPERTY(int value READ value WRITE setValue NOTIFY valueChanged)
    Q_PROPERTY(int maximum READ maximum WRITE setMaximum NOTIFY rangeChanged)
    Q_PROPERTY(int pageStep READ pageStep WRITE setPageStep NOTIFY rangeChanged)

public:
    explicit QmlSliderPopup(QWidget* parent);

    [[nodiscard]] int value() const {
        return value_;
    }
    [[nodiscard]] int maximum() const {
        return maximum_;
    }
    [[nodiscard]] int pageStep() const {
        return page_step_;
    }
    void setValue(int value);
    void setMaximum(int maximum);
    void setPageStep(int step);
    void PopupAbove(const QPoint& global_bottom_left, int width);

    Q_INVOKABLE void userSetValue(int value);

signals:
    void valueChanged(int value);
    void rangeChanged();

private:
    SettingsTheme* theme_;
    int value_{};
    int maximum_{100};
    int page_step_{5};
};
