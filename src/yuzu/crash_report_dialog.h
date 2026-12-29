// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QDialog>
#include <QFutureWatcher>
#include <QHash>
#include <QImage>
#include <QObject>
#include <QString>
#include <QVariantList>

#include <memory>
#include <mutex>
#include <vector>

#include "yuzu/crash_report.h"

class QCloseEvent;
class QEvent;
class QQuickWidget;
class SettingsTheme;

struct CrashReportImages {
    std::mutex mutex;
    QHash<QString, QImage> images;
};

class CrashReportModel final : public QObject {
    Q_OBJECT

    Q_PROPERTY(bool manual READ isManual CONSTANT)
    Q_PROPERTY(QString heading READ heading CONSTANT)
    Q_PROPERTY(QString game READ game CONSTANT)
    Q_PROPERTY(QString summary READ summary CONSTANT)
    Q_PROPERTY(QString description READ description WRITE setDescription NOTIFY descriptionChanged)
    Q_PROPERTY(bool hasLog READ hasLog CONSTANT)
    Q_PROPERTY(bool includeLog READ includeLog WRITE setIncludeLog NOTIFY includeLogChanged)
    Q_PROPERTY(QString logSummary READ logSummary NOTIFY includeLogChanged)
    Q_PROPERTY(bool capturing READ capturing NOTIFY captureChanged)
    Q_PROPERTY(QString captureStatus READ captureStatus NOTIFY captureChanged)
    Q_PROPERTY(QVariantList attachments READ attachments NOTIFY attachmentsChanged)
    Q_PROPERTY(int attachmentCount READ attachmentCount NOTIFY attachmentsChanged)
    Q_PROPERTY(QString details READ details NOTIFY detailsChanged)
    Q_PROPERTY(QString privacyUrl READ privacyUrl CONSTANT)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(bool hasStatus READ hasStatus NOTIFY statusChanged)
    Q_PROPERTY(bool detailsVisible READ detailsVisible NOTIFY detailsVisibleChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(bool sent READ sent NOTIFY sentChanged)
    Q_PROPERTY(QString reportId READ reportId NOTIFY sentChanged)
    Q_PROPERTY(QString sendLabel READ sendLabel NOTIFY sendLabelChanged)

public:
    enum class Outcome {
        Deferred,
        Declined,
        Sent,
    };

    explicit CrashReportModel(const CrashReports::PendingReport& report_, QObject* parent = nullptr);
    explicit CrashReportModel(const CrashReports::ManualReport& report_, QObject* parent = nullptr);
    ~CrashReportModel() override;

    [[nodiscard]] bool isManual() const {
        return manual_;
    }
    [[nodiscard]] QString heading() const {
        return heading_;
    }
    [[nodiscard]] QString game() const {
        return game_;
    }
    [[nodiscard]] QString summary() const;
    [[nodiscard]] QString description() const {
        return description_;
    }
    void setDescription(const QString& description);
    [[nodiscard]] bool hasLog() const {
        return !log_text_.isEmpty();
    }
    [[nodiscard]] bool includeLog() const {
        return include_log_;
    }
    void setIncludeLog(bool include);
    [[nodiscard]] QString logSummary() const;
    [[nodiscard]] bool capturing() const {
        return capturing_;
    }
    [[nodiscard]] QString captureStatus() const {
        return capture_status_;
    }
    [[nodiscard]] QVariantList attachments() const;
    [[nodiscard]] int attachmentCount() const {
        return static_cast<int>(attachment_items_.size());
    }
    [[nodiscard]] QString details() const;
    [[nodiscard]] QString privacyUrl() const;
    [[nodiscard]] std::shared_ptr<CrashReportImages> Images() const {
        return images_;
    }
    [[nodiscard]] QString status() const {
        return status_;
    }
    [[nodiscard]] bool hasStatus() const {
        return !status_.isEmpty();
    }
    [[nodiscard]] bool detailsVisible() const {
        return details_visible_;
    }
    [[nodiscard]] bool busy() const {
        return busy_;
    }
    [[nodiscard]] bool sent() const {
        return outcome_ == Outcome::Sent;
    }
    [[nodiscard]] QString reportId() const {
        return report_id_;
    }
    [[nodiscard]] QString sendLabel() const;
    [[nodiscard]] Outcome GetOutcome() const {
        return outcome_;
    }

    Q_INVOKABLE void toggleDetails();
    Q_INVOKABLE void openPrivacy();
    Q_INVOKABLE void decline();
    Q_INVOKABLE void send();
    Q_INVOKABLE void finish();
    Q_INVOKABLE void setAttachmentIncluded(int index, bool include);

signals:
    void statusChanged();
    void detailsVisibleChanged();
    void detailsChanged();
    void descriptionChanged();
    void includeLogChanged();
    void captureChanged();
    void attachmentsChanged();
    void busyChanged();
    void sentChanged();
    void sendLabelChanged();
    void finished();

private:
    struct StoredAttachment {
        CrashReports::Attachment attachment;
        bool included{true};
        QString image_id;
    };

    void StartCapture();
    void OnCaptureFinished();
    void OnUploadFinished();

    CrashReports::PendingReport report;
    bool manual_{};
    QString heading_;
    QString game_;
    QString description_;
    QString status_;
    QString report_id_;
    QString capture_status_;
    QString log_text_;
    bool include_log_{};
    bool details_visible_{};
    bool busy_{};
    bool failed_{};
    bool capturing_{};
    Outcome outcome_{Outcome::Deferred};
    std::shared_ptr<CrashReportImages> images_{std::make_shared<CrashReportImages>()};
    std::shared_ptr<std::atomic<bool>> capture_cancel_;
    std::vector<StoredAttachment> attachment_items_;
    u64 next_image_id_{};
    QFutureWatcher<CrashReports::UploadResult> upload_watcher;
    QFutureWatcher<CrashReports::ReportCapture> capture_watcher;
};

class CrashReportDialog final : public QDialog {
    Q_OBJECT

public:
    using Outcome = CrashReportModel::Outcome;

