// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/nup_dialogs.h"

#include <QBuffer>
#include <QCloseEvent>
#include <QFile>
#include <QFileDialog>
#include <QImage>
#include <QPainter>
#include <QQmlEngine>
#include <QQuickWidget>
#include <QUrl>
#include <QVariantMap>

#include <algorithm>
#include <array>

#include "common/fs/path_util.h"
#include "yuzu/util/icon_search.h"
#include "yuzu/util/image_store_provider.h"
#include "yuzu/util/image_tools.h"

namespace {

constexpr int IconSize = 256;
constexpr int PreviewSize = 128;

QString ToQString(const std::filesystem::path& path) {
    return QString::fromStdString(Common::FS::PathToUTF8String(path));
}

QString Megabytes(u64 bytes) {
    return QString::number(bytes / (1024 * 1024));
}

QPixmap PixmapFromBytes(const std::vector<u8>& bytes) {
    QPixmap pixmap;
    pixmap.loadFromData(bytes.data(), static_cast<uint>(bytes.size()));
    return pixmap;
}

QByteArray EncodeIconData(const QByteArray& raw) {
    QImage image;
    if (!image.loadFromData(raw) || image.isNull()) {
        return {};
    }
    if (image.size() == QSize(IconSize, IconSize) && raw.startsWith("\xFF\xD8")) {
        return raw;
    }
    const int side = std::min(image.width(), image.height());
    image = image.copy((image.width() - side) / 2, (image.height() - side) / 2, side, side)
                .scaled(IconSize, IconSize, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    QImage flat(IconSize, IconSize, QImage::Format_RGB32);
    flat.fill(Qt::black);
    QPainter painter(&flat);
    painter.drawImage(0, 0, image);
    painter.end();
    QByteArray out;
    QBuffer buffer(&out);
    buffer.open(QIODevice::WriteOnly);
    flat.save(&buffer, "JPEG", 92);
    return out;
}

QByteArray EncodeIcon(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return EncodeIconData(file.readAll());
}

struct LocalizedLanguage {
    const char* tag;
    const char* name;
};

constexpr std::array<LocalizedLanguage, 15> LocalizedLanguages{{
    {"en-gb", QT_TRANSLATE_NOOP("NupEditDialog", "English (UK)")},
    {"ja", QT_TRANSLATE_NOOP("NupEditDialog", "Japanese")},
    {"fr", QT_TRANSLATE_NOOP("NupEditDialog", "French")},
    {"de", QT_TRANSLATE_NOOP("NupEditDialog", "German")},
    {"es-419", QT_TRANSLATE_NOOP("NupEditDialog", "Spanish (Latin America)")},
    {"es", QT_TRANSLATE_NOOP("NupEditDialog", "Spanish")},
    {"it", QT_TRANSLATE_NOOP("NupEditDialog", "Italian")},
    {"nl", QT_TRANSLATE_NOOP("NupEditDialog", "Dutch")},
    {"fr-ca", QT_TRANSLATE_NOOP("NupEditDialog", "French (Canada)")},
    {"pt", QT_TRANSLATE_NOOP("NupEditDialog", "Portuguese")},
    {"ru", QT_TRANSLATE_NOOP("NupEditDialog", "Russian")},
    {"ko", QT_TRANSLATE_NOOP("NupEditDialog", "Korean")},
    {"zh-hant", QT_TRANSLATE_NOOP("NupEditDialog", "Chinese (Traditional)")},
    {"zh-hans", QT_TRANSLATE_NOOP("NupEditDialog", "Chinese (Simplified)")},
    {"pt-br", QT_TRANSLATE_NOOP("NupEditDialog", "Portuguese (Brazil)")},
}};

bool IsEditableLanguage(const std::string& tag) {
    return std::ranges::any_of(LocalizedLanguages,
                               [&](const auto& language) { return tag == language.tag; });
}

}

NupIconDialog::NupIconDialog(QWidget* parent)
    : QmlDialog(parent), images{new ImageStoreProvider}, icon_search{new IconSearch(this)} {
    View()->engine()->addImageProvider(QStringLiteral("nupicon"), images);
    connect(icon_search, &IconSearch::RunningChanged, this, [this](bool running) {
        is_searching = running;
        emit searchingChanged();
    });
    connect(icon_search, &IconSearch::IconSelected, this, &NupIconDialog::OnIconFound);
}

NupIconDialog::~NupIconDialog() = default;

QString NupIconDialog::DisplayName() const {
    return name_text.trimmed();
}

QPixmap NupIconDialog::CurrentIcon() const {
    return current_icon;
}

void NupIconDialog::setName(const QString& value) {
    if (name_text == value) {
        return;
    }
    name_text = value;
    emit nameChanged();
}

void NupIconDialog::setPublisher(const QString& value) {
    if (publisher_text == value) {
        return;
    }
    publisher_text = value;
    emit publisherChanged();
}

QString NupIconDialog::droppedImage(const QVariant& urls) const {
    return ImageTools::DroppedImagePath(urls);
}

void NupIconDialog::chooseIcon() {
    const auto path = QFileDialog::getOpenFileName(
        this, tr("Choose Icon"), {}, tr("Images (*.png *.jpg *.jpeg *.bmp *.webp);;All Files (*)"));
    if (!path.isEmpty()) {
        setIconFromFile(path);
    }
}

void NupIconDialog::setIconFromFile(const QString& path) {
    const auto encoded = EncodeIcon(path);
    if (encoded.isEmpty()) {
        SetHint(tr("That file could not be read as an image."));
        return;
    }
    custom_icon = encoded;
    OnCustomIcon();
    UpdateIconPreview();
}

void NupIconDialog::findIcon() {
    icon_search->Start(name_text);
}

void NupIconDialog::OnIconFound(const QByteArray& png, const QString& resolved_title) {
    const auto encoded = EncodeIconData(png);
    if (encoded.isEmpty()) {
        SetHint(tr("The icon that was found could not be read."));
        return;
    }
    custom_icon = encoded;
    OnCustomIcon();
    if (!resolved_title.isEmpty()) {
        setName(resolved_title);
    }
    UpdateIconPreview();
}

void NupIconDialog::ShowIcon(const QPixmap& pixmap, const QString& hint) {
    current_icon = pixmap;
    icon_hint = hint;
    images->Set(QStringLiteral("icon"),
                ImageTools::RoundedImage(pixmap.toImage(), PreviewSize * 2, 1.0 / 8.0));
    ++icon_revision;
    emit iconChanged();
}

void NupIconDialog::SetHint(const QString& hint) {
    icon_hint = hint;
    emit iconChanged();
}

NupMetadataDialog::NupMetadataDialog(const std::filesystem::path& source,
                                     const std::filesystem::path& archive, u64 needed_bytes,
                                     u64 available_bytes, QWidget* parent)
    : NupIconDialog(parent), detected(FileSys::Nup::ProbeMetadata(source)) {
    setObjectName(QStringLiteral("nupMetadataDialog"));
    setWindowTitle(tr("Convert to NUP"));
    setMinimumWidth(520);

    setName(QString::fromStdString(detected.title_name));
    setPublisher(QString::fromStdString(detected.publisher));
    paths_text = tr("<b>Source</b><br>%1<br><b>Target</b><br>%2")
                     .arg(ToQString(source).toHtmlEscaped(), ToQString(archive).toHtmlEscaped());
    space_text = tr("Approximate space needed: %1 MB. Free on the target volume: "
                    "%2 MB.")
                     .arg(Megabytes(needed_bytes), Megabytes(available_bytes));
    if (available_bytes < needed_bytes) {
        space_text += QLatin1Char(' ') + tr("Free space is less than the estimate.");
    }

    UpdateIconPreview();
    LoadQml(QUrl{QStringLiteral("qrc:/qml/NupMetadata.qml")});
}

NupMetadataDialog::~NupMetadataDialog() = default;

QString NupMetadataDialog::versionAutoText() const {
    if (detected.display_version.empty()) {
        return tr("Auto-detect (nothing found in the dump)");
    }
    return tr("Auto-detect: %1 (from %2)")
        .arg(QString::fromStdString(detected.display_version),
             QString::fromStdString(detected.version_source));
}

void NupMetadataDialog::setVersionManual(bool value) {
    if (version_manual == value) {
        return;
    }
    version_manual = value;
    emit versionChanged();
}

void NupMetadataDialog::setVersion(const QString& value) {
    if (version_text == value) {
        return;
    }
    version_text = value;
    emit versionChanged();
}

void NupMetadataDialog::setDeleteSources(bool value) {
    if (delete_sources == value) {
        return;
    }
    delete_sources = value;
    emit deleteSourcesChanged();
}

FileSys::Nup::Metadata NupMetadataDialog::Metadata() const {
    FileSys::Nup::Metadata result;
    if (const auto title = name().trimmed().toStdString(); title != detected.title_name) {
        result.title_name = title;
    }
    if (const auto value = publisher().trimmed().toStdString(); value != detected.publisher) {
        result.publisher = value;
    }
    if (!custom_icon.isEmpty()) {
        result.icon.assign(custom_icon.begin(), custom_icon.end());
    }
    if (version_manual) {
        result.display_version = version_text.trimmed().toStdString();
    }
    return result;
}

bool NupMetadataDialog::DeleteSources() const {
    return delete_sources;
}

void NupMetadataDialog::resetIcon() {
    custom_icon.clear();
    UpdateIconPreview();
}

void NupMetadataDialog::UpdateIconPreview() {
    QPixmap pixmap;
    QString hint;
    if (!custom_icon.isEmpty()) {
        pixmap.loadFromData(custom_icon);
        hint = tr("Custom icon, stored as %1x%1 JPEG.").arg(IconSize);
    } else if (!detected.icon.empty()) {
        pixmap = PixmapFromBytes(detected.icon);
        hint = tr("Icon found in the dump.");
    } else {
        hint = tr("No icon found in the dump. Add one, or the NUP will have none.");
    }
    ShowIcon(pixmap, hint);
}

NupProgressDialog::NupProgressDialog(const QString& operation, const QString& title,
                                     const QPixmap& icon, QWidget* parent)
    : QmlDialog(parent) {
    setObjectName(QStringLiteral("nupProgressDialog"));
    setWindowFlags(Qt::Dialog | Qt::CustomizeWindowHint | Qt::WindowTitleHint);
    setWindowTitle(operation);
    setModal(true);
    setMinimumWidth(480);

    title_text = title.isEmpty() ? operation : title;
    has_icon = !icon.isNull();
    status_text = tr("Preparing...");
    if (has_icon) {
        auto* images = new ImageStoreProvider;
        images->Set(QStringLiteral("icon"),
                    ImageTools::RoundedImage(icon.toImage(), 112, 1.0 / 8.0));
        View()->engine()->addImageProvider(QStringLiteral("nupprogress"), images);
    }
    LoadQml(QUrl{QStringLiteral("qrc:/qml/NupProgress.qml")});
    timer.start();
}

void NupProgressDialog::requestCancel() {
    if (!cancelling) {
        emit CancelRequested();
    }
}

void NupProgressDialog::SetProgress(const FileSys::Nup::PackProgress& progress) {
    if (cancelling) {
        return;
    }
    fraction =
        progress.bytes_total == 0 ? 0.0 : double(progress.bytes_done) / progress.bytes_total;
    is_indeterminate = false;
    status_text = tr("%1%").arg(fraction * 100, 0, 'f', 1);

    QString text = tr("%1 / %2 MB  -  %3 / %4 files")
                       .arg(Megabytes(progress.bytes_done), Megabytes(progress.bytes_total))
                       .arg(progress.files_done)
                       .arg(progress.files_total);
    const double seconds = timer.elapsed() / 1000.0;
    if (seconds >= 3.0 && progress.bytes_done > 0 && fraction < 1.0) {
        const double rate = progress.bytes_done / seconds;
        const int remaining = static_cast<int>((progress.bytes_total - progress.bytes_done) / rate);
        text += tr("\n%1 MB/s  -  about %2:%3 left")
                    .arg(rate / (1024 * 1024), 0, 'f', 0)
                    .arg(remaining / 60)
                    .arg(remaining % 60, 2, 10, QLatin1Char('0'));
    }
    details_text = text;
    emit stateChanged();
}

void NupProgressDialog::SetByteProgress(u64 done, u64 total, const QString& timing) {
    if (cancelling) {
        return;
    }
    const double value = total == 0 ? 0.0 : double(done) / total;
    is_indeterminate = total == 0 || done >= total;
    fraction = std::min(0.999, value);
    status_text = total == 0 ? tr("Preparing...")
                  : done >= total ? tr("Finishing...")
                                  : tr("%1%").arg(value * 100, 0, 'f', 1);
    QString text = timing;
    if (total != 0) {
        text.prepend(tr("%1 / %2 MB\n").arg(Megabytes(done), Megabytes(total)));
    }
    details_text = text;
    emit stateChanged();
}

void NupProgressDialog::SetCancelling() {
    cancelling = true;
    status_text = tr("Cancelling...");
    is_indeterminate = true;
    emit stateChanged();
}

void NupProgressDialog::Finish() {
    finished = true;
    close();
}

void NupProgressDialog::closeEvent(QCloseEvent* event) {
    if (!finished) {
        emit CancelRequested();
        event->ignore();
        return;
    }
    QDialog::closeEvent(event);
}

void NupProgressDialog::reject() {
    if (!finished) {
        emit CancelRequested();
        return;
    }
    QDialog::reject();
}

NupEditDialog::NupEditDialog(const std::filesystem::path& archive, QWidget* parent)
    : NupIconDialog(parent), current(FileSys::Nup::ProbeNupMetadata(archive)) {
    setObjectName(QStringLiteral("nupEditDialog"));
    setWindowTitle(tr("Edit NUP Metadata"));
    setMinimumWidth(520);

    setName(QString::fromStdString(current.title_name));
    setPublisher(QString::fromStdString(current.publisher));
    version_text = QString::fromStdString(current.display_version);
    path_text = tr("<b>File</b><br>%1").arg(ToQString(archive).toHtmlEscaped());
    for (const auto& language : LocalizedLanguages) {
        QString text;
        for (const auto& [tag, title] : current.localized_titles) {
            if (tag == language.tag) {
                text = QString::fromStdString(title);
                ++localized_set;
            }
        }
        localized_edits.emplace_back(language.tag, text);
    }

    UpdateIconPreview();
    LoadQml(QUrl{QStringLiteral("qrc:/qml/NupEdit.qml")});
}

NupEditDialog::~NupEditDialog() = default;

void NupEditDialog::setVersion(const QString& value) {
    if (version_text == value) {
        return;
    }
    version_text = value;
    emit versionChanged();
}

QVariantList NupEditDialog::localized() const {
    QVariantList list;
    for (std::size_t i = 0; i < localized_edits.size(); ++i) {
        list.append(QVariantMap{
            {QStringLiteral("tag"), QString::fromLatin1(LocalizedLanguages[i].tag)},
            {QStringLiteral("label"), tr(LocalizedLanguages[i].name)},
            {QStringLiteral("text"), localized_edits[i].second},
        });
    }
    return list;
}

void NupEditDialog::setLocalized(int index, const QString& value) {
    if (index < 0 || index >= static_cast<int>(localized_edits.size())) {
        return;
    }
    localized_edits[static_cast<std::size_t>(index)].second = value;
}

void NupEditDialog::fitHeight(int height) {
    resize(width(), std::max(height, minimumHeight()));
}

FileSys::Nup::MetadataEdit NupEditDialog::Edit() const {
    FileSys::Nup::MetadataEdit edit;
    if (remove_icon) {
        edit.icon = std::vector<u8>{};
    } else if (!custom_icon.isEmpty()) {
        edit.icon = std::vector<u8>(custom_icon.begin(), custom_icon.end());
    }
    if (const auto title = name().trimmed().toStdString(); title != current.title_name) {
        edit.title_name = title;
    }
    std::vector<std::pair<std::string, std::string>> localized_titles;
    for (const auto& entry : current.localized_titles) {
        if (!IsEditableLanguage(entry.first)) {
            localized_titles.push_back(entry);
        }
    }
    for (const auto& [tag, text] : localized_edits) {
        if (const auto title = text.trimmed().toStdString(); !title.empty()) {
            localized_titles.emplace_back(tag, title);
        }
    }
    auto stored = current.localized_titles;
    auto wanted = localized_titles;
    std::ranges::sort(stored);
    std::ranges::sort(wanted);
    if (stored != wanted) {
        edit.localized_titles = std::move(localized_titles);
    }
    if (const auto value = publisher().trimmed().toStdString(); value != current.publisher) {
        edit.publisher = value;
    }
    if (const auto value = version_text.trimmed().toStdString(); value != current.display_version) {
        edit.display_version = value;
    }
    return edit;
}

void NupEditDialog::OnCustomIcon() {
    remove_icon = false;
}

void NupEditDialog::clearIcon() {
    custom_icon.clear();
    remove_icon = true;
    UpdateIconPreview();
}

void NupEditDialog::UpdateIconPreview() {
    QPixmap pixmap;
    QString hint;
    if (remove_icon) {
        hint = tr("Icon will be removed.");
    } else if (!custom_icon.isEmpty()) {
        pixmap.loadFromData(custom_icon);
        hint = tr("Custom icon, stored as %1x%1 JPEG.").arg(IconSize);
    } else if (!current.icon.empty()) {
        pixmap = PixmapFromBytes(current.icon);
        hint = tr("Current icon in the NUP.");
    } else {
        hint = tr("No icon in the NUP. Add one, or it will have none.");
    }
    ShowIcon(pixmap, hint);
}
