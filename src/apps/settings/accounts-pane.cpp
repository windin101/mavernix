#include "accounts-pane.hpp"

#include "choices.hpp"
#include "google-account.hpp"
#include "pane-parts.hpp"
#include "secret-store.hpp"
#include "settings-controls.hpp"

#include <QCheckBox>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLinearGradient>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStandardPaths>
#include <QUrl>
#include <QVBoxLayout>

namespace
{

QPixmap makeGoogleBadge(int size)
{
    const int dpr = 2;
    QPixmap pm(size * dpr, size * dpr);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);

    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    QLinearGradient grad(0, 0, size, size);
    grad.setColorAt(0.0, QColor(0x42, 0x85, 0xf4));
    grad.setColorAt(1.0, QColor(0x2a, 0x62, 0xc9));
    p.setPen(Qt::NoPen);
    p.setBrush(grad);
    p.drawEllipse(0, 0, size, size);

    QFont f = p.font();
    f.setPixelSize(size / 2);
    f.setBold(true);
    p.setFont(f);
    p.setPen(Qt::white);
    p.drawText(QRect(0, 0, size, size), Qt::AlignCenter, QStringLiteral("G"));
    p.end();
    return pm;
}

QPixmap makeRoundAvatar(const QPixmap& source, int size)
{
    if (source.isNull())
    {
        return makeGoogleBadge(size);
    }
    const int dpr = 2;
    QPixmap out(size * dpr, size * dpr);
    out.setDevicePixelRatio(dpr);
    out.fill(Qt::transparent);

    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    QPainterPath clip;
    clip.addEllipse(0, 0, size, size);
    p.setClipPath(clip);

    const QPixmap scaled = source.scaled(size * dpr, size * dpr, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
    const int sx = (scaled.width() - size * dpr) / 2;
    const int sy = (scaled.height() - size * dpr) / 2;
    p.drawPixmap(QRect(0, 0, size, size), scaled, QRect(sx, sy, size * dpr, size * dpr));
    p.end();
    return out;
}

QFrame* makeCard(QWidget* parent)
{
    auto* card = new QFrame(parent);
    card->setObjectName(QStringLiteral("settingsCard"));
    card->setFrameShape(QFrame::StyledPanel);
    card->setFrameShadow(QFrame::Plain);
    const QPalette pal = parent != nullptr ? parent->palette() : card->palette();
    card->setStyleSheet(
        QStringLiteral(
            "QFrame#settingsCard { background-color: %1; border: 1px solid %2; border-radius: 12px; }"
            "QFrame#settingsCard QLabel { border: none; background: transparent; }"
            "QFrame#settingsCard QCheckBox { border: none; background: transparent; }")
            .arg(SettingsUI::cssRgba(SettingsUI::cardColor(pal)),
                SettingsUI::cssRgba(SettingsUI::cardBorderColor(pal))));
    return card;
}

QFrame* makeDivider()
{
    auto* line = new QFrame;
    line->setFrameShape(QFrame::HLine);
    line->setFixedHeight(1);
    line->setStyleSheet(QStringLiteral("background-color: %1; border: none;")
                            .arg(SettingsUI::cssRgba(SettingsUI::dividerColor(line->palette()))));
    return line;
}

} // namespace

