// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include <QByteArray>
#include <QElapsedTimer>
#include <QPixmap>
#include <QString>
#include <QVariant>
#include <QVariantList>

#include "common/common_types.h"
#include "core/file_sys/nup_writer.h"
#include "yuzu/util/qml_dialog.h"

class IconSearch;
class ImageStoreProvider;
class QCloseEvent;

class NupIconDialog : public QmlDialog {
    Q_OBJECT

    Q_PROPERTY(QString iconHint READ iconHint NOTIFY iconChanged)
    Q_PROPERTY(bool hasIcon READ hasIcon NOTIFY iconChanged)
    Q_PROPERTY(int iconRevision READ iconRevision NOTIFY iconChanged)
    Q_PROPERTY(bool searching READ searching NOTIFY searchingChanged)
    Q_PROPERTY(QString name READ name WRITE setName NOTIFY nameChanged)
    Q_PROPERTY(QString publisher READ publisher WRITE setPublisher NOTIFY publisherChanged)

public:
    explicit NupIconDialog(QWidget* parent);
    ~NupIconDialog() override;

    QString DisplayName() const;
    QPixmap CurrentIcon() const;

    [[nodiscard]] QString iconHint() const {
        return icon_hint;
    }
    [[nodiscard]] bool hasIcon() const {
        return !current_icon.isNull();
    }
    [[nodiscard]] int iconRevision() const {
        return icon_revision;
    }
    [[nodiscard]] bool searching() const {
        return is_searching;
    }
    [[nodiscard]] QString name() const {
        return name_text;
    }
    void setName(const QString& value);
    [[nodiscard]] QString publisher() const {
        return publisher_text;
    }
    void setPublisher(const QString& value);

    Q_INVOKABLE void chooseIcon();
    Q_INVOKABLE void setIconFromFile(const QString& path);
    Q_INVOKABLE void findIcon();
    Q_INVOKABLE QString droppedImage(const QVariant& urls) const;

signals:
    void iconChanged();
    void searchingChanged();
    void nameChanged();
    void publisherChanged();

protected:
    virtual void OnCustomIcon() {}
    virtual void UpdateIconPreview() = 0;
    void ShowIcon(const QPixmap& pixmap, const QString& hint);
    void SetHint(const QString& hint);

    QByteArray custom_icon;

private:
    void OnIconFound(const QByteArray& png, const QString& resolved_title);

    ImageStoreProvider* images;
    IconSearch* icon_search;
    QPixmap current_icon;
    QString icon_hint;
    QString name_text;
    QString publisher_text;
    int icon_revision{};
    bool is_searching{};
};

class NupMetadataDialog : public NupIconDialog {
    Q_OBJECT

    Q_PROPERTY(bool detectedIcon READ detectedIcon CONSTANT)
    Q_PROPERTY(bool canReset READ canReset NOTIFY iconChanged)
    Q_PROPERTY(QString versionAutoText READ versionAutoText CONSTANT)
    Q_PROPERTY(bool versionManual READ versionManual WRITE setVersionManual NOTIFY versionChanged)
    Q_PROPERTY(QString version READ version WRITE setVersion NOTIFY versionChanged)
    Q_PROPERTY(QString pathsText READ pathsText CONSTANT)
    Q_PROPERTY(QString spaceText READ spaceText CONSTANT)
    Q_PROPERTY(bool deleteSources READ DeleteSources WRITE setDeleteSources NOTIFY
                   deleteSourcesChanged)

public:
    NupMetadataDialog(const std::filesystem::path& source, const std::filesystem::path& archive,
                      u64 needed_bytes, u64 available_bytes, QWidget* parent = nullptr);
    ~NupMetadataDialog() override;

    FileSys::Nup::Metadata Metadata() const;
    bool DeleteSources() const;