    CrashReportDialog(const CrashReports::PendingReport& report, QWidget* parent = nullptr);
    CrashReportDialog(const CrashReports::ManualReport& report, QWidget* parent = nullptr);
    ~CrashReportDialog() override;

    [[nodiscard]] Outcome GetOutcome() const;
    [[nodiscard]] QString GetReportId() const;

public slots:
    void reject() override;

protected:
    void changeEvent(QEvent* event) override;
    void closeEvent(QCloseEvent* event) override;

private:
    void FinishSetup(int width, int height);

    CrashReportModel* model{};
    SettingsTheme* theme{};
    QQuickWidget* view{};
    QString report_id;
};

class SentReportsModel final : public QObject {
    Q_OBJECT

    Q_PROPERTY(QVariantList reports READ reports NOTIFY reportsChanged)
    Q_PROPERTY(int count READ count NOTIFY reportsChanged)
    Q_PROPERTY(QString selectedId READ selectedId NOTIFY selectedIdChanged)
    Q_PROPERTY(bool hasSelection READ hasSelection NOTIFY selectedIdChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(bool hasStatus READ hasStatus NOTIFY statusChanged)
    Q_PROPERTY(QVariantList messages READ messages NOTIFY messagesChanged)
    Q_PROPERTY(bool messagesLoading READ messagesLoading NOTIFY messagesLoadingChanged)
    Q_PROPERTY(QString messagesStatus READ messagesStatus NOTIFY messagesStatusChanged)
    Q_PROPERTY(bool hasMessagesStatus READ hasMessagesStatus NOTIFY messagesStatusChanged)
    Q_PROPERTY(QString replyText READ replyText WRITE setReplyText NOTIFY replyTextChanged)
    Q_PROPERTY(bool sendingReply READ sendingReply NOTIFY sendingReplyChanged)

public:
    explicit SentReportsModel(QObject* parent = nullptr);

    [[nodiscard]] QVariantList reports() const {
        return reports_;
    }
    [[nodiscard]] int count() const {
        return reports_.size();
    }
    [[nodiscard]] QString selectedId() const {
        return selected_id_;
    }
    [[nodiscard]] bool hasSelection() const {
        return !selected_id_.isEmpty();
    }
    [[nodiscard]] bool busy() const {
        return busy_;
    }
    [[nodiscard]] QString status() const {
        return status_;
    }
    [[nodiscard]] bool hasStatus() const {
        return !status_.isEmpty();
    }
    [[nodiscard]] QVariantList messages() const {
        return messages_;
    }
    [[nodiscard]] bool messagesLoading() const {
        return messages_loading_;
    }
    [[nodiscard]] QString messagesStatus() const {
        return messages_status_;
    }
    [[nodiscard]] bool hasMessagesStatus() const {
        return !messages_status_.isEmpty();
    }
    [[nodiscard]] QString replyText() const {
        return reply_text_;
    }
    void setReplyText(const QString& text);
    [[nodiscard]] bool sendingReply() const {
        return reply_sending_;
    }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void select(const QString& id);
    Q_INVOKABLE void refreshMessages();
    Q_INVOKABLE void sendReply();
    Q_INVOKABLE void deleteSelected();
    Q_INVOKABLE void forgetSelected();
    Q_INVOKABLE void openFolder();
    Q_INVOKABLE void finish();

signals:
    void reportsChanged();
    void selectedIdChanged();
    void busyChanged();
    void statusChanged();
    void messagesChanged();
    void messagesLoadingChanged();
    void messagesStatusChanged();
    void replyTextChanged();
    void sendingReplyChanged();
    void finished();

private:
    void OnDeleteFinished();
    void ClearMessages();
    [[nodiscard]] QString KeyFor(const QString& id) const;

    QVariantList reports_;
    QVariantList messages_;
    QString selected_id_;
    QString status_;
    QString messages_status_;
    QString reply_text_;
    QString deleting_id_;
    QString deleting_key_;
    bool busy_{};
    bool messages_loading_{};
    bool reply_sending_{};
    u64 messages_request_{};
    QFutureWatcher<bool> delete_watcher;
};

class SentReportsDialog final : public QDialog {
    Q_OBJECT

public:
    explicit SentReportsDialog(QWidget* parent = nullptr);
    ~SentReportsDialog() override;

public slots:
    void reject() override;

protected:
    void changeEvent(QEvent* event) override;
    void closeEvent(QCloseEvent* event) override;

private:
    SentReportsModel* model{};
    SettingsTheme* theme{};
    QQuickWidget* view{};
};

QString CrashReportKindLabel(const QString& kind);