AccountsPane::AccountsPane(Choices& choices, QWidget* parent) : QWidget(parent), choices(choices)
{
    setFixedWidth(intro_width_px);
    manager = new GoogleAccountManager(this);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(14);

    // --- Account Header Card ---
    auto* account_card = makeCard(this);
    auto* acct_row = new QHBoxLayout(account_card);
    acct_row->setContentsMargins(16, 16, 16, 16);
    acct_row->setSpacing(14);

    avatar_label = new QLabel;
    avatar_label->setFixedSize(56, 56);
    avatar_label->setPixmap(makeGoogleBadge(56));
    acct_row->addWidget(avatar_label, 0, Qt::AlignVCenter);

    auto* info_col = new QVBoxLayout;
    info_col->setSpacing(2);

    name_label = new QLabel(QStringLiteral("Google Account"));
    QFont name_font = SettingsUI::adjustedFont(name_label->font(), 2);
    name_font.setBold(true);
    name_label->setFont(name_font);
    info_col->addWidget(name_label);

    email_label = new QLabel(QStringLiteral("Sign in to sync Drive, Calendar, Tasks, and Contacts"));
    email_label->setWordWrap(true);
    email_label->setFont(scaled_font(email_label->font(), small_words_scale));
    info_col->addWidget(email_label);

    cred_badge = new QLabel;
    cred_badge->setFont(scaled_font(cred_badge->font(), small_words_scale));
    info_col->addWidget(cred_badge);
    acct_row->addLayout(info_col, 1);

    auto* btn_col = new QVBoxLayout;
    btn_col->setSpacing(6);

    auth_btn = new QPushButton(QStringLiteral("Sign In with Google…"));
    auth_btn->setDefault(true);
    connect(auth_btn, &QPushButton::clicked, this, &AccountsPane::handlePrimaryAuthClick);
    btn_col->addWidget(auth_btn);

    import_btn = new QPushButton(QStringLiteral("Import Client JSON…"));
    connect(import_btn, &QPushButton::clicked, this, &AccountsPane::importClientJson);
    btn_col->addWidget(import_btn);

    acct_row->addLayout(btn_col, 0);
    root->addWidget(account_card);

    // --- Status / Error Banner ---
    status_banner = new QLabel;
    status_banner->setTextFormat(Qt::PlainText);
    status_banner->setWordWrap(true);
    status_banner->setVisible(false);
    status_banner->setContentsMargins(10, 6, 10, 6);
    root->addWidget(status_banner);

    // --- Setup Tip (shown only until client JSON is imported) ---
    setup_tip = new QLabel(QStringLiteral(
        "To connect your Google account, download a Desktop OAuth Client JSON from Google Cloud Console "
        "(APIs & Services → Credentials, with Drive, Calendar, Tasks, and People APIs enabled and the consent "
        "screen published to Production) and click <b>Import Client JSON…</b>."));
    setup_tip->setWordWrap(true);
    setup_tip->setFont(scaled_font(setup_tip->font(), small_words_scale));
    root->addWidget(setup_tip);

    // --- Storage Quota Card ---
    quota_card = makeCard(this);
    auto* quota_col = new QVBoxLayout(quota_card);
    quota_col->setContentsMargins(16, 12, 16, 12);
    quota_col->setSpacing(6);

    auto* quota_hdr = new QHBoxLayout;
    auto* quota_title = new QLabel(QStringLiteral("Google Storage"));
    QFont qt_font = quota_title->font();
    qt_font.setBold(true);
    quota_title->setFont(qt_font);
    quota_hdr->addWidget(quota_title);
    quota_hdr->addStretch();

    quota_label = new QLabel(QStringLiteral("Checking…"));
    quota_label->setFont(scaled_font(quota_label->font(), small_words_scale));
    quota_hdr->addWidget(quota_label);
    quota_col->addLayout(quota_hdr);

    quota_bar = new QProgressBar;
    quota_bar->setRange(0, 1000);
    quota_bar->setValue(0);
    quota_bar->setTextVisible(false);
    quota_bar->setFixedHeight(8);
    quota_col->addWidget(quota_bar);
    root->addWidget(quota_card);

    // --- Services Card ---
    auto* services_heading = new QLabel(QStringLiteral("Apps Using Google Account"));
    QFont sh_font = services_heading->font();
    sh_font.setBold(true);
    services_heading->setFont(sh_font);
    root->addWidget(services_heading);

    auto* services_card = makeCard(this);
    auto* svc_col = new QVBoxLayout(services_card);
    svc_col->setContentsMargins(16, 14, 16, 14);
    svc_col->setSpacing(10);

    // Google Drive row
    auto* drive_row = new QHBoxLayout;
    drive_row->setSpacing(10);
    drive_check = new QCheckBox(QStringLiteral("Google Drive"));
    QFont dc_font = drive_check->font();
    dc_font.setBold(true);
    drive_check->setFont(dc_font);
    connect(drive_check, &QCheckBox::toggled, this, [this](bool on) { manager->setDriveEnabled(on); });
    drive_row->addWidget(drive_check);

    drive_status_label = new QLabel(QStringLiteral("Off"));
    drive_status_label->setFont(scaled_font(drive_status_label->font(), small_words_scale));
    drive_row->addWidget(drive_status_label, 1);

    open_drive_btn = new QPushButton(QStringLiteral("Open Folder"));
    connect(open_drive_btn, &QPushButton::clicked, this, &AccountsPane::openDriveFolder);
    drive_row->addWidget(open_drive_btn);

    auto* open_notes_btn = new QPushButton(QStringLiteral("Open Notes"));
    connect(open_notes_btn, &QPushButton::clicked, this,
            []() { QProcess::startDetached(QStringLiteral("mavernix-notes"), {}); });
    drive_row->addWidget(open_notes_btn);

    remount_btn = new QPushButton(QStringLiteral("Remount"));
    connect(remount_btn, &QPushButton::clicked, this, [this]() { manager->remountDrive(); });
    drive_row->addWidget(remount_btn);
    svc_col->addLayout(drive_row);

    auto* drive_note = new QLabel(QStringLiteral(
        "Mounts your Drive via rclone VFS at ~/Google Drive, adds it to Dolphin's Places sidebar, and syncs "
        "Notes in ~/Google Drive/Notes."));
    drive_note->setWordWrap(true);
    drive_note->setFont(scaled_font(drive_note->font(), small_words_scale));
    drive_note->setContentsMargins(24, 0, 0, 2);
    svc_col->addWidget(drive_note);

    svc_col->addWidget(makeDivider());

    auto makeServiceRow = [svc_col](QCheckBox* box, const QString& noteText, const QString& execName) {
        auto* row = new QHBoxLayout;
        row->setSpacing(10);
        row->addWidget(with_note(box, noteText), 1);
        auto* openBtn = new QPushButton(QStringLiteral("Open"));
        QObject::connect(openBtn, &QPushButton::clicked, box,
                         [execName]() { QProcess::startDetached(execName, {}); });
        row->addWidget(openBtn, 0, Qt::AlignTop);
        svc_col->addLayout(row);
    };

    // Calendar row
    calendar_check = new QCheckBox(QStringLiteral("Calendar — Calendar app, desktop widget & menu bar"));
    connect(calendar_check, &QCheckBox::toggled, this,
            [this](bool on) { manager->setServiceToggle(QStringLiteral("calendar"), on); });
    makeServiceRow(calendar_check,
                   QStringLiteral("Syncs events to the native Calendar app, desktop widget, and menu bar clock."),
                   QStringLiteral("mavernix-calendar"));

    svc_col->addWidget(makeDivider());

    // Reminders & Tasks row
    tasks_check = new QCheckBox(QStringLiteral("Reminders & Tasks — Reminders app & desktop widget"));
    connect(tasks_check, &QCheckBox::toggled, this,
            [this](bool on) { manager->setServiceToggle(QStringLiteral("tasks"), on); });
    makeServiceRow(tasks_check,
                   QStringLiteral("Syncs tasks and checklists to the native Reminders app and desktop widget."),
                   QStringLiteral("mavernix-reminders"));

    svc_col->addWidget(makeDivider());

    // Contacts row
    contacts_check = new QCheckBox(QStringLiteral("Contacts — Contacts app & desktop widget"));
    connect(contacts_check, &QCheckBox::toggled, this,
            [this](bool on) { manager->setServiceToggle(QStringLiteral("contacts"), on); });
    makeServiceRow(contacts_check,
                   QStringLiteral("Syncs Google Contacts to the native Contacts app and desktop widget."),
                   QStringLiteral("mavernix-contacts"));

    svc_col->addWidget(makeDivider());

    // Mail (MailCraft) row — intentionally isolated in Secret Service keychain.
    auto* mail_row = new QHBoxLayout;
    mail_row->setSpacing(10);
    auto* mail_text_col = new QVBoxLayout;
    mail_text_col->setContentsMargins(0, 0, 0, 0);
    mail_text_col->setSpacing(2);
    auto* mail_title = new QLabel(QStringLiteral("Mail (MailCraft)"));
    QFont mt_font = mail_title->font();
    mt_font.setBold(true);
    mail_title->setFont(mt_font);
    mail_text_col->addWidget(mail_title);

    mail_status_label = new QLabel;
    mail_status_label->setWordWrap(true);
    mail_status_label->setFont(scaled_font(mail_status_label->font(), small_words_scale));
    mail_text_col->addWidget(mail_status_label);
    mail_row->addLayout(mail_text_col, 1);

    open_mail_btn = new QPushButton(QStringLiteral("Open MailCraft"));
    connect(open_mail_btn, &QPushButton::clicked, this, [this]() {
        if (!mailcraft_exec.isEmpty())
        {
            QProcess::startDetached(mailcraft_exec, {});
        }
    });
    mail_row->addWidget(open_mail_btn, 0, Qt::AlignVCenter);
    svc_col->addLayout(mail_row);

    svc_col->addWidget(makeDivider());

    // Photos note (no misleading checkbox)
    auto* photos_note = new QLabel(QStringLiteral(
        "<b>Google Photos:</b> Google removed third-party Photos library API access in 2025, so automatic "
        "library sync is not possible. Put favourite albums in <b>~/Google Drive/Photos</b> to show them in "
        "the Photos desktop widget."));
    photos_note->setWordWrap(true);
    photos_note->setFont(scaled_font(photos_note->font(), small_words_scale));
    svc_col->addWidget(photos_note);

    root->addWidget(services_card);

    // --- Wire manager signals ---
    connect(manager, &GoogleAccountManager::stateChanged, this, &AccountsPane::refreshUi);
    connect(manager, &GoogleAccountManager::signInProgressChanged, this, [this](bool inProgress, const QString& status) {
        if (inProgress && !status.isEmpty())
        {
            status_banner->setStyleSheet(QStringLiteral(
                "QLabel { background-color: rgba(10, 132, 255, 0.16); border: 1px solid rgba(10, 132, 255, 0.40);"
                " border-radius: 8px; }"));
            status_banner->setText(status);
            status_banner->setVisible(true);
        }
        else if (!inProgress && status.isEmpty())
        {
            status_banner->setVisible(false);
        }
        refreshUi();
    });
    connect(manager, &GoogleAccountManager::errorOccurred, this, [this](const QString& message) {
        status_banner->setStyleSheet(QStringLiteral(
            "QLabel { background-color: rgba(255, 69, 58, 0.16); border: 1px solid rgba(255, 69, 58, 0.45);"
            " border-radius: 8px; }"));
        status_banner->setText(message);
        status_banner->setVisible(true);
        refreshUi();
    });
    connect(manager, &GoogleAccountManager::quotaUpdated, this,
            [this](qint64 usedBytes, qint64 limitBytes, qint64 driveBytes) {
                if (limitBytes > 0)
                {
                    quota_label->setText(QStringLiteral("%1 of %2 used (Drive: %3)")
                                             .arg(GoogleAccountUtil::formatBytes(usedBytes),
                                                  GoogleAccountUtil::formatBytes(limitBytes),
                                                  GoogleAccountUtil::formatBytes(driveBytes)));
                    const int val = qBound(0, static_cast<int>((usedBytes * 1000LL) / limitBytes), 1000);
                    quota_bar->setValue(val);
                }
                else
                {
                    quota_label->setText(QStringLiteral("%1 used").arg(GoogleAccountUtil::formatBytes(usedBytes)));
                    quota_bar->setValue(0);
                }
            });
    connect(manager, &GoogleAccountManager::avatarLoaded, this, &AccountsPane::updateAvatar);
    connect(manager, &GoogleAccountManager::driveStatusChanged, this, [this](bool mounted, const QString& text) {
        drive_status_label->setText(text);
        open_drive_btn->setEnabled(mounted || QDir(manager->mountDir()).exists());
        remount_btn->setEnabled(manager->state().driveEnabled);
    });

    refreshUi();
    if (manager->isSignedIn())
    {
        manager->refreshProfileAndQuota();
    }
    manager->pollDriveStatus();
}

