// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/hardware_warning_dialog.h"

#include <algorithm>
#include <cmath>

#include <QCheckBox>
#include <QColor>
#include <QFont>
#include <QHBoxLayout>
#include <QLabel>
#include <QLinearGradient>
#include <QPainter>
#include <QPalette>
#include <QPen>
#include <QPushButton>
#include <QSize>
#include <QStringList>
#include <QVBoxLayout>
#include <QWidget>

namespace {

constexpr int DialogWidth = 520;
constexpr int GaugeSize = 124;
constexpr double TargetScale = 1.5;

QColor Blend(const QColor& foreground, const QColor& background, double alpha) {
    return QColor::fromRgbF(foreground.redF() * alpha + background.redF() * (1.0 - alpha),
                            foreground.greenF() * alpha + background.greenF() * (1.0 - alpha),
                            foreground.blueF() * alpha + background.blueF() * (1.0 - alpha));
}

struct ThemeColors {
    QColor text;
    QColor muted;
    QColor track;
    QColor accent;
    QColor accent_warm;
    QColor ok;
};

ThemeColors ColorsFor(const QPalette& palette) {
    const QColor window = palette.color(QPalette::Window);
    const QColor text = palette.color(QPalette::WindowText);
    const bool dark = qGray(window.rgb()) < qGray(text.rgb());
    QColor track = palette.color(QPalette::Midlight);
    if (!track.isValid() || track == window) {
        track = Blend(palette.color(QPalette::Button), window, 0.75);
    }
    const QColor accent = palette.color(QPalette::Highlight);
    QColor accent_warm = accent;
    int hue = 0;
    int saturation = 0;
    int value = 0;
    int alpha = 0;
    accent_warm.getHsv(&hue, &saturation, &value, &alpha);
    if (hue >= 0) {
        accent_warm.setHsv((hue + 35) % 360, saturation, std::min(255, value + 8), alpha);
    }
    const QColor ok = dark ? QColor(QStringLiteral("#3ddc97")) : QColor(QStringLiteral("#157a4e"));
    return {text, Blend(text, window, 0.68), track, accent, accent_warm, ok};
}

double MemoryRatio(u64 bytes, u64 target_gib) {
    const double value = static_cast<double>(HardwareWarning::RoundedGiB(bytes));
    const double target = static_cast<double>(target_gib) * TargetScale;
    return std::clamp(value / target, 0.0, 1.0);
}

double VideoRatio(const HardwareWarning::HardwareInfo& hardware,
                  const HardwareWarning::Result& result) {
    if (result.software_rendering) {
        return 0.15;
    }
    if (result.integrated_graphics) {
        return 0.35;
    }
    if (!hardware.video_memory_known || hardware.video_memory == 0) {
        return 1.0;
    }
    return MemoryRatio(hardware.video_memory, HardwareWarning::RecommendedVideoMemoryGiB);
}

int TargetPercent(const HardwareWarning::HardwareInfo& hardware,
                  const HardwareWarning::Result& result) {
    double score = 1.0;
    if (hardware.system_memory != 0) {
        const double ram =
            static_cast<double>(HardwareWarning::RoundedGiB(hardware.system_memory)) /
            static_cast<double>(HardwareWarning::RecommendedSystemMemoryGiB);
        score = std::min(score, std::clamp(ram, 0.0, 1.0));
    }
    double gpu = 1.0;
    if (result.software_rendering) {
        gpu = 0.15;
    } else if (result.integrated_graphics) {
        gpu = 0.4;
    } else if (hardware.video_memory_known && hardware.video_memory != 0) {
        const double vram =
            static_cast<double>(HardwareWarning::RoundedGiB(hardware.video_memory)) /
            static_cast<double>(HardwareWarning::RecommendedVideoMemoryGiB);
        gpu = std::clamp(vram, 0.0, 1.0);
    }
    score = std::min(score, gpu);
    return static_cast<int>(std::lround(score * 100.0));
}

QString VideoDetail(const HardwareWarning::HardwareInfo& hardware,
                    const HardwareWarning::Result& result) {
    QStringList parts;
    if (result.software_rendering) {
        parts.append(QObject::tr("Software rendering"));
    } else if (result.integrated_graphics) {
        parts.append(QObject::tr("Integrated graphics"));
    }
    if (!hardware.gpu_name.empty()) {
        parts.append(QString::fromStdString(hardware.gpu_name));
    }
    if (hardware.video_memory_known && hardware.video_memory != 0 && !result.software_rendering &&
        !result.integrated_graphics) {
        parts.append(QObject::tr("%1 GB VRAM")
                         .arg(QString::number(HardwareWarning::RoundedGiB(hardware.video_memory))));
    }
    if (parts.isEmpty()) {
        return QObject::tr("Not detected");
    }
    return parts.join(QStringLiteral(" · "));
}

class HardwareGauge final : public QWidget {
public:
    explicit HardwareGauge(int percent, QWidget* parent = nullptr)
        : QWidget(parent), percent_{percent} {
        setObjectName(QStringLiteral("hardwareWarningGauge"));
        setFixedSize(GaugeSize, GaugeSize);
        setAttribute(Qt::WA_TransparentForMouseEvents);
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const ThemeColors colors = ColorsFor(palette());

        const QRectF ring = QRectF(rect()).adjusted(8.0, 8.0, -8.0, -8.0);
        constexpr qreal thickness = 10.0;

        painter.setPen(QPen(colors.track, thickness, Qt::SolidLine, Qt::RoundCap));
        painter.drawEllipse(ring);

        QLinearGradient gradient(ring.topRight(), ring.bottomLeft());
        gradient.setColorAt(0.0, colors.accent);
        gradient.setColorAt(0.5, Blend(colors.accent, colors.accent_warm, 0.5));
        gradient.setColorAt(1.0, colors.accent_warm);
        painter.setPen(QPen(QBrush(gradient), thickness, Qt::SolidLine, Qt::RoundCap));

        const qreal fraction = std::clamp(percent_, 0, 100) / 100.0;
        if (fraction >= 0.999) {
            painter.drawEllipse(ring);
        } else if (fraction > 0.0) {
            painter.drawArc(ring, 90 * 16, -static_cast<int>(std::lround(fraction * 360.0 * 16.0)));
        }

        QFont percent_font = font();
        percent_font.setPixelSize(24);
        percent_font.setBold(true);
        painter.setFont(percent_font);
        painter.setPen(colors.text);
        const QRectF percent_rect(ring.left(), ring.top() + 31.0, ring.width(), 32.0);
        painter.drawText(percent_rect, Qt::AlignCenter, QStringLiteral("%1%").arg(percent_));

        QFont target_font = font();
        target_font.setPixelSize(11);
        painter.setFont(target_font);
        painter.setPen(colors.muted);
        const QRectF target_rect(ring.left(), ring.top() + 63.0, ring.width(), 18.0);
        painter.drawText(target_rect, Qt::AlignCenter, QObject::tr("of target"));
    }

private:
    int percent_;
};

class RequirementBar final : public QWidget {
public:
    RequirementBar(double value_ratio, double target_ratio, bool ok, QWidget* parent = nullptr)
        : QWidget(parent), value_ratio_{value_ratio}, target_ratio_{target_ratio}, ok_{ok} {
        setFixedHeight(14);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setAttribute(Qt::WA_TransparentForMouseEvents);
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const ThemeColors colors = ColorsFor(palette());
        const qreal width = static_cast<qreal>(this->width());
        constexpr qreal track_height = 6.0;
        const qreal track_y = (height() - track_height) / 2.0;
        const QRectF track(0.0, track_y, width, track_height);
        painter.setPen(Qt::NoPen);
        painter.setBrush(colors.track);
        painter.drawRoundedRect(track, track_height / 2.0, track_height / 2.0);

        const qreal fill_width = std::clamp(value_ratio_, 0.0, 1.0) * width;
        if (fill_width > 0.0) {
            QLinearGradient fill(track.topLeft(), track.topRight());
            if (ok_) {
                fill.setColorAt(0.0, colors.ok);
                fill.setColorAt(1.0, Blend(colors.ok, palette().color(QPalette::Window), 0.7));
            } else {
                fill.setColorAt(0.0, colors.accent);
                fill.setColorAt(1.0, colors.accent_warm);
            }
            painter.setBrush(fill);
            const qreal radius = track_height / 2.0;
            painter.drawRoundedRect(
                QRectF(0.0, track_y, std::max(fill_width, track_height), track_height), radius,
                radius);
        }

        const qreal marker_x = std::clamp(target_ratio_, 0.0, 1.0) * (width - 1.0);
        painter.setPen(QPen(Blend(colors.text, colors.track, 0.75), 2.0, Qt::SolidLine,
                            Qt::RoundCap));
        painter.drawLine(QPointF(marker_x, 0.5), QPointF(marker_x, height() - 0.5));
    }

private:
    double value_ratio_;
    double target_ratio_;
    bool ok_;
};

void AddRequirement(QVBoxLayout* layout, const QString& name, const QString& status,
                    const QString& detail, double value_ratio, bool ok, QWidget* parent) {
    auto* row = new QWidget(parent);
    row->setAttribute(Qt::WA_TranslucentBackground);
    const ThemeColors colors = ColorsFor(row->palette());
    auto* row_layout = new QVBoxLayout(row);
    row_layout->setContentsMargins(0, 0, 0, 0);
    row_layout->setSpacing(4);

    auto* header = new QHBoxLayout;
    header->setContentsMargins(0, 0, 0, 0);
    header->setSpacing(8);
    auto* name_label = new QLabel(name, row);
    QFont name_font = name_label->font();
    name_font.setPixelSize(13);
    name_font.setBold(true);
    name_label->setFont(name_font);
    name_label->setStyleSheet(QStringLiteral("color: %1;").arg(colors.text.name()));
    auto* status_label = new QLabel(status, row);
    QFont status_font = status_label->font();
    status_font.setPixelSize(10);
    status_font.setBold(true);
    status_font.setLetterSpacing(QFont::AbsoluteSpacing, 0.7);
    status_label->setFont(status_font);
    status_label->setStyleSheet(
        QStringLiteral("color: %1;").arg(ok ? colors.ok.name() : colors.accent.name()));
    header->addWidget(name_label);
    header->addStretch(1);
    header->addWidget(status_label);
    row_layout->addLayout(header);

    auto* detail_label = new QLabel(detail, row);
    QFont detail_font = detail_label->font();
    detail_font.setPixelSize(12);
    detail_label->setFont(detail_font);
    detail_label->setStyleSheet(QStringLiteral("color: %1;").arg(colors.muted.name()));
    detail_label->setWordWrap(true);
    row_layout->addWidget(detail_label);

    const double target_ratio = 1.0 / TargetScale;
    row_layout->addWidget(new RequirementBar(value_ratio, target_ratio, ok, row));
    layout->addWidget(row);
}

QLabel* MakeChip(const QString& text, QWidget* parent) {
    auto* chip = new QLabel(text, parent);
    QFont chip_font = chip->font();
    chip_font.setPixelSize(11);
    chip->setFont(chip_font);
    chip->setStyleSheet(
        QStringLiteral("QLabel { color: palette(window-text); background: palette(button); "
                       "border: 1px solid palette(mid); border-radius: 8px; padding: 6px 12px; }"));
    return chip;
}

}

