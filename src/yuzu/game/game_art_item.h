// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QImage>
#include <QPixmap>
#include <QQuickPaintedItem>
#include <QRectF>
#include <QSizeF>
#include <QString>
#include <QVariant>

class QPainter;

namespace GameArt {

inline constexpr qreal CartridgeAspect = 232.0 / 324.0;
inline constexpr QSizeF CartridgeBase{232.0, 324.0};
inline constexpr QRectF CartridgeLabel{32.6, 39.5, 166.0, 234.0};
inline constexpr QRectF CartridgeBody{13.0, 8.0, 205.0, 297.0};
inline constexpr qreal CartridgeBodyRadius = 18.0;
inline constexpr int ShadowSpread = 6;
inline constexpr int ShadowShift = 3;

QPixmap PlatformBorderPixmap(bool is_switch2, int size, qreal dpr);
QPixmap CartridgePixmap(int height_px, qreal dpr);
QRectF CartridgeLabelRect(const QRectF& cartridge_rect);
QRectF CartridgeBodyRect(const QRectF& cartridge_rect);
void DrawCoverCropped(QPainter& painter, const QPixmap& pixmap, const QRectF& target);
QPixmap IconShadow(const QSize& icon_size, qreal dpr);

}

class GameArtItem : public QQuickPaintedItem {
    Q_OBJECT

    Q_PROPERTY(QVariant icon READ icon WRITE setIcon NOTIFY iconChanged)
    Q_PROPERTY(QString filePath READ filePath WRITE setFilePath NOTIFY filePathChanged)
    Q_PROPERTY(int style READ style WRITE setStyle NOTIFY appearanceChanged)
    Q_PROPERTY(qreal radius READ radius WRITE setRadius NOTIFY appearanceChanged)
    Q_PROPERTY(bool platformBorder READ platformBorder WRITE setPlatformBorder NOTIFY
                   appearanceChanged)
    Q_PROPERTY(bool switch2 READ switch2 WRITE setSwitch2 NOTIFY appearanceChanged)
    Q_PROPERTY(bool shadow READ shadow WRITE setShadow NOTIFY appearanceChanged)
    Q_PROPERTY(bool selected READ selected WRITE setSelected NOTIFY appearanceChanged)
    Q_PROPERTY(bool star READ star WRITE setStar NOTIFY appearanceChanged)
    Q_PROPERTY(int coverDownscale READ coverDownscale WRITE setCoverDownscale NOTIFY
                   appearanceChanged)
    Q_PROPERTY(int revision READ revision WRITE setRevision NOTIFY appearanceChanged)
    Q_PROPERTY(bool hasImage READ hasImage NOTIFY iconChanged)

public:
    enum Style { Rounded = 0, Cartridge = 1, Cover = 2, TreeIcon = 3, Plain = 4 };
    Q_ENUM(Style)

    explicit GameArtItem(QQuickItem* parent = nullptr);

    void paint(QPainter* painter) override;

    [[nodiscard]] QVariant icon() const {
        return icon_;
    }
    [[nodiscard]] QString filePath() const {
        return file_path_;
    }
    [[nodiscard]] int style() const {
        return style_;
    }
    [[nodiscard]] qreal radius() const {
        return radius_;
    }
    [[nodiscard]] bool platformBorder() const {
        return platform_border_;
    }
    [[nodiscard]] bool switch2() const {
        return switch2_;
    }
    [[nodiscard]] bool shadow() const {
        return shadow_;
    }
    [[nodiscard]] bool selected() const {
        return selected_;
    }
    [[nodiscard]] bool star() const {
        return star_;
    }
    [[nodiscard]] int coverDownscale() const {
        return cover_downscale_;
    }
    [[nodiscard]] int revision() const {
        return revision_;
    }
    [[nodiscard]] bool hasImage() const;

    void setIcon(const QVariant& icon);
    void setFilePath(const QString& path);
    void setStyle(int style);
    void setRadius(qreal radius);
    void setPlatformBorder(bool border);
    void setSwitch2(bool switch2);
    void setShadow(bool shadow);
    void setSelected(bool selected);
    void setStar(bool star);
    void setCoverDownscale(int size);
    void setRevision(int revision);

signals:
    void iconChanged();
    void filePathChanged();
    void appearanceChanged();

protected:
    void geometryChange(const QRectF& new_geometry, const QRectF& old_geometry) override;

private:
    [[nodiscard]] QPixmap Source() const;
    void LoadThumbnail();

    QVariant icon_;
    QPixmap pixmap_;
    QPixmap thumbnail_;
    QPixmap downscaled_;
    QString file_path_;
    qreal radius_ = -1.0;
    int style_ = Rounded;
    int cover_downscale_ = 0;
    int revision_ = 0;
    bool platform_border_ = false;
    bool switch2_ = false;
    bool shadow_ = false;
    bool selected_ = false;
    bool star_ = false;
};