void AccountsPane::updateAvatar(const QPixmap& source)
{
    avatar_pixmap = source;
    avatar_label->setPixmap(makeRoundAvatar(avatar_pixmap, 56));
}

void AccountsPane::refreshUi()
{
    const auto& st = manager->state();
    const bool hasCreds = manager->hasClientCredentials();
    const bool signedIn = manager->isSignedIn();
    const bool busy = manager->isSignInInProgress();

    setup_tip->setVisible(!hasCreds && !signedIn);
    quota_card->setVisible(signedIn);

    if (signedIn)
    {
        name_label->setText(st.name.isEmpty() ? QStringLiteral("Google Account") : st.name);
        email_label->setText(st.email.isEmpty() ? QStringLiteral("Connected") : st.email);
        cred_badge->setText(SecretStore::isAvailable()
                                ? QStringLiteral("Credentials stored in System Keyring")
                                : QStringLiteral("Credentials stored privately (chmod 600)"));
        auth_btn->setText(busy ? QStringLiteral("Cancel") : QStringLiteral("Sign Out…"));
        auth_btn->setEnabled(true);
    }
    else
    {
        name_label->setText(QStringLiteral("Google Account"));
        email_label->setText(QStringLiteral("Sign in to sync Drive, Calendar, Tasks, and Contacts"));
        cred_badge->setText(hasCreds ? QStringLiteral("Client ID ready") : QStringLiteral("No Client JSON imported"));
        auth_btn->setText(busy ? QStringLiteral("Cancel") : QStringLiteral("Sign In with Google…"));
        auth_btn->setEnabled(hasCreds || busy);
    }

    import_btn->setEnabled(!busy);

    const QSignalBlocker b1(drive_check);
    const QSignalBlocker b2(calendar_check);
    const QSignalBlocker b3(tasks_check);
    const QSignalBlocker b4(contacts_check);

    drive_check->setEnabled(signedIn);
    drive_check->setChecked(st.driveEnabled);
    remount_btn->setEnabled(signedIn && st.driveEnabled);
    open_drive_btn->setEnabled(signedIn && QDir(manager->mountDir()).exists());

    calendar_check->setEnabled(signedIn);
    calendar_check->setChecked(st.calendarEnabled);
    tasks_check->setEnabled(signedIn);
    tasks_check->setChecked(st.tasksEnabled);
    contacts_check->setEnabled(signedIn);
    contacts_check->setChecked(st.contactsEnabled);

    const QString localWrapper = QDir::homePath() + QStringLiteral("/.local/bin/mailcraft");
    mailcraft_exec =
        QFileInfo::exists(localWrapper) ? localWrapper : QStandardPaths::findExecutable(QStringLiteral("mailcraft"));
    if (!mailcraft_exec.isEmpty())
    {
        open_mail_btn->setEnabled(true);
        const bool hasAccountsFile =
            QFileInfo::exists(QDir::homePath() + QStringLiteral("/.local/share/mailcraft/accounts.json"));
        mail_status_label->setText(
            hasAccountsFile
                ? QStringLiteral("Installed \u00B7 Account configured (isolated keychain auth)")
                : QStringLiteral("Installed \u00B7 Uses isolated keychain auth with your OAuth client"));
    }
    else
    {
        open_mail_btn->setEnabled(false);
        mail_status_label->setText(QStringLiteral(
            "Not installed \u2014 MailCraft can be added during Setup Assistant or under ~/.local/bin/mailcraft"));
    }
}

