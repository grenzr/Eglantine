// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <filesystem>
#include <vector>

#include <QString>
#include <QVariantList>

#include "core/file_sys/music_extract.h"
#include "yuzu/util/qml_dialog.h"

class MusicExtractDialog : public QmlDialog {
    Q_OBJECT

    Q_PROPERTY(QString outDir READ outDir WRITE setOutDir NOTIFY outDirChanged)
    Q_PROPERTY(QVariantList kinds READ kindRows CONSTANT)
    Q_PROPERTY(QVariantList encodings READ encodings CONSTANT)
    Q_PROPERTY(int encodingIndex READ encodingIndex WRITE setEncodingIndex NOTIFY encodingChanged)
    Q_PROPERTY(bool flatLayout READ flatLayout WRITE setFlatLayout NOTIFY layoutChanged)
    Q_PROPERTY(QString coverText READ coverText NOTIFY coverChanged)
    Q_PROPERTY(bool coverChosen READ coverChosen NOTIFY coverChanged)
    Q_PROPERTY(bool canExtract READ canExtract NOTIFY canExtractChanged)

public:
    MusicExtractDialog(const FileSys::Music::SourceInfo& info, QWidget* parent = nullptr);
    ~MusicExtractDialog() override;

    std::filesystem::path OutDir() const;
    FileSys::Music::Layout Layout() const;
    FileSys::Music::Encoding Encoding() const;
    std::array<bool, FileSys::Music::KindCount> Kinds() const;
    const std::vector<u8>& CoverOverride() const;

    [[nodiscard]] QString outDir() const {
        return out_dir;
    }
    void setOutDir(const QString& value);
    [[nodiscard]] QVariantList kindRows() const;
    [[nodiscard]] QVariantList encodings() const;
    [[nodiscard]] int encodingIndex() const {
        return encoding_index;
    }
    void setEncodingIndex(int value);
    [[nodiscard]] bool flatLayout() const {
        return flat_layout;
    }
    void setFlatLayout(bool value);
    [[nodiscard]] QString coverText() const;
    [[nodiscard]] bool coverChosen() const {
        return !chosen_name.isEmpty();
    }
    [[nodiscard]] bool canExtract() const;

    Q_INVOKABLE void setKindChecked(int index, bool checked);
    Q_INVOKABLE void browse();
    Q_INVOKABLE void chooseCover();
    Q_INVOKABLE void resetCover();

signals:
    void outDirChanged();
    void encodingChanged();
    void layoutChanged();
    void coverChanged();
    void canExtractChanged();

private:
    QString out_dir;
    std::array<bool, FileSys::Music::KindCount> kind_checked{};
    std::array<u64, FileSys::Music::KindCount> kind_counts{};
    int encoding_index{};
    bool flat_layout{};

    std::vector<u8> nup_cover;
    std::vector<u8> chosen_cover;
    QString chosen_name;
};
