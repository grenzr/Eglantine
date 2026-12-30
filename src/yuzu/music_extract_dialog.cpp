// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/music_extract_dialog.h"

#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QStandardPaths>
#include <QUrl>
#include <QVariantMap>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

namespace {

QString Sanitized(std::string_view name) {
    QString out;
    for (const char c : name) {
        const bool plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                           (c >= '0' && c <= '9') || c == ' ' || c == '-' || c == '_';
        out.append(QLatin1Char(plain ? c : '_'));
    }
    while (out.endsWith(u' ')) {
        out.chop(1);
    }
    return out;
}

std::vector<u8> ReadImageBytes(const QString& path) {
    std::ifstream in(std::filesystem::path{path.toStdU16String()}, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

struct KindChoice {
    const char* label;
    const char* tooltip;
};
constexpr std::array<KindChoice, FileSys::Music::KindCount> KindRows{{
    {QT_TRANSLATE_NOOP("MusicExtractDialog", "Music"),
     QT_TRANSLATE_NOOP("MusicExtractDialog", "The BGM_ songs played during normal play.")},
    {QT_TRANSLATE_NOOP("MusicExtractDialog", "Cutscenes"),
     QT_TRANSLATE_NOOP("MusicExtractDialog",
                       "Dm_ cutscene music, including the BGM_Dm_ variants.")},
    {QT_TRANSLATE_NOOP("MusicExtractDialog", "Title"),
     QT_TRANSLATE_NOOP("MusicExtractDialog", "The title screen performance (Dm_Title).")},
    {QT_TRANSLATE_NOOP("MusicExtractDialog", "Segments"),
     QT_TRANSLATE_NOOP("MusicExtractDialog",
                       "Intros, loops, jingles and other sequenced parts of a song.")},
    {QT_TRANSLATE_NOOP("MusicExtractDialog", "Stems"),
     QT_TRANSLATE_NOOP("MusicExtractDialog",
                       "Close and far ambience, vocal and noise layers the game mixes live.")},
}};

constexpr std::array<FileSys::Music::Encoding, 2> EncodingValues{
    FileSys::Music::Encoding::Wav, FileSys::Music::Encoding::Opus};

}

MusicExtractDialog::MusicExtractDialog(const FileSys::Music::SourceInfo& info, QWidget* parent)
    : QmlDialog(parent), kind_counts(info.kind_counts), nup_cover(info.cover) {
    setObjectName(QStringLiteral("musicExtractDialog"));
    setWindowTitle(tr("Audio Explorer"));
    setModal(true);
    setMinimumWidth(520);

    const QString title = QString::fromStdString(info.game_title).trimmed();
    const QString default_dir =
        QStandardPaths::writableLocation(QStandardPaths::MusicLocation) + QDir::separator() +
        (title.isEmpty() ? tr("game music") : Sanitized(title.toStdString()));
    out_dir = QDir::toNativeSeparators(default_dir);
    for (std::size_t index = 0; index < kind_checked.size(); ++index) {
        kind_checked[index] = kind_counts[index] > 0;
    }

    LoadQml(QUrl{QStringLiteral("qrc:/qml/MusicExtract.qml")});
}

MusicExtractDialog::~MusicExtractDialog() = default;

void MusicExtractDialog::setOutDir(const QString& value) {
    if (out_dir == value) {
        return;
    }
    out_dir = value;
    emit outDirChanged();
    emit canExtractChanged();
}

QVariantList MusicExtractDialog::kindRows() const {
    QVariantList rows;
    for (std::size_t index = 0; index < KindRows.size(); ++index) {
        const KindChoice& choice = KindRows[index];
        rows.append(QVariantMap{
            {QStringLiteral("text"),
             tr("%1 (%2)").arg(tr(choice.label)).arg(kind_counts[index])},
            {QStringLiteral("toolTip"), tr(choice.tooltip)},
            {QStringLiteral("checked"), kind_checked[index]},
            {QStringLiteral("enabled"), kind_counts[index] > 0},
        });
    }
    return rows;
}

QVariantList MusicExtractDialog::encodings() const {
    return {
        QVariantMap{{QStringLiteral("text"), tr("WAV (PCM 16-bit)")},
                    {QStringLiteral("toolTip"), QString{}}},
        QVariantMap{{QStringLiteral("text"), tr("Opus (compact)")},
                    {QStringLiteral("toolTip"),
                     tr("Ogg Opus at 48 kHz; roughly a tenth of the WAV size for the same game "
                        "audio.")}},
    };
}

void MusicExtractDialog::setEncodingIndex(int value) {
    value = std::clamp(value, 0, static_cast<int>(EncodingValues.size()) - 1);
    if (encoding_index == value) {
        return;
    }
    encoding_index = value;
    emit encodingChanged();
}

void MusicExtractDialog::setFlatLayout(bool value) {
    if (flat_layout == value) {
        return;
    }
    flat_layout = value;
    emit layoutChanged();
}

void MusicExtractDialog::setKindChecked(int index, bool checked) {
    if (index < 0 || index >= static_cast<int>(kind_checked.size()) ||
        kind_counts[static_cast<std::size_t>(index)] == 0 ||
        kind_checked[static_cast<std::size_t>(index)] == checked) {
        return;
    }
    kind_checked[static_cast<std::size_t>(index)] = checked;
    emit canExtractChanged();
}

bool MusicExtractDialog::canExtract() const {
    const bool any_kind =
        std::any_of(kind_checked.begin(), kind_checked.end(), [](bool checked) { return checked; });
    return !out_dir.trimmed().isEmpty() && any_kind;
}

void MusicExtractDialog::browse() {
    const QString current = out_dir;
    const QString dir =
        QFileDialog::getExistingDirectory(this, tr("Select Music Output Folder"),
                                          QDir(current).dirName().isEmpty() ? QString{} : current);
    if (!dir.isEmpty()) {
        setOutDir(QDir::toNativeSeparators(dir));
    }
}

void MusicExtractDialog::chooseCover() {
    const QString path = QFileDialog::getOpenFileName(
        this, tr("Select Cover Art"), QString{}, tr("Images (*.png *.jpg *.jpeg);;All Files (*)"));
    if (path.isEmpty()) {
        return;
    }
    std::vector<u8> bytes = ReadImageBytes(path);
    if (bytes.empty()) {
        return;
    }
    chosen_cover = std::move(bytes);
    chosen_name = QFileInfo(path).fileName();
    emit coverChanged();
}

void MusicExtractDialog::resetCover() {
    chosen_cover.clear();
    chosen_name.clear();
    emit coverChanged();
}

QString MusicExtractDialog::coverText() const {
    if (!chosen_name.isEmpty()) {
        return tr("Cover: %1").arg(chosen_name);
    }
    if (!nup_cover.empty()) {
        return tr("Cover: the NUP thumbnail");
    }
    return tr("Cover: none (this NUP stores no thumbnail)");
}

std::filesystem::path MusicExtractDialog::OutDir() const {
    return std::filesystem::path{out_dir.trimmed().toStdU16String()};
}

FileSys::Music::Layout MusicExtractDialog::Layout() const {
    return flat_layout ? FileSys::Music::Layout::Flat : FileSys::Music::Layout::ByKind;
}

FileSys::Music::Encoding MusicExtractDialog::Encoding() const {
    return EncodingValues[static_cast<std::size_t>(encoding_index)];
}

std::array<bool, FileSys::Music::KindCount> MusicExtractDialog::Kinds() const {
    return kind_checked;
}

const std::vector<u8>& MusicExtractDialog::CoverOverride() const {
    return chosen_cover;
}