void AccountsPane::importClientJson()
{
    const QString startDir = QDir::homePath() + QStringLiteral("/Downloads");
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("Select Google Desktop OAuth Client JSON"),
        QDir(startDir).exists() ? startDir : QDir::homePath(), QStringLiteral("JSON files (*.json)"));
    if (path.isEmpty())
    {
        return;
    }

    QString err;
    if (!manager->importClientJsonFile(path, err))
    {
        status_banner->setStyleSheet(QStringLiteral(
            "QLabel { background-color: rgba(255, 69, 58, 0.16); border: 1px solid rgba(255, 69, 58, 0.45);"
            " border-radius: 8px; }"));
        status_banner->setText(err);
        status_banner->setVisible(true);
        return;
    }

    status_banner->setStyleSheet(QStringLiteral(
        "QLabel { background-color: rgba(48, 209, 88, 0.16); border: 1px solid rgba(48, 209, 88, 0.45);"
        " border-radius: 8px; }"));
    status_banner->setText(QStringLiteral("Imported Client ID into ~/.config/mavernix/google-oauth.json (mode 600)."));
    status_banner->setVisible(true);
    refreshUi();
}

void AccountsPane::handlePrimaryAuthClick()
{
    if (manager->isSignInInProgress())
    {
        manager->cancelSignIn();
        return;
    }

    if (manager->isSignedIn())
    {
        const auto answer = QMessageBox::question(
            this, QStringLiteral("Sign Out of Google"),
            QStringLiteral("Disconnect this Google account and unmount ~/Google Drive?\n\n"
                           "Your files in Google Drive and any cached local folders will not be deleted."),
            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
        if (answer == QMessageBox::Yes)
        {
            status_banner->setVisible(false);
            manager->signOut();
        }
        return;
    }

    status_banner->setVisible(false);
    manager->startSignIn();
}

void AccountsPane::openDriveFolder()
{
    const QString dir = manager->mountDir();
    QDir().mkpath(dir);
    QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
}