    [[nodiscard]] bool detectedIcon() const {
        return !detected.icon.empty();
    }
    [[nodiscard]] bool canReset() const {
        return !custom_icon.isEmpty();
    }
    [[nodiscard]] QString versionAutoText() const;
    [[nodiscard]] bool versionManual() const {
        return version_manual;
    }
    void setVersionManual(bool value);
    [[nodiscard]] QString version() const {
        return version_text;
    }
    void setVersion(const QString& value);
    [[nodiscard]] QString pathsText() const {
        return paths_text;
    }
    [[nodiscard]] QString spaceText() const {
        return space_text;
    }
    void setDeleteSources(bool value);

    Q_INVOKABLE void resetIcon();

signals:
    void versionChanged();
    void deleteSourcesChanged();

protected:
    void UpdateIconPreview() override;

private:
    FileSys::Nup::Metadata detected;
    QString paths_text;
    QString space_text;
    QString version_text;
    bool version_manual{};
    bool delete_sources{};
};

class NupEditDialog : public NupIconDialog {
    Q_OBJECT

    Q_PROPERTY(QString version READ version WRITE setVersion NOTIFY versionChanged)
    Q_PROPERTY(QVariantList localized READ localized CONSTANT)
    Q_PROPERTY(int localizedSet READ localizedSet CONSTANT)
    Q_PROPERTY(QString pathText READ pathText CONSTANT)

public:
    explicit NupEditDialog(const std::filesystem::path& archive, QWidget* parent = nullptr);
    ~NupEditDialog() override;

    FileSys::Nup::MetadataEdit Edit() const;

    [[nodiscard]] QString version() const {
        return version_text;
    }
    void setVersion(const QString& value);
    [[nodiscard]] QVariantList localized() const;
    [[nodiscard]] int localizedSet() const {
        return localized_set;
    }
    [[nodiscard]] QString pathText() const {
        return path_text;
    }

    Q_INVOKABLE void setLocalized(int index, const QString& value);
    Q_INVOKABLE void clearIcon();
    Q_INVOKABLE void fitHeight(int height);

signals:
    void versionChanged();

protected:
    void OnCustomIcon() override;
    void UpdateIconPreview() override;

private:
    FileSys::Nup::Metadata current;
    bool remove_icon = false;
    QString version_text;
    QString path_text;
    int localized_set{};
    std::vector<std::pair<std::string, QString>> localized_edits;
};

class NupProgressDialog : public QmlDialog {
    Q_OBJECT

    Q_PROPERTY(QString titleText READ titleText CONSTANT)
    Q_PROPERTY(bool hasIcon READ hasIcon CONSTANT)
    Q_PROPERTY(QString statusText READ statusText NOTIFY stateChanged)
    Q_PROPERTY(QString detailsText READ detailsText NOTIFY stateChanged)
    Q_PROPERTY(double progress READ progress NOTIFY stateChanged)
    Q_PROPERTY(bool indeterminate READ indeterminate NOTIFY stateChanged)
    Q_PROPERTY(bool cancelEnabled READ cancelEnabled NOTIFY stateChanged)

public:
    NupProgressDialog(const QString& operation, const QString& title, const QPixmap& icon,
                      QWidget* parent = nullptr);

    void SetProgress(const FileSys::Nup::PackProgress& progress);
    void SetByteProgress(u64 done, u64 total, const QString& timing);
    void SetCancelling();
    void Finish();

    [[nodiscard]] QString titleText() const {
        return title_text;
    }
    [[nodiscard]] bool hasIcon() const {
        return has_icon;
    }
    [[nodiscard]] QString statusText() const {
        return status_text;
    }
    [[nodiscard]] QString detailsText() const {
        return details_text;
    }
    [[nodiscard]] double progress() const {
        return fraction;
    }
    [[nodiscard]] bool indeterminate() const {
        return is_indeterminate;
    }
    [[nodiscard]] bool cancelEnabled() const {
        return !cancelling;
    }

    Q_INVOKABLE void requestCancel();

signals:
    void CancelRequested();
    void stateChanged();

protected:
    void closeEvent(QCloseEvent* event) override;
    void reject() override;

private:
    QString title_text;
    bool has_icon{};
    QString status_text;
    QString details_text;
    double fraction{};
    bool is_indeterminate{};
    QElapsedTimer timer;
    bool cancelling = false;
    bool finished = false;
};
