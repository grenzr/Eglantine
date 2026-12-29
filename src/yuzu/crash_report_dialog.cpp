// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QByteArray>
#include <QCloseEvent>
#include <QDateTime>
#include <QDesktopServices>
#include <QEvent>
#include <QGuiApplication>
#include <QMutexLocker>
#include <QPalette>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickImageProvider>
#include <QQuickWidget>
#include <QUrl>
#include <QVBoxLayout>
#include <QVariantMap>
#include <QtConcurrent>

#include "yuzu/configuration/settings_theme.h"
#include "yuzu/crash_report_dialog.h"
#include "yuzu/util/title_bar.h"
#include "yuzu/util/window_decoration.h"

QString CrashReportKindLabel(const QString& kind) {
    if (kind == QStringLiteral("crash")) {
        return QObject::tr("Crash");
    }
    if (kind == QStringLiteral("freeze")) {
        return QObject::tr("Stopped presenting");
    }
    if (kind == QStringLiteral("device_lost")) {
        return QObject::tr("Graphics device lost");
    }
    if (kind == QStringLiteral("out_of_memory")) {
        return QObject::tr("Out of memory");
    }
    if (kind == QStringLiteral("launch_failed")) {
        return QObject::tr("Game did not start");
    }
    if (kind == QStringLiteral("manual")) {
        return QObject::tr("Bug report");
    }
    return QObject::tr("Problem");
}

namespace {

QString DescribeGame(const nlohmann::json& body, const QString& title) {
    QString id;
    QString version;
    if (body.contains("game") && body["game"].is_object()) {
        id = QString::fromStdString(body["game"].value("program_id", std::string{}));
        version = QString::fromStdString(body["game"].value("version", std::string{}));
    }
    QStringList parts;
    if (!title.isEmpty()) {
        parts.push_back(title);
    } else if (!id.isEmpty()) {
        parts.push_back(id);
    }
    if (!version.isEmpty()) {
        parts.push_back(version);
    }
    if (!id.isEmpty() && !title.isEmpty()) {
        parts.push_back(id);
    }
    return parts.join(QStringLiteral(" | "));
}

CrashReportDialog::Outcome ToPublicOutcome(CrashReportModel::Outcome outcome) {
    switch (outcome) {
    case CrashReportModel::Outcome::Deferred:
        return CrashReportDialog::Outcome::Deferred;
    case CrashReportModel::Outcome::Declined:
        return CrashReportDialog::Outcome::Declined;
    case CrashReportModel::Outcome::Sent:
        return CrashReportDialog::Outcome::Sent;
    }
    return CrashReportDialog::Outcome::Deferred;
}

class CrashReportImageProvider final : public QQuickImageProvider {
public:
    explicit CrashReportImageProvider(std::shared_ptr<CrashReportImages> images_)
        : QQuickImageProvider(QQuickImageProvider::Image), images{std::move(images_)} {}

