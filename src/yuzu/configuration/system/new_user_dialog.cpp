// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include "common/common_types.h"
#include "common/fs/path_util.h"
#include "common/uuid.h"
#include "yuzu/configuration/system/profile_avatar_dialog.h"
#include "core/constants.h"
#include "core/file_sys/content_archive.h"
#include "core/file_sys/nca_metadata.h"
#include "core/file_sys/romfs.h"
#include "core/hle/service/acc.h"
#include "core/hle/service/filesystem_types.h"
#include "qt_common/qt_common.h"
#include "yuzu/configuration/system/new_user_dialog.h"
#include "yuzu/util/image_store_provider.h"
#include "yuzu/util/qml_message_box.h"

#include <QFileDialog>
#include <QQmlEngine>
#include <QQuickWidget>
#include <QRegularExpression>
#include <QUrl>
#include <fmt/format.h>

QPixmap NewUserDialog::DefaultAvatar() {
    QPixmap icon;

    icon.fill(Qt::black);
    icon.loadFromData(Core::Constants::ACCOUNT_BACKUP_JPEG.data(),
                      static_cast<u32>(Core::Constants::ACCOUNT_BACKUP_JPEG.size()));

    return icon.scaled(64, 64, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}

QString NewUserDialog::GetImagePath(const Common::UUID& uuid) {
    const auto path =
        Common::FS::GetEdenPath(Common::FS::EdenPath::NANDDir) /
        fmt::format("system/save/8000000000000010/su/avators/{}.jpg", uuid.FormattedString());
    return QString::fromStdString(Common::FS::PathToUTF8String(path));
}

QPixmap NewUserDialog::GetIcon(const Common::UUID& uuid) {
    QPixmap icon{GetImagePath(uuid)};

    if (!icon) {
        return DefaultAvatar();
    }

    return icon.scaled(64, 64, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}

NewUserDialog::NewUserDialog(Common::UUID uuid, const std::string& username, const QString& title,
                             QWidget* parent)
    : QmlDialog(parent), images{new ImageStoreProvider} {
    m_editing = true;
    setup(uuid, username, title);
}

NewUserDialog::NewUserDialog(QWidget* parent) : QmlDialog(parent), images{new ImageStoreProvider} {
    setup(Common::UUID::MakeRandom(), "Eglantine", tr("New User"));
}

void NewUserDialog::setup(Common::UUID uuid, const std::string& username, const QString& title) {
    setObjectName(QStringLiteral("newUserDialog"));
    setWindowTitle(title);
    View()->engine()->addImageProvider(QStringLiteral("newuser"), images);

    if (!m_editing) {
        uuid_text = QString::fromStdString(uuid.RawString()).toUpper();
    } else {
        QByteArray bytes = QByteArray::fromHex(QString::fromStdString(uuid.RawString()).toLatin1());
        std::reverse(bytes.begin(), bytes.end());
        uuid_text = QString::fromLatin1(bytes.toHex().toUpper());
    }
    username_text = QString::fromStdString(username);

    setImage(GetIcon(uuid));

    connect(this, &QDialog::accepted, this, &NewUserDialog::dispatchUser);

    avatar_dialog = new ProfileAvatarDialog(this);

    Expose(QStringLiteral("newUser"), this);
    LoadQml(QUrl{QStringLiteral("qrc:/qml/NewUser.qml")});
}

NewUserDialog::~NewUserDialog() = default;

bool NewUserDialog::isDefaultAvatar() const {
    return m_isDefaultAvatar;
}

void NewUserDialog::setIsDefaultAvatar(bool newIsDefaultAvatar) {
    if (m_isDefaultAvatar == newIsDefaultAvatar)
        return;
    m_isDefaultAvatar = newIsDefaultAvatar;
    emit isDefaultAvatarChanged(m_isDefaultAvatar);
}

void NewUserDialog::selectImage() {
    const auto file = QFileDialog::getOpenFileName(this, tr("Select User Image"), QString(),
                                                   tr("Image Formats (*.jpg *.jpeg *.png *.bmp)"));
    if (file.isEmpty()) {
        return;
    }

    QPixmap image(file);
    if (image.isNull()) {
        return;
    }
    if (image.width() != 256 || image.height() != 256) {
        image = image.scaled(256, 256, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
    }

    setImage(image.scaled(64, 64, Qt::IgnoreAspectRatio));
    setIsDefaultAvatar(false);
}

void NewUserDialog::setAvatar() {
    if (!avatar_dialog->AreImagesLoaded()) {
        if (!LoadAvatarData()) {
            return;
        }
    }
    if (avatar_dialog->exec() == QDialog::Accepted) {
        const QPixmap selected = avatar_dialog->GetSelectedAvatar();
        if (!selected.isNull()) {
            setImage(selected.scaled(64, 64, Qt::IgnoreAspectRatio));
            setIsDefaultAvatar(false);
        }
    }
}

bool NewUserDialog::LoadAvatarData() {
    constexpr u64 AvatarImageDataId = 0x010000000000080AULL;

    auto* bis_system = QtCommon::system->GetFileSystemController().GetSystemNANDContents();
    if (!bis_system) {
        QmlMessageBox::Warning(this, tr("No firmware available"),
                             tr("Please install the firmware to use firmware avatars."));
        return false;
    }
    const auto nca = bis_system->GetEntry(AvatarImageDataId, FileSys::ContentRecordType::Data);
    if (!nca) {
        QmlMessageBox::Warning(this, tr("Error loading archive"),
                             tr("Archive is not available. Please install/reinstall firmware."));
        return false;
    }
    const auto romfs = nca->GetRomFS();
    if (!romfs) {
        QmlMessageBox::Warning(
            this, tr("Error loading archive"),
            tr("Could not locate RomFS. Your file or decryption keys may be corrupted."));
        return false;
    }
    const auto extracted = FileSys::ExtractRomFS(romfs);
    if (!extracted) {
        QmlMessageBox::Warning(
            this, tr("Error extracting archive"),
            tr("Could not extract RomFS. Your file or decryption keys may be corrupted."));
        return false;
    }
    const auto chara_dir = extracted->GetSubdirectory("chara");
    if (!chara_dir) {
        QmlMessageBox::Warning(this, tr("Error finding image directory"),
                             tr("Failed to find image directory in the archive."));
        return false;
    }

    QVector<QPixmap> avatars;
    for (const auto& item : chara_dir->GetFiles()) {
        if (item->GetExtension() != "szs") {
            continue;
        }

        auto image_data = DecompressYaz0(item);
        if (image_data.empty()) {
            continue;
        }
        QImage image(reinterpret_cast<const uchar*>(image_data.data()), 256, 256,
                     QImage::Format_RGBA8888);
        avatars.append(QPixmap::fromImage(image));
    }

    if (avatars.isEmpty()) {
        QmlMessageBox::Warning(this, tr("No avatars found"),
                             tr("No avatar avatars were found in the archive."));
        return false;
    }

    avatar_dialog->LoadImages(avatars);
    return true;
}

std::vector<uint8_t> NewUserDialog::DecompressYaz0(const FileSys::VirtualFile& file) {
    if (!file) {
        throw std::invalid_argument("Null file pointer passed to DecompressYaz0");
    }

    uint32_t magic{};
    file->ReadObject(&magic, 0);
    if (magic != Common::MakeMagic('Y', 'a', 'z', '0')) {
        return std::vector<uint8_t>();
    }

    uint32_t decoded_length{};
    file->ReadObject(&decoded_length, 4);
    decoded_length = Common::swap32(decoded_length);

    std::size_t input_size = file->GetSize() - 16;
    std::vector<uint8_t> input(input_size);
    file->ReadBytes(input.data(), input_size, 16);

    uint32_t input_offset{};
    uint32_t output_offset{};
    std::vector<uint8_t> output(decoded_length);

    uint16_t mask{};
    uint8_t header{};

    while (output_offset < decoded_length) {
        if ((mask >>= 1) == 0) {
            header = input[input_offset++];
            mask = 0x80;
        }

        if ((header & mask) != 0) {
            if (output_offset == output.size()) {
                break;
            }
            output[output_offset++] = input[input_offset++];
        } else {
            uint8_t byte1 = input[input_offset++];
            uint8_t byte2 = input[input_offset++];

            uint32_t dist = ((byte1 & 0xF) << 8) | byte2;
            uint32_t position = output_offset - (dist + 1);

            uint32_t length = byte1 >> 4;
            if (length == 0) {
                length = static_cast<uint32_t>(input[input_offset++]) + 0x12;
            } else {
                length += 2;
            }

            uint32_t gap = output_offset - position;
            uint32_t non_overlapping_length = length;

            if (non_overlapping_length > gap) {
                non_overlapping_length = gap;
            }

            std::memcpy(&output[output_offset], &output[position], non_overlapping_length);
            output_offset += non_overlapping_length;
            position += non_overlapping_length;
            length -= non_overlapping_length;

            while (length-- > 0) {
                output[output_offset++] = output[position++];
            }
        }
    }

    return output;
}

void NewUserDialog::setImage(const QPixmap& pixmap) {
    m_pixmap = pixmap;
    images->Set(QStringLiteral("avatar"), m_pixmap.toImage());
    ++image_revision;
    emit imageChanged();
}

QString NewUserDialog::imageSource() const {
    return QStringLiteral("image://newuser/avatar?r=%1").arg(image_revision);
}

void NewUserDialog::revertImage() {
    setImage(DefaultAvatar());
    setIsDefaultAvatar(true);
}

void NewUserDialog::generateUUID() {
    if (m_editing) {
        return;
    }
    Common::UUID uuid = Common::UUID::MakeRandom();
    setUuid(QString::fromStdString(uuid.RawString()).toUpper());
}

void NewUserDialog::setUuid(const QString& text) {
    if (m_editing || uuid_text == text) {
        return;
    }
    uuid_text = text;
    emit userChanged();
}

void NewUserDialog::setUsername(const QString& text) {
    if (username_text == text) {
        return;
    }
    username_text = text;
    emit userChanged();
}

bool NewUserDialog::uuidValid() const {
    static const QRegularExpression pattern{
        QRegularExpression::anchoredPattern(QStringLiteral("[0-9a-fA-F]{32}"))};
    return pattern.match(uuid_text).hasMatch();
}

bool NewUserDialog::UsernameShapeValid() const {
    static const QRegularExpression pattern{
        QRegularExpression::anchoredPattern(QStringLiteral(".{1,20}"))};
    return pattern.match(username_text).hasMatch();
}

bool NewUserDialog::usernameValid() const {
    return UsernameShapeValid() && static_cast<std::size_t>(username_text.toUtf8().size()) <=
                                       Service::Account::profile_username_size;
}

QString NewUserDialog::uuidToolTip() const {
    return uuidValid() ? tr("All Good", "Tooltip")
                       : tr("Must be 32 hex characters (0-9, a-f)", "Tooltip");
}

QString NewUserDialog::usernameToolTip() const {
    if (usernameValid()) {
        return tr("All Good", "Tooltip");
    }
    return UsernameShapeValid()
               ? tr("Too long: the profile field holds 32 bytes, use fewer or shorter characters",
                    "Tooltip")
               : tr("Must be between 1 and 20 characters", "Tooltip");
}

void NewUserDialog::dispatchUser() {
    if (!uuidValid() || !usernameValid()) {
        return;
    }
    QByteArray bytes = QByteArray::fromHex(uuid_text.toLatin1());

    std::array<u8, 16> uuid_arr;
    std::copy_n(reinterpret_cast<const u8*>(bytes.constData()), 16, uuid_arr.begin());

    if (!m_editing) {
        std::ranges::reverse(uuid_arr);
    }

    Common::UUID uuid(uuid_arr);

    User user{
        .username = username_text,
        .uuid = uuid,
        .pixmap = m_pixmap,
    };

    emit userAdded(user);
}