HardwareWarningDialog::HardwareWarningDialog(const HardwareWarning::HardwareInfo& hardware,
                                             const HardwareWarning::Result& result, QWidget* parent)
    : QDialog(parent) {
    setObjectName(QStringLiteral("hardwareWarningDialog"));
    setWindowTitle(tr("Hardware Below Target"));
    setModal(true);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 22, 24, 20);
    layout->setSpacing(16);

    const int percent = TargetPercent(hardware, result);
    auto* header = new QHBoxLayout;
    header->setContentsMargins(0, 0, 0, 0);
    header->setSpacing(18);
    header->addWidget(new HardwareGauge(percent, this));

    auto* header_text = new QVBoxLayout;
    header_text->setContentsMargins(0, 4, 0, 0);
    header_text->setSpacing(6);
    auto* heading = new QLabel(tr("Below target"), this);
    heading->setObjectName(QStringLiteral("hardwareWarningStatus"));
    QFont heading_font = heading->font();
    heading_font.setPixelSize(22);
    heading_font.setBold(true);
    heading->setFont(heading_font);
    const ThemeColors colors = ColorsFor(palette());
    heading->setStyleSheet(QStringLiteral("color: %1;").arg(colors.accent.name()));
    header_text->addWidget(heading);

    auto* subtitle = new QLabel(
        tr("Your hardware may not meet suggested requirements for the performance target."), this);
    QFont subtitle_font = subtitle->font();
    subtitle_font.setPixelSize(13);
    subtitle->setFont(subtitle_font);
    subtitle->setStyleSheet(QStringLiteral("color: %1;").arg(colors.muted.name()));
    subtitle->setWordWrap(true);
    header_text->addWidget(subtitle);
    header_text->addStretch(1);
    header->addLayout(header_text, 1);
    layout->addLayout(header);

    const bool gpu_ok =
        !result.integrated_graphics && !result.software_rendering && !result.low_video_memory;
    const QString gpu_status = gpu_ok ? tr("MEETS TARGET") : tr("BELOW TARGET");
    AddRequirement(layout, tr("GPU"), gpu_status, VideoDetail(hardware, result),
                   VideoRatio(hardware, result), gpu_ok, this);

    const bool ram_ok = !result.low_system_memory;
    const QString ram_status = ram_ok ? tr("MEETS TARGET") : tr("BELOW TARGET");
    const QString ram_detail =
        hardware.system_memory != 0
            ? tr("%1 GB RAM")
                  .arg(QString::number(HardwareWarning::RoundedGiB(hardware.system_memory)))
            : tr("Not detected");
    const double ram_ratio =
        hardware.system_memory != 0
            ? MemoryRatio(hardware.system_memory, HardwareWarning::RecommendedSystemMemoryGiB)
            : 1.0;
    AddRequirement(layout, tr("RAM"), ram_status, ram_detail, ram_ratio, ram_ok, this);

    auto* chips = new QHBoxLayout;
    chips->setContentsMargins(0, 2, 0, 0);
    chips->setSpacing(8);
    chips->addWidget(MakeChip(tr("Switch 2"), this));
    chips->addWidget(MakeChip(tr("Vulkan"), this));
    chips->addWidget(MakeChip(
        tr("%1 GB RAM target").arg(QString::number(HardwareWarning::RecommendedSystemMemoryGiB)),
        this));
    chips->addWidget(MakeChip(
        tr("%1 GB VRAM target").arg(QString::number(HardwareWarning::RecommendedVideoMemoryGiB)),
        this));
    chips->addStretch(1);
    layout->addLayout(chips);

    auto* note = new QLabel(
        tr("The minimum requirements for emulating games with Eglantine are being updated "
           "constantly."),
        this);
    note->setObjectName(QStringLiteral("hardwareWarningMessage"));
    note->setWordWrap(true);
    QFont note_font = note->font();
    note_font.setPixelSize(12);
    note->setFont(note_font);
    note->setStyleSheet(QStringLiteral("color: %1;").arg(colors.muted.name()));
    layout->addWidget(note);

    skip_check = new QCheckBox(tr("Don't show this warning again"), this);
    skip_check->setObjectName(QStringLiteral("hardwareWarningSkipCheck"));
    QFont skip_font = skip_check->font();
    skip_font.setPixelSize(12);
    skip_check->setFont(skip_font);

    auto* footer = new QHBoxLayout;
    footer->setContentsMargins(0, 0, 0, 0);
    footer->setSpacing(12);
    footer->addWidget(skip_check);
    footer->addStretch(1);
    auto* cancel_button = new QPushButton(tr("Cancel"), this);
    auto* continue_button = new QPushButton(tr("Continue"), this);
    cancel_button->setObjectName(QStringLiteral("hardwareWarningCancelButton"));
    continue_button->setObjectName(QStringLiteral("hardwareWarningContinueButton"));
    cancel_button->setAutoDefault(false);
    continue_button->setDefault(true);
    connect(continue_button, &QPushButton::clicked, this, &QDialog::accept);
    connect(cancel_button, &QPushButton::clicked, this, &QDialog::reject);
    footer->addWidget(cancel_button);
    footer->addWidget(continue_button);
    layout->addLayout(footer);

    resize(sizeHint().expandedTo(QSize(DialogWidth, 0)));
    continue_button->setFocus();
}

HardwareWarningDialog::~HardwareWarningDialog() = default;

bool HardwareWarningDialog::SkipWarning() const {
    return skip_check->isChecked();
}