    QImage requestImage(const QString& id, QSize* size, const QSize& requestedSize) override {
        QImage image;
        {
            QMutexLocker locker{&images->mutex};
            image = images->images.value(id);
        }
        if (image.isNull()) {
            return image;
        }
        if (size != nullptr) {
            *size = image.size();
        }
        if (requestedSize.isValid() && !requestedSize.isEmpty()) {
            image = image.scaled(requestedSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        }
        return image;
    }

private:
    std::shared_ptr<CrashReportImages> images;
};

}

CrashReportModel::CrashReportModel(const CrashReports::PendingReport& report_, QObject* parent)
    : QObject(parent), report(report_), heading_(tr("Sorry, something went wrong...")),
      game_(DescribeGame(report.body, QString::fromStdString(report.title))),
      log_text_(QString::fromStdString(report.log)), include_log_(!report.log.empty()) {
    connect(&upload_watcher, &QFutureWatcher<CrashReports::UploadResult>::finished, this,
            &CrashReportModel::OnUploadFinished);
    connect(&capture_watcher, &QFutureWatcher<CrashReports::ReportCapture>::finished, this,
            &CrashReportModel::OnCaptureFinished);
}

CrashReportModel::CrashReportModel(const CrashReports::ManualReport& report_, QObject* parent)
    : QObject(parent), manual_(true), heading_(tr("Report a bug")),
      game_(DescribeGame(report_.body, QString::fromStdString(report_.title))),
      log_text_(QString::fromStdString(report_.log)), include_log_(!report_.log.empty()) {
    report.body = report_.body;
    report.title = report_.title;
    report.log = report_.log;
    connect(&upload_watcher, &QFutureWatcher<CrashReports::UploadResult>::finished, this,
            &CrashReportModel::OnUploadFinished);
    connect(&capture_watcher, &QFutureWatcher<CrashReports::ReportCapture>::finished, this,
            &CrashReportModel::OnCaptureFinished);
    if (report_.capture_frames) {
        StartCapture();
    }
}

CrashReportModel::~CrashReportModel() {
    if (capture_cancel_) {
        capture_cancel_->store(true, std::memory_order_relaxed);
    }
    if (capture_watcher.isRunning()) {
        capture_watcher.waitForFinished();
    }
}

QString CrashReportModel::summary() const {
    if (manual_) {
        return tr("Nothing is sent unless you choose Send report. This report contains the text "
                  "you type, and optionally the redacted recent log, a screenshot and color "
                  "attachment images from the current frame. Frame images can show game content, "
                  "names or other private details, so review them before sending.");
    }
    return tr("Nothing is sent unless you choose Send report. You can help fix this by sending a "
              "small report. It contains the failure, the game ID and version, changed settings, "
              "a hardware and system summary, and optionally a redacted recent log. It does not "
              "add your name, user name, file paths, screenshots, saves, keys, or accounts, but "
              "optional free text you type is not redacted and can identify you.");
}

void CrashReportModel::setDescription(const QString& description) {
    const QString clipped = description.left(CrashReports::MaxDescriptionLength);
    if (description_ == clipped) {
        return;
    }
    description_ = clipped;
    emit descriptionChanged();
    emit detailsChanged();
}

void CrashReportModel::setIncludeLog(bool include) {
    if (!hasLog() || include_log_ == include) {
        return;
    }
    include_log_ = include;
    emit includeLogChanged();
    emit detailsChanged();
}

QString CrashReportModel::logSummary() const {
    const qsizetype bytes = log_text_.toUtf8().size();
    const qsizetype kib = (bytes + 1023) / 1024;
    return tr("Include recent log (redacted, %1 KiB)").arg(kib);
}

QVariantList CrashReportModel::attachments() const {
    QVariantList list;
    for (const StoredAttachment& item : attachment_items_) {
        QVariantMap entry;
        entry.insert(QStringLiteral("imageId"), item.image_id);
        entry.insert(QStringLiteral("name"), QString::fromStdString(item.attachment.name));
        entry.insert(QStringLiteral("kind"),
                     item.attachment.kind == "screenshot" ? tr("Screenshot")
                                                          : tr("Color attachment"));
        entry.insert(QStringLiteral("size"),
                     tr("%1 KiB").arg((item.attachment.bytes.size() + 1023) / 1024));
        entry.insert(QStringLiteral("included"), item.included);
        list.push_back(entry);
    }
    return list;
}

void CrashReportModel::setAttachmentIncluded(int index, bool include) {
    if (busy_ || sent() || index < 0 ||
        static_cast<size_t>(index) >= attachment_items_.size()) {
        return;
    }
    StoredAttachment& item = attachment_items_[static_cast<size_t>(index)];
    if (item.included == include) {
        return;
    }
    item.included = include;
    emit attachmentsChanged();
    emit detailsChanged();
}

QString CrashReportModel::details() const {
    nlohmann::json preview = report.body;
    if (manual_ || !description_.isEmpty()) {
        preview["description"] = description_.toStdString();
    }
    if (manual_) {
        nlohmann::json list = nlohmann::json::array();
        for (const StoredAttachment& item : attachment_items_) {
            if (!item.included) {
                continue;
            }
            list.push_back({
                {"name", item.attachment.name},
                {"kind", item.attachment.kind},
                {"mime", item.attachment.mime},
                {"bytes", item.attachment.bytes.size()},
            });
        }
        if (!list.empty()) {
            preview["attachments"] = std::move(list);
        }
    }
    QString text = QString::fromStdString(
        preview.dump(2, ' ', false, nlohmann::json::error_handler_t::replace));
    if (include_log_ && !log_text_.isEmpty()) {
        text += tr("\n\nRecent log (redacted, sent as the \"log\" field):\n%1").arg(log_text_);
    }
    return text;
}

QString CrashReportModel::privacyUrl() const {
    return QString::fromLatin1(CrashReports::PrivacyUrl);
}

QString CrashReportModel::sendLabel() const {
    return failed_ ? tr("Retry") : tr("Send report");
}

void CrashReportModel::toggleDetails() {
    details_visible_ = !details_visible_;
    emit detailsVisibleChanged();
}

void CrashReportModel::openPrivacy() {
    QDesktopServices::openUrl(QUrl(privacyUrl()));
}

void CrashReportModel::decline() {
    if (busy_ || outcome_ == Outcome::Sent) {
        return;
    }
    outcome_ = Outcome::Declined;
    emit sentChanged();
    emit finished();
}

void CrashReportModel::send() {
    if (busy_ || capturing_ || outcome_ == Outcome::Sent) {
        return;
    }
    busy_ = true;
    failed_ = false;
    status_ = tr("Sending report...");
    emit busyChanged();
    emit statusChanged();
    emit sendLabelChanged();
    nlohmann::json payload = report.body;
    if (manual_ || !description_.isEmpty()) {
        payload["description"] = description_.toStdString();
    }
    if (manual_) {
        nlohmann::json list = nlohmann::json::array();
        for (const StoredAttachment& item : attachment_items_) {
            if (!item.included) {
                continue;
            }
            const QByteArray bytes = QByteArray::fromRawData(
                reinterpret_cast<const char*>(item.attachment.bytes.data()),
                static_cast<qsizetype>(item.attachment.bytes.size()));
            list.push_back({
                {"name", item.attachment.name},
                {"kind", item.attachment.kind},
                {"mime", item.attachment.mime},
                {"data_base64", bytes.toBase64().toStdString()},
            });
        }
        if (!list.empty()) {
            payload["attachments"] = std::move(list);
        }
    }
    if (include_log_ && !log_text_.isEmpty()) {
        payload["log"] = log_text_.toStdString();
    }
    const nlohmann::json body = CrashReports::WithConsent(payload);
    upload_watcher.setFuture(QtConcurrent::run([body] { return CrashReports::Submit(body); }));
}

void CrashReportModel::finish() {
    emit finished();
}

void CrashReportModel::StartCapture() {
    capturing_ = true;
    capture_status_ = tr("Capturing the current frame and its color attachments...");
    capture_cancel_ = std::make_shared<std::atomic<bool>>(false);
    auto cancel = capture_cancel_;
    capture_watcher.setFuture(QtConcurrent::run([cancel] {
        return CrashReports::CaptureCurrentFrame(*cancel);
    }));
    emit captureChanged();
}

void CrashReportModel::OnCaptureFinished() {
    capturing_ = false;
    if (!capture_watcher.isFinished()) {
        emit captureChanged();
        return;
    }
    CrashReports::ReportCapture result = capture_watcher.result();
    {
        QMutexLocker locker{&images_->mutex};
        images_->images.clear();
    }
    attachment_items_.clear();
    if (!result.error.empty()) {
        capture_status_ =
            tr("Frame images were not captured: %1").arg(QString::fromStdString(result.error));
    } else if (result.attachments.empty()) {
        capture_status_ = tr("The captured frame had no screenshot or color attachments.");
    } else {
        size_t color_count = 0;
        for (CrashReports::Attachment& attachment : result.attachments) {
            const QString image_id = QStringLiteral("attachment-%1").arg(++next_image_id_);
            QImage image = QImage::fromData(attachment.bytes.data(),
                                            static_cast<int>(attachment.bytes.size()));
            if (!image.isNull()) {
                QMutexLocker locker{&images_->mutex};
                images_->images.insert(image_id, std::move(image));
            }
            if (attachment.kind == "color_attachment") {
                ++color_count;
            }
            attachment_items_.push_back(StoredAttachment{
                .attachment = std::move(attachment),
                .included = true,
                .image_id = image_id,
            });
        }
        capture_status_ =
            tr("Captured a screenshot and %1 color attachment(s).").arg(color_count);
    }
    emit captureChanged();
    emit attachmentsChanged();
    emit detailsChanged();
}

void CrashReportModel::OnUploadFinished() {
    busy_ = false;
    if (!upload_watcher.isFinished()) {
        emit busyChanged();
        return;
    }
    const CrashReports::UploadResult result = upload_watcher.result();
    if (result.ok) {
        outcome_ = Outcome::Sent;
        report_id_ = QString::fromStdString(result.id);
        const QString kind = QString::fromStdString(report.body.value("kind", std::string{}));
        QString game_id;
        if (report.body.contains("game") && report.body["game"].is_object()) {
            game_id =
                QString::fromStdString(report.body["game"].value("program_id", std::string{}));
        }
        CrashReports::AddSentReport({
            .id = result.id,
            .delete_key = result.delete_key,
            .day = report.body.value("day", std::string{}),
            .kind = kind.toStdString(),
            .game_id = game_id.toStdString(),
        });
        if (!report.path.empty()) {
            CrashReports::DeletePendingReport(report.path);
        }
        status_ = tr("Report sent. Its ID is %1. You can read replies or delete it later from "
                     "Help > Sent Crash Reports.")
                      .arg(report_id_);
        emit busyChanged();
        emit statusChanged();
        emit sentChanged();
        return;
    }
    failed_ = true;
    status_ = tr("The report could not be sent: %1 The report stays on this PC and you can try "
                 "again later.")
                  .arg(QString::fromStdString(result.error));
    emit busyChanged();
    emit statusChanged();
    emit sendLabelChanged();
}

CrashReportDialog::CrashReportDialog(const CrashReports::PendingReport& report, QWidget* parent)
    : QDialog(parent) {
    setWindowTitle(tr("Crash Reporter"));
    model = new CrashReportModel(report, this);
    FinishSetup(640, 500);
}

CrashReportDialog::CrashReportDialog(const CrashReports::ManualReport& report, QWidget* parent)
    : QDialog(parent) {
    setWindowTitle(tr("Report a bug"));
    model = new CrashReportModel(report, this);
    FinishSetup(720, 640);
}

void CrashReportDialog::FinishSetup(int width, int height) {
    setObjectName(QStringLiteral("crashReportDialog"));
    setModal(true);
    WindowChrome::PrepareWindow(this);
    if (auto* const widget = parentWidget()) {
        setWindowIcon(widget->windowIcon());
    }
    setMinimumSize(560, 420);
    theme = new SettingsTheme(this);
    view = new QQuickWidget(this);
    view->setObjectName(QStringLiteral("crashReportView"));
    view->setResizeMode(QQuickWidget::SizeRootObjectToView);
    view->setClearColor(palette().color(QPalette::Window));
    view->engine()->addImageProvider(QStringLiteral("crashreport"),
                                     new CrashReportImageProvider(model->Images()));
    view->rootContext()->setContextProperty(QStringLiteral("theme"), theme);
    view->rootContext()->setContextProperty(QStringLiteral("crashReport"), model);
    view->setSource(QUrl{QStringLiteral("qrc:/qml/CrashReportDialog.qml")});
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(TitleBarCornerRadius, 0, TitleBarCornerRadius,
                               TitleBarCornerRadius);
    layout->addWidget(view);
    connect(model, &CrashReportModel::finished, this, &QDialog::accept);
    resize(width, height);
}

CrashReportDialog::~CrashReportDialog() {
    view->setSource(QUrl{});
}

CrashReportDialog::Outcome CrashReportDialog::GetOutcome() const {
    return ToPublicOutcome(model->GetOutcome());
}

QString CrashReportDialog::GetReportId() const {
    return model->reportId();
}

void CrashReportDialog::reject() {
    if (model->busy()) {
        return;
    }
    QDialog::reject();
}

void CrashReportDialog::changeEvent(QEvent* event) {
    if (event->type() == QEvent::PaletteChange ||
        event->type() == QEvent::ApplicationPaletteChange) {
        const QPalette current = qApp->palette();
        theme->Update(current);
        view->setClearColor(current.color(QPalette::Window));
    }
    QDialog::changeEvent(event);
}

void CrashReportDialog::closeEvent(QCloseEvent* event) {
    if (model->busy()) {
        event->ignore();
        return;
    }
    QDialog::closeEvent(event);
}

SentReportsModel::SentReportsModel(QObject* parent) : QObject(parent) {
    connect(&delete_watcher, &QFutureWatcher<bool>::finished, this,
            &SentReportsModel::OnDeleteFinished);
    refresh();
}

void SentReportsModel::refresh() {
    reports_.clear();
    for (const auto& report : CrashReports::SentReports()) {
        QVariantMap item;
        item.insert(QStringLiteral("id"), QString::fromStdString(report.id));
        item.insert(QStringLiteral("day"), QString::fromStdString(report.day));
        item.insert(QStringLiteral("kind"), CrashReportKindLabel(QString::fromStdString(report.kind)));
        item.insert(QStringLiteral("game"), QString::fromStdString(report.game_id));
        reports_.push_back(item);
    }
    if (!selected_id_.isEmpty()) {
        bool found = false;
        for (const QVariant& item : reports_) {
            if (item.toMap().value(QStringLiteral("id")).toString() == selected_id_) {
                found = true;
                break;
            }
        }
        if (!found) {
            selected_id_.clear();
            emit selectedIdChanged();
            ClearMessages();
        }
    }
    emit reportsChanged();
}

void SentReportsModel::select(const QString& id) {
    if (selected_id_ == id) {
        return;
    }
    selected_id_ = id;
    emit selectedIdChanged();
    reply_text_.clear();
    emit replyTextChanged();
    refreshMessages();
}

QString SentReportsModel::KeyFor(const QString& id) const {
    for (const auto& report : CrashReports::SentReports()) {
        if (QString::fromStdString(report.id) == id) {
            return QString::fromStdString(report.delete_key);
        }
    }
    return {};
}

void SentReportsModel::ClearMessages() {
    ++messages_request_;
    messages_.clear();
    messages_status_.clear();
    messages_loading_ = false;
    reply_text_.clear();
    emit messagesChanged();
    emit messagesStatusChanged();
    emit messagesLoadingChanged();
    emit replyTextChanged();
}

void SentReportsModel::refreshMessages() {
    ++messages_request_;
    messages_.clear();
    messages_status_.clear();
    messages_loading_ = false;
    emit messagesChanged();
    if (selected_id_.isEmpty()) {
        emit messagesStatusChanged();
        emit messagesLoadingChanged();
        return;
    }
    const QString key = KeyFor(selected_id_);
    if (key.isEmpty()) {
        messages_status_ = tr("This report has no private key on this PC.");
        emit messagesStatusChanged();
        emit messagesLoadingChanged();
        return;
    }
    const std::string id = selected_id_.toStdString();
    const std::string key_text = key.toStdString();
    const u64 token = messages_request_;
    messages_loading_ = true;
    messages_status_ = tr("Loading messages...");
    emit messagesStatusChanged();
    emit messagesLoadingChanged();
    auto* watcher = new QFutureWatcher<CrashReports::ReportMessages>(this);
    connect(watcher, &QFutureWatcher<CrashReports::ReportMessages>::finished, this,
            [this, watcher, token] {
                const CrashReports::ReportMessages result = watcher->result();
                watcher->deleteLater();
                if (token != messages_request_) {
                    return;
                }
                messages_loading_ = false;
                messages_.clear();
                if (!result.ok) {
                    messages_status_ = tr("Messages could not be loaded: %1")
                                           .arg(QString::fromStdString(result.error));
                    emit messagesLoadingChanged();
                    emit messagesStatusChanged();
                    emit messagesChanged();
                    return;
                }
                for (const auto& message : result.messages) {
                    const QString author = QString::fromStdString(message.author);
                    QString author_label;
                    if (author == QStringLiteral("maintainer")) {
                        const QString login = QString::fromStdString(message.author_login);
                        author_label =
                            login.isEmpty() ? tr("Maintainer") : tr("Maintainer (%1)").arg(login);
                    } else {
                        author_label = tr("You");
                    }
                    QString time = QString::fromStdString(message.created_at);
                    const QDateTime parsed = QDateTime::fromString(time, Qt::ISODate);
                    if (parsed.isValid()) {
                        time = parsed.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm"));
                    }
                    QVariantMap item;
                    item.insert(QStringLiteral("author"), author);
                    item.insert(QStringLiteral("authorLabel"), author_label);
                    item.insert(QStringLiteral("body"), QString::fromStdString(message.body));
                    item.insert(QStringLiteral("time"), time);
                    item.insert(QStringLiteral("read"), message.read);
                    messages_.push_back(item);
                }
                messages_status_.clear();
                emit messagesLoadingChanged();
                emit messagesStatusChanged();
                emit messagesChanged();
            });
    watcher->setFuture(QtConcurrent::run([id, key_text] {
        return CrashReports::FetchReportMessages(id, key_text, true);
    }));
}

void SentReportsModel::setReplyText(const QString& text) {
    const QString clipped = text.left(CrashReports::MaxMessageLength);
    if (reply_text_ == clipped) {
        return;
    }
    reply_text_ = clipped;
    emit replyTextChanged();
}

void SentReportsModel::sendReply() {
    if (reply_sending_ || selected_id_.isEmpty()) {
        return;
    }
    const QString text = reply_text_.trimmed();
    if (text.isEmpty()) {
        return;
    }
    const QString key = KeyFor(selected_id_);
    if (key.isEmpty()) {
        messages_status_ = tr("This report has no private key on this PC.");
        emit messagesStatusChanged();
        return;
    }
    const QString id = selected_id_;
    const std::string id_text = id.toStdString();
    const std::string key_text = key.toStdString();
    const std::string body = text.toStdString();
    reply_sending_ = true;
    messages_status_ = tr("Sending reply...");
    emit sendingReplyChanged();
    emit messagesStatusChanged();
    auto* watcher = new QFutureWatcher<CrashReports::SendMessageResult>(this);
    connect(watcher, &QFutureWatcher<CrashReports::SendMessageResult>::finished, this,
            [this, watcher, id] {
                const CrashReports::SendMessageResult result = watcher->result();
                watcher->deleteLater();
                reply_sending_ = false;
                emit sendingReplyChanged();
                if (!result.ok) {
                    messages_status_ = tr("Reply could not be sent: %1")
                                           .arg(QString::fromStdString(result.error));
                    emit messagesStatusChanged();
                    return;
                }
                status_ = tr("Reply sent to the Eglantine team.");
                emit statusChanged();
                if (selected_id_ == id) {
                    reply_text_.clear();
                    emit replyTextChanged();
                    refreshMessages();
                }
            });
    watcher->setFuture(QtConcurrent::run([id_text, key_text, body] {
        return CrashReports::SendReportMessage(id_text, key_text, body);
    }));
}

void SentReportsModel::deleteSelected() {
    if (busy_ || selected_id_.isEmpty()) {
        return;
    }
    deleting_id_ = selected_id_;
    deleting_key_.clear();
    for (const auto& report : CrashReports::SentReports()) {
        if (QString::fromStdString(report.id) == deleting_id_) {
            deleting_key_ = QString::fromStdString(report.delete_key);
            break;
        }
    }
    if (deleting_key_.isEmpty()) {
        return;
    }
    busy_ = true;
    status_ = tr("Deleting report from the server...");
    emit busyChanged();
    emit statusChanged();
    const std::string id = deleting_id_.toStdString();
    const std::string key = deleting_key_.toStdString();
    delete_watcher.setFuture(
        QtConcurrent::run([id, key] { return CrashReports::DeleteRemoteReport(id, key); }));
}

void SentReportsModel::OnDeleteFinished() {
    busy_ = false;
    if (delete_watcher.isFinished() && delete_watcher.result()) {
        CrashReports::RemoveSentReport(deleting_id_.toStdString());
        status_ =
            tr("Report %1 was deleted from this PC and from the report server.").arg(deleting_id_);
        emit busyChanged();
        emit statusChanged();
        refresh();
        return;
    }
    status_ = tr("The report could not be deleted from the server. Try again later.");
    emit busyChanged();
    emit statusChanged();
}

void SentReportsModel::forgetSelected() {
    if (busy_ || selected_id_.isEmpty()) {
        return;
    }
    CrashReports::RemoveSentReport(selected_id_.toStdString());
    status_ = tr("Forgot report %1 on this PC.").arg(selected_id_);
    emit statusChanged();
    refresh();
}

void SentReportsModel::openFolder() {
    QDesktopServices::openUrl(
        QUrl::fromLocalFile(QString::fromStdString(CrashReports::Directory().string())));
}

void SentReportsModel::finish() {
    emit finished();
}

SentReportsDialog::SentReportsDialog(QWidget* parent) : QDialog(parent) {
    setObjectName(QStringLiteral("sentReportsDialog"));
    setWindowTitle(tr("Sent Crash Reports"));
    setModal(true);
    WindowChrome::PrepareWindow(this);
    if (parent != nullptr) {
        setWindowIcon(parent->windowIcon());
    }
    setMinimumSize(620, 540);
    model = new SentReportsModel(this);
    theme = new SettingsTheme(this);
    view = new QQuickWidget(this);
    view->setObjectName(QStringLiteral("sentReportsView"));
    view->setResizeMode(QQuickWidget::SizeRootObjectToView);
    view->setClearColor(palette().color(QPalette::Window));
    view->rootContext()->setContextProperty(QStringLiteral("theme"), theme);
    view->rootContext()->setContextProperty(QStringLiteral("sentReports"), model);
    view->setSource(QUrl{QStringLiteral("qrc:/qml/SentReportsDialog.qml")});
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(TitleBarCornerRadius, 0, TitleBarCornerRadius,
                               TitleBarCornerRadius);
    layout->addWidget(view);
    connect(model, &SentReportsModel::finished, this, &QDialog::accept);
    resize(820, 640);
}

SentReportsDialog::~SentReportsDialog() {
    view->setSource(QUrl{});
}

void SentReportsDialog::reject() {
    if (model->busy()) {
        return;
    }
    QDialog::reject();
}

void SentReportsDialog::changeEvent(QEvent* event) {
    if (event->type() == QEvent::PaletteChange ||
        event->type() == QEvent::ApplicationPaletteChange) {
        const QPalette current = qApp->palette();
        theme->Update(current);
        view->setClearColor(current.color(QPalette::Window));
    }
    QDialog::changeEvent(event);
}

void SentReportsDialog::closeEvent(QCloseEvent* event) {
    if (model->busy()) {
        event->ignore();
        return;
    }
    QDialog::closeEvent(event);
}
