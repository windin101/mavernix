#include "accounts-pane.hpp"

#include "choices.hpp"
#include "google-account.hpp"
#include "microsoft-account.hpp"
#include "pane-parts.hpp"
#include "secret-store.hpp"
#include "settings-controls.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLinearGradient>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStackedWidget>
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

QPixmap makeMicrosoftBadge(int size)
{
    const int dpr = 2;
    QPixmap pm(size * dpr, size * dpr);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);

    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0xf3, 0xf4, 0xf6));
    p.drawRoundedRect(QRectF(0, 0, size, size), size * 0.22, size * 0.22);

    const double pad = size * 0.22;
    const double gap = size * 0.06;
    const double tile = (size - 2.0 * pad - gap) / 2.0;

    p.setBrush(QColor(0xf2, 0x50, 0x22));
    p.drawRoundedRect(QRectF(pad, pad, tile, tile), 1.5, 1.5);
    p.setBrush(QColor(0x7f, 0xba, 0x00));
    p.drawRoundedRect(QRectF(pad + tile + gap, pad, tile, tile), 1.5, 1.5);
    p.setBrush(QColor(0x00, 0xa4, 0xef));
    p.drawRoundedRect(QRectF(pad, pad + tile + gap, tile, tile), 1.5, 1.5);
    p.setBrush(QColor(0xff, 0xb9, 0x00));
    p.drawRoundedRect(QRectF(pad + tile + gap, pad + tile + gap, tile, tile), 1.5, 1.5);
    p.end();
    return pm;
}

QPixmap makeRoundAvatar(const QPixmap& source, const QPixmap& fallback, int size)
{
    if (source.isNull())
    {
        return fallback;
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

void setBannerMessage(QLabel* banner, const QString& text, const QString& bgRgba, const QString& borderRgba)
{
    banner->setStyleSheet(
        QStringLiteral("QLabel { background-color: %1; border: 1px solid %2; border-radius: 8px; }")
            .arg(bgRgba, borderRgba));
    banner->setText(text);
    banner->setVisible(true);
}

QString friendlyDriveType(const QString& driveType)
{
    if (driveType.compare(QLatin1String("business"), Qt::CaseInsensitive) == 0)
    {
        return QStringLiteral("OneDrive for Business");
    }
    if (driveType.compare(QLatin1String("documentLibrary"), Qt::CaseInsensitive) == 0)
    {
        return QStringLiteral("SharePoint / OneDrive");
    }
    return QStringLiteral("OneDrive Personal");
}

} // namespace

AccountsPane::AccountsPane(Choices& choices, QWidget* parent) : QWidget(parent), choices(choices)
{
    setFixedWidth(intro_width_px);
    manager = new GoogleAccountManager(this);
    ms_manager = new MicrosoftAccountManager(this);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(14);

    // --- Provider Selector Card ---
    auto* selector_heading = new QLabel(QStringLiteral("Accounts"));
    QFont sel_font = selector_heading->font();
    sel_font.setBold(true);
    selector_heading->setFont(sel_font);
    root->addWidget(selector_heading);

    auto* selector_card = makeCard(this);
    auto* selector_col = new QVBoxLayout(selector_card);
    selector_col->setContentsMargins(8, 8, 8, 8);
    selector_col->setSpacing(4);

    auto makeProviderRow = [](QWidget* parent, const QPixmap& iconPm, const QString& title, QLabel*& iconOut,
                              QLabel*& subtitleOut, QLabel*& statusOut) {
        auto* btn = new QPushButton(parent);
        btn->setFlat(true);
        btn->setCheckable(true);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setMinimumHeight(52);
        auto* lay = new QHBoxLayout(btn);
        lay->setContentsMargins(10, 6, 12, 6);
        lay->setSpacing(12);

        iconOut = new QLabel(btn);
        iconOut->setFixedSize(32, 32);
        iconOut->setPixmap(iconPm);
        iconOut->setAttribute(Qt::WA_TransparentForMouseEvents);
        lay->addWidget(iconOut, 0, Qt::AlignVCenter);

        auto* textCol = new QVBoxLayout;
        textCol->setContentsMargins(0, 0, 0, 0);
        textCol->setSpacing(1);

        auto* titleLbl = new QLabel(title, btn);
        QFont tf = titleLbl->font();
        tf.setBold(true);
        titleLbl->setFont(tf);
        titleLbl->setAttribute(Qt::WA_TransparentForMouseEvents);
        textCol->addWidget(titleLbl);

        subtitleOut = new QLabel(QStringLiteral("Not signed in"), btn);
        subtitleOut->setTextFormat(Qt::PlainText);
        subtitleOut->setFont(scaled_font(subtitleOut->font(), small_words_scale));
        subtitleOut->setAttribute(Qt::WA_TransparentForMouseEvents);
        textCol->addWidget(subtitleOut);
        lay->addLayout(textCol, 1);

        statusOut = new QLabel(btn);
        statusOut->setFont(scaled_font(statusOut->font(), small_words_scale));
        statusOut->setContentsMargins(8, 2, 8, 2);
        statusOut->setAttribute(Qt::WA_TransparentForMouseEvents);
        lay->addWidget(statusOut, 0, Qt::AlignVCenter);
        return btn;
    };

    google_row_btn = makeProviderRow(selector_card, makeGoogleBadge(32), QStringLiteral("Google"), google_row_icon,
                                     google_row_subtitle, google_row_status);
    connect(google_row_btn, &QPushButton::clicked, this, [this]() { selectProvider(0); });
    selector_col->addWidget(google_row_btn);

    selector_col->addWidget(makeDivider());

    ms_row_btn = makeProviderRow(selector_card, makeMicrosoftBadge(32), QStringLiteral("Microsoft"), ms_row_icon,
                                 ms_row_subtitle, ms_row_status);
    connect(ms_row_btn, &QPushButton::clicked, this, [this]() { selectProvider(1); });
    selector_col->addWidget(ms_row_btn);

    root->addWidget(selector_card);

    provider_stack = new QStackedWidget(this);
    root->addWidget(provider_stack);

    // =========================================================================
    // Page 0: Google Account
    // =========================================================================
    auto* google_page = new QWidget(provider_stack);
    auto* g_root = new QVBoxLayout(google_page);
    g_root->setContentsMargins(0, 0, 0, 0);
    g_root->setSpacing(14);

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
    name_label->setTextFormat(Qt::PlainText);
    QFont name_font = SettingsUI::adjustedFont(name_label->font(), 2);
    name_font.setBold(true);
    name_label->setFont(name_font);
    info_col->addWidget(name_label);

    email_label = new QLabel(QStringLiteral("Sign in to sync Drive, Calendar, Tasks, and Contacts"));
    email_label->setTextFormat(Qt::PlainText);
    email_label->setWordWrap(true);
    email_label->setFont(scaled_font(email_label->font(), small_words_scale));
    info_col->addWidget(email_label);

    cred_badge = new QLabel;
    cred_badge->setFont(scaled_font(cred_badge->font(), small_words_scale));
    info_col->addWidget(cred_badge);
    acct_row->addLayout(info_col, 1);

    auto* btn_col = new QVBoxLayout;
    btn_col->setSpacing(6);

    auth_btn = new QPushButton(QStringLiteral("Sign In with Google\u2026"));
    auth_btn->setDefault(true);
    connect(auth_btn, &QPushButton::clicked, this, &AccountsPane::handleGooglePrimaryAuthClick);
    btn_col->addWidget(auth_btn);

    import_btn = new QPushButton(QStringLiteral("Import Client JSON\u2026"));
    connect(import_btn, &QPushButton::clicked, this, &AccountsPane::importGoogleClientJson);
    btn_col->addWidget(import_btn);

    acct_row->addLayout(btn_col, 0);
    g_root->addWidget(account_card);

    status_banner = new QLabel;
    status_banner->setTextFormat(Qt::PlainText);
    status_banner->setWordWrap(true);
    status_banner->setVisible(false);
    status_banner->setContentsMargins(10, 6, 10, 6);
    g_root->addWidget(status_banner);

    setup_tip = new QLabel(QStringLiteral(
        "To connect your Google account, download a Desktop OAuth Client JSON from Google Cloud Console "
        "(APIs & Services \u2192 Credentials, with Drive, Calendar, Tasks, and People APIs enabled and the consent "
        "screen published to Production) and click <b>Import Client JSON\u2026</b>."));
    setup_tip->setWordWrap(true);
    setup_tip->setFont(scaled_font(setup_tip->font(), small_words_scale));
    g_root->addWidget(setup_tip);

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

    quota_label = new QLabel(QStringLiteral("Checking\u2026"));
    quota_label->setFont(scaled_font(quota_label->font(), small_words_scale));
    quota_hdr->addWidget(quota_label);
    quota_col->addLayout(quota_hdr);

    quota_bar = new QProgressBar;
    quota_bar->setRange(0, 1000);
    quota_bar->setValue(0);
    quota_bar->setTextVisible(false);
    quota_bar->setFixedHeight(8);
    quota_col->addWidget(quota_bar);
    g_root->addWidget(quota_card);

    auto* services_heading = new QLabel(QStringLiteral("Apps Using Google Account"));
    QFont sh_font = services_heading->font();
    sh_font.setBold(true);
    services_heading->setFont(sh_font);
    g_root->addWidget(services_heading);

    auto* services_card = makeCard(this);
    auto* svc_col = new QVBoxLayout(services_card);
    svc_col->setContentsMargins(16, 14, 16, 14);
    svc_col->setSpacing(10);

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
    connect(open_drive_btn, &QPushButton::clicked, this, &AccountsPane::openGoogleDriveFolder);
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
        "Mounts your Drive via rclone VFS at ~/Google Drive, adds it to Finder and Dolphin sidebars, and syncs "
        "Notes in ~/Google Drive/Notes."));
    drive_note->setWordWrap(true);
    drive_note->setFont(scaled_font(drive_note->font(), small_words_scale));
    drive_note->setContentsMargins(24, 0, 0, 2);
    svc_col->addWidget(drive_note);

    svc_col->addWidget(makeDivider());

    auto makeServiceRow = [](QVBoxLayout* parentLay, QCheckBox* box, const QString& noteText,
                             const QString& execName) {
        auto* row = new QHBoxLayout;
        row->setSpacing(10);
        row->addWidget(with_note(box, noteText), 1);
        auto* openBtn = new QPushButton(QStringLiteral("Open"));
        QObject::connect(openBtn, &QPushButton::clicked, box,
                         [execName]() { QProcess::startDetached(execName, {}); });
        row->addWidget(openBtn, 0, Qt::AlignTop);
        parentLay->addLayout(row);
    };

    calendar_check = new QCheckBox(QStringLiteral("Calendar \u2014 Calendar app, desktop widget & menu bar"));
    connect(calendar_check, &QCheckBox::toggled, this,
            [this](bool on) { manager->setServiceToggle(QStringLiteral("calendar"), on); });
    makeServiceRow(svc_col, calendar_check,
                   QStringLiteral("Syncs events to the native Calendar app, desktop widget, and menu bar clock."),
                   QStringLiteral("mavernix-calendar"));

    svc_col->addWidget(makeDivider());

    tasks_check = new QCheckBox(QStringLiteral("Reminders & Tasks \u2014 Reminders app & desktop widget"));
    connect(tasks_check, &QCheckBox::toggled, this,
            [this](bool on) { manager->setServiceToggle(QStringLiteral("tasks"), on); });
    makeServiceRow(svc_col, tasks_check,
                   QStringLiteral("Syncs tasks and checklists to the native Reminders app and desktop widget."),
                   QStringLiteral("mavernix-reminders"));

    svc_col->addWidget(makeDivider());

    contacts_check = new QCheckBox(QStringLiteral("Contacts \u2014 Contacts app & desktop widget"));
    connect(contacts_check, &QCheckBox::toggled, this,
            [this](bool on) { manager->setServiceToggle(QStringLiteral("contacts"), on); });
    makeServiceRow(svc_col, contacts_check,
                   QStringLiteral("Syncs Google Contacts to the native Contacts app and desktop widget."),
                   QStringLiteral("mavernix-contacts"));

    svc_col->addWidget(makeDivider());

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

    auto* photos_note = new QLabel(QStringLiteral(
        "<b>Google Photos:</b> Google removed third-party Photos library API access in 2025, so automatic "
        "library sync is not possible. Put favourite albums in <b>~/Google Drive/Photos</b> to show them in "
        "the Photos desktop widget."));
    photos_note->setWordWrap(true);
    photos_note->setFont(scaled_font(photos_note->font(), small_words_scale));
    svc_col->addWidget(photos_note);

    g_root->addWidget(services_card);
    g_root->addStretch();
    provider_stack->addWidget(google_page);

    // =========================================================================
    // Page 1: Microsoft Account
    // =========================================================================
    auto* ms_page = new QWidget(provider_stack);
    auto* m_root = new QVBoxLayout(ms_page);
    m_root->setContentsMargins(0, 0, 0, 0);
    m_root->setSpacing(14);

    auto* ms_account_card = makeCard(this);
    auto* ms_acct_row = new QHBoxLayout(ms_account_card);
    ms_acct_row->setContentsMargins(16, 16, 16, 16);
    ms_acct_row->setSpacing(14);

    ms_avatar_label = new QLabel;
    ms_avatar_label->setFixedSize(56, 56);
    ms_avatar_label->setPixmap(makeMicrosoftBadge(56));
    ms_acct_row->addWidget(ms_avatar_label, 0, Qt::AlignVCenter);

    auto* ms_info_col = new QVBoxLayout;
    ms_info_col->setSpacing(2);

    ms_name_label = new QLabel(QStringLiteral("Microsoft Account"));
    ms_name_label->setTextFormat(Qt::PlainText);
    QFont ms_name_font = SettingsUI::adjustedFont(ms_name_label->font(), 2);
    ms_name_font.setBold(true);
    ms_name_label->setFont(ms_name_font);
    ms_info_col->addWidget(ms_name_label);

    ms_email_label = new QLabel(QStringLiteral("Sign in to sync OneDrive, Calendar, Reminders, and Contacts"));
    ms_email_label->setTextFormat(Qt::PlainText);
    ms_email_label->setWordWrap(true);
    ms_email_label->setFont(scaled_font(ms_email_label->font(), small_words_scale));
    ms_info_col->addWidget(ms_email_label);

    ms_cred_badge = new QLabel;
    ms_cred_badge->setFont(scaled_font(ms_cred_badge->font(), small_words_scale));
    ms_info_col->addWidget(ms_cred_badge);
    ms_acct_row->addLayout(ms_info_col, 1);

    auto* ms_btn_col = new QVBoxLayout;
    ms_btn_col->setSpacing(6);

    ms_auth_btn = new QPushButton(QStringLiteral("Sign In with Microsoft\u2026"));
    connect(ms_auth_btn, &QPushButton::clicked, this, &AccountsPane::handleMicrosoftPrimaryAuthClick);
    ms_btn_col->addWidget(ms_auth_btn);

    ms_config_btn = new QPushButton(QStringLiteral("Configure App ID\u2026"));
    connect(ms_config_btn, &QPushButton::clicked, this, [this]() {
        ms_config_expanded = !ms_config_expanded;
        if (ms_config_expanded)
        {
            syncMicrosoftConfigFieldsFromState();
        }
        refreshMicrosoftUi();
    });
    ms_btn_col->addWidget(ms_config_btn);

    ms_acct_row->addLayout(ms_btn_col, 0);
    m_root->addWidget(ms_account_card);

    ms_status_banner = new QLabel;
    ms_status_banner->setTextFormat(Qt::PlainText);
    ms_status_banner->setWordWrap(true);
    ms_status_banner->setVisible(false);
    ms_status_banner->setContentsMargins(10, 6, 10, 6);
    m_root->addWidget(ms_status_banner);

    // App Registration Card
    ms_config_card = makeCard(this);
    auto* cfg_col = new QVBoxLayout(ms_config_card);
    cfg_col->setContentsMargins(16, 14, 16, 14);
    cfg_col->setSpacing(10);

    auto* cfg_title = new QLabel(QStringLiteral("Microsoft Entra App Registration"));
    QFont ct_font = cfg_title->font();
    ct_font.setBold(true);
    cfg_title->setFont(ct_font);
    cfg_col->addWidget(cfg_title);

    auto* cfg_form = new QFormLayout;
    cfg_form->setSpacing(8);
    cfg_form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);

    ms_client_id_edit = new QLineEdit;
    ms_client_id_edit->setPlaceholderText(QStringLiteral("00000000-0000-0000-0000-000000000000"));
    cfg_form->addRow(QStringLiteral("Application (Client) ID:"), ms_client_id_edit);

    ms_tenant_combo = new QComboBox;
    ms_tenant_combo->addItem(QStringLiteral("Personal & Work/School (common)"), QStringLiteral("common"));
    ms_tenant_combo->addItem(QStringLiteral("Personal Microsoft accounts only (consumers)"),
                             QStringLiteral("consumers"));
    ms_tenant_combo->addItem(QStringLiteral("Work or School accounts only (organizations)"),
                             QStringLiteral("organizations"));
    ms_tenant_combo->addItem(QStringLiteral("Custom Tenant ID or Domain\u2026"), QStringLiteral("custom"));
    connect(ms_tenant_combo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
        const bool isCustom = ms_tenant_combo->currentData().toString() == QLatin1String("custom");
        ms_custom_tenant_edit->setVisible(isCustom);
    });
    cfg_form->addRow(QStringLiteral("Account Type:"), ms_tenant_combo);

    ms_custom_tenant_edit = new QLineEdit;
    ms_custom_tenant_edit->setPlaceholderText(QStringLiteral("contoso.onmicrosoft.com or Tenant UUID"));
    ms_custom_tenant_edit->setVisible(false);
    cfg_form->addRow(QStringLiteral("Tenant ID / Domain:"), ms_custom_tenant_edit);
    cfg_col->addLayout(cfg_form);

    auto* save_row = new QHBoxLayout;
    save_row->addStretch();
    ms_save_config_btn = new QPushButton(QStringLiteral("Save"));
    connect(ms_save_config_btn, &QPushButton::clicked, this, &AccountsPane::saveMicrosoftAppConfig);
    save_row->addWidget(ms_save_config_btn);
    cfg_col->addLayout(save_row);

    auto* ms_setup_tip = new QLabel(QStringLiteral(
        "Register a free app in Microsoft Entra / Azure Portal (App registrations \u2192 New registration \u2192 "
        "Supported account types: Any organizational directory and personal Microsoft accounts \u2192 Redirect URI "
        "platform: Mobile and desktop applications, URI: <b>http://localhost</b>). No client secret is required. "
        "Note: some corporate Microsoft 365 tenants require admin approval for third-party Graph apps."));
    ms_setup_tip->setWordWrap(true);
    ms_setup_tip->setFont(scaled_font(ms_setup_tip->font(), small_words_scale));
    cfg_col->addWidget(ms_setup_tip);
    m_root->addWidget(ms_config_card);

    // OneDrive Storage Quota Card
    ms_quota_card = makeCard(this);
    auto* ms_quota_col = new QVBoxLayout(ms_quota_card);
    ms_quota_col->setContentsMargins(16, 12, 16, 12);
    ms_quota_col->setSpacing(6);

    auto* ms_quota_hdr = new QHBoxLayout;
    ms_quota_title = new QLabel(QStringLiteral("OneDrive Storage"));
    QFont mqt_font = ms_quota_title->font();
    mqt_font.setBold(true);
    ms_quota_title->setFont(mqt_font);
    ms_quota_hdr->addWidget(ms_quota_title);
    ms_quota_hdr->addStretch();

    ms_quota_label = new QLabel(QStringLiteral("Checking\u2026"));
    ms_quota_label->setFont(scaled_font(ms_quota_label->font(), small_words_scale));
    ms_quota_hdr->addWidget(ms_quota_label);
    ms_quota_col->addLayout(ms_quota_hdr);

    ms_quota_bar = new QProgressBar;
    ms_quota_bar->setRange(0, 1000);
    ms_quota_bar->setValue(0);
    ms_quota_bar->setTextVisible(false);
    ms_quota_bar->setFixedHeight(8);
    ms_quota_col->addWidget(ms_quota_bar);
    m_root->addWidget(ms_quota_card);

    // Microsoft Services Card
    auto* ms_services_heading = new QLabel(QStringLiteral("Apps Using Microsoft Account"));
    QFont msh_font = ms_services_heading->font();
    msh_font.setBold(true);
    ms_services_heading->setFont(msh_font);
    m_root->addWidget(ms_services_heading);

    auto* ms_services_card = makeCard(this);
    auto* ms_svc_col = new QVBoxLayout(ms_services_card);
    ms_svc_col->setContentsMargins(16, 14, 16, 14);
    ms_svc_col->setSpacing(10);

    auto* od_row = new QHBoxLayout;
    od_row->setSpacing(10);
    ms_onedrive_check = new QCheckBox(QStringLiteral("OneDrive"));
    QFont odc_font = ms_onedrive_check->font();
    odc_font.setBold(true);
    ms_onedrive_check->setFont(odc_font);
    connect(ms_onedrive_check, &QCheckBox::toggled, this,
            [this](bool on) { ms_manager->setOneDriveEnabled(on); });
    od_row->addWidget(ms_onedrive_check);

    ms_onedrive_status_label = new QLabel(QStringLiteral("Off"));
    ms_onedrive_status_label->setFont(scaled_font(ms_onedrive_status_label->font(), small_words_scale));
    od_row->addWidget(ms_onedrive_status_label, 1);

    ms_open_onedrive_btn = new QPushButton(QStringLiteral("Open Folder"));
    connect(ms_open_onedrive_btn, &QPushButton::clicked, this, &AccountsPane::openOneDriveFolder);
    od_row->addWidget(ms_open_onedrive_btn);

    auto* ms_open_notes_btn = new QPushButton(QStringLiteral("Open Notes"));
    connect(ms_open_notes_btn, &QPushButton::clicked, this,
            []() { QProcess::startDetached(QStringLiteral("mavernix-notes"), {}); });
    od_row->addWidget(ms_open_notes_btn);

    ms_remount_btn = new QPushButton(QStringLiteral("Remount"));
    connect(ms_remount_btn, &QPushButton::clicked, this, [this]() { ms_manager->remountOneDrive(); });
    od_row->addWidget(ms_remount_btn);
    ms_svc_col->addLayout(od_row);

    auto* od_note = new QLabel(QStringLiteral(
        "Mounts your OneDrive via rclone VFS at ~/OneDrive, adds it to Finder and Dolphin sidebars, and syncs "
        "Notes in ~/OneDrive/Notes."));
    od_note->setWordWrap(true);
    od_note->setFont(scaled_font(od_note->font(), small_words_scale));
    od_note->setContentsMargins(24, 0, 0, 2);
    ms_svc_col->addWidget(od_note);

    ms_svc_col->addWidget(makeDivider());

    ms_calendar_check = new QCheckBox(QStringLiteral("Calendar \u2014 Calendar app, desktop widget & menu bar"));
    connect(ms_calendar_check, &QCheckBox::toggled, this,
            [this](bool on) { ms_manager->setServiceToggle(QStringLiteral("calendar"), on); });
    makeServiceRow(ms_svc_col, ms_calendar_check,
                   QStringLiteral("Syncs Outlook / Microsoft 365 calendars to Calendar, desktop widget, and menu bar clock."),
                   QStringLiteral("mavernix-calendar"));

    ms_svc_col->addWidget(makeDivider());

    ms_tasks_check = new QCheckBox(QStringLiteral("Reminders \u2014 Reminders app & desktop widget"));
    connect(ms_tasks_check, &QCheckBox::toggled, this,
            [this](bool on) { ms_manager->setServiceToggle(QStringLiteral("tasks"), on); });
    makeServiceRow(ms_svc_col, ms_tasks_check,
                   QStringLiteral("Syncs Microsoft To Do lists and checklist subtasks to Reminders and desktop widget."),
                   QStringLiteral("mavernix-reminders"));

    ms_svc_col->addWidget(makeDivider());

    ms_contacts_check = new QCheckBox(QStringLiteral("Contacts \u2014 Contacts app & desktop widget"));
    connect(ms_contacts_check, &QCheckBox::toggled, this,
            [this](bool on) { ms_manager->setServiceToggle(QStringLiteral("contacts"), on); });
    makeServiceRow(ms_svc_col, ms_contacts_check,
                   QStringLiteral("Syncs Outlook / Microsoft 365 contacts, folders, and photos to Contacts and desktop widget."),
                   QStringLiteral("mavernix-contacts"));

    m_root->addWidget(ms_services_card);
    m_root->addStretch();
    provider_stack->addWidget(ms_page);

    // --- Wire Google manager signals ---
    connect(manager, &GoogleAccountManager::stateChanged, this, &AccountsPane::refreshUi);
    connect(manager, &GoogleAccountManager::signInProgressChanged, this,
            [this](bool inProgress, const QString& status) {
                if (inProgress && !status.isEmpty())
                {
                    setBannerMessage(status_banner, status, QStringLiteral("rgba(10, 132, 255, 0.16)"),
                                     QStringLiteral("rgba(10, 132, 255, 0.40)"));
                }
                else if (!inProgress && status.isEmpty())
                {
                    status_banner->setVisible(false);
                }
                refreshUi();
            });
    connect(manager, &GoogleAccountManager::errorOccurred, this, [this](const QString& message) {
        setBannerMessage(status_banner, message, QStringLiteral("rgba(255, 69, 58, 0.16)"),
                         QStringLiteral("rgba(255, 69, 58, 0.45)"));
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
    connect(manager, &GoogleAccountManager::avatarLoaded, this, &AccountsPane::updateGoogleAvatar);
    connect(manager, &GoogleAccountManager::driveStatusChanged, this, [this](bool mounted, const QString& text) {
        drive_status_label->setText(text);
        open_drive_btn->setEnabled(mounted || QDir(manager->mountDir()).exists());
        remount_btn->setEnabled(manager->state().driveEnabled);
    });

    // --- Wire Microsoft manager signals ---
    connect(ms_manager, &MicrosoftAccountManager::stateChanged, this, &AccountsPane::refreshUi);
    connect(ms_manager, &MicrosoftAccountManager::signInProgressChanged, this,
            [this](bool inProgress, const QString& status) {
                if (inProgress && !status.isEmpty())
                {
                    setBannerMessage(ms_status_banner, status, QStringLiteral("rgba(10, 132, 255, 0.16)"),
                                     QStringLiteral("rgba(10, 132, 255, 0.40)"));
                }
                else if (!inProgress && status.isEmpty())
                {
                    ms_status_banner->setVisible(false);
                }
                refreshUi();
            });
    connect(ms_manager, &MicrosoftAccountManager::errorOccurred, this, [this](const QString& message) {
        setBannerMessage(ms_status_banner, message, QStringLiteral("rgba(255, 69, 58, 0.16)"),
                         QStringLiteral("rgba(255, 69, 58, 0.45)"));
        refreshUi();
    });
    connect(ms_manager, &MicrosoftAccountManager::quotaUpdated, this,
            [this](qint64 usedBytes, qint64 totalBytes, const QString& driveType) {
                ms_quota_title->setText(friendlyDriveType(driveType));
                if (totalBytes > 0)
                {
                    ms_quota_label->setText(QStringLiteral("%1 of %2 used")
                                                .arg(MicrosoftAccountUtil::formatBytes(usedBytes),
                                                     MicrosoftAccountUtil::formatBytes(totalBytes)));
                    const int val = qBound(0, static_cast<int>((usedBytes * 1000LL) / totalBytes), 1000);
                    ms_quota_bar->setValue(val);
                }
                else
                {
                    ms_quota_label->setText(
                        QStringLiteral("%1 used").arg(MicrosoftAccountUtil::formatBytes(usedBytes)));
                    ms_quota_bar->setValue(0);
                }
            });
    connect(ms_manager, &MicrosoftAccountManager::avatarLoaded, this, &AccountsPane::updateMicrosoftAvatar);
    connect(ms_manager, &MicrosoftAccountManager::driveStatusChanged, this,
            [this](bool mounted, const QString& text) {
                ms_onedrive_status_label->setText(text);
                ms_open_onedrive_btn->setEnabled(mounted || QDir(ms_manager->mountDir()).exists());
                ms_remount_btn->setEnabled(ms_manager->state().oneDriveEnabled);
            });

    syncMicrosoftConfigFieldsFromState();
    selectProvider(0);
    refreshUi();

    if (manager->isSignedIn())
    {
        manager->refreshProfileAndQuota();
    }
    manager->pollDriveStatus();

    if (ms_manager->isSignedIn())
    {
        ms_manager->refreshProfileAndQuota();
    }
    ms_manager->pollDriveStatus();
}

void AccountsPane::selectProvider(int index)
{
    selected_provider = qBound(0, index, 1);
    provider_stack->setCurrentIndex(selected_provider);
    refreshAccountSelector();
}

void AccountsPane::updateGoogleAvatar(const QPixmap& source)
{
    google_avatar_pixmap = source;
    avatar_label->setPixmap(makeRoundAvatar(google_avatar_pixmap, makeGoogleBadge(56), 56));
    google_row_icon->setPixmap(makeRoundAvatar(google_avatar_pixmap, makeGoogleBadge(32), 32));
}

void AccountsPane::updateMicrosoftAvatar(const QPixmap& source)
{
    ms_avatar_pixmap = source;
    ms_avatar_label->setPixmap(makeRoundAvatar(ms_avatar_pixmap, makeMicrosoftBadge(56), 56));
    ms_row_icon->setPixmap(makeRoundAvatar(ms_avatar_pixmap, makeMicrosoftBadge(32), 32));
}

void AccountsPane::syncMicrosoftConfigFieldsFromState()
{
    const auto& st = ms_manager->state();
    ms_client_id_edit->setText(st.creds.clientId);

    const QSignalBlocker b(ms_tenant_combo);
    const int idx = ms_tenant_combo->findData(st.creds.tenant);
    if (idx >= 0)
    {
        ms_tenant_combo->setCurrentIndex(idx);
        ms_custom_tenant_edit->setVisible(false);
        ms_custom_tenant_edit->clear();
    }
    else
    {
        const int customIdx = ms_tenant_combo->findData(QStringLiteral("custom"));
        ms_tenant_combo->setCurrentIndex(customIdx);
        ms_custom_tenant_edit->setText(st.creds.tenant);
        ms_custom_tenant_edit->setVisible(true);
    }
}

void AccountsPane::refreshAccountSelector()
{
    const QPalette pal = palette();
    const QColor hl = pal.color(QPalette::Highlight);
    const QString activeBg = QStringLiteral("rgba(%1, %2, %3, 0.16)").arg(hl.red()).arg(hl.green()).arg(hl.blue());
    const QString activeBorder = QStringLiteral("rgba(%1, %2, %3, 0.45)").arg(hl.red()).arg(hl.green()).arg(hl.blue());

    auto styleRow = [&](QPushButton* btn, bool selected) {
        btn->setChecked(selected);
        if (selected)
        {
            btn->setStyleSheet(
                QStringLiteral("QPushButton { background-color: %1; border: 1px solid %2; border-radius: 8px; "
                               "text-align: left; }")
                    .arg(activeBg, activeBorder));
        }
        else
        {
            btn->setStyleSheet(
                QStringLiteral("QPushButton { background-color: transparent; border: 1px solid transparent; "
                               "border-radius: 8px; text-align: left; } "
                               "QPushButton:hover { background-color: rgba(128, 128, 128, 0.10); }"));
        }
    };

    auto setPill = [](QLabel* pill, bool connected, bool ready) {
        if (connected)
        {
            pill->setText(QStringLiteral("Connected"));
            pill->setStyleSheet(
                QStringLiteral("QLabel { background-color: rgba(48, 209, 88, 0.18); "
                               "border: 1px solid rgba(48, 209, 88, 0.42); border-radius: 9px; }"));
        }
        else if (ready)
        {
            pill->setText(QStringLiteral("Ready"));
            pill->setStyleSheet(
                QStringLiteral("QLabel { background-color: rgba(10, 132, 255, 0.16); "
                               "border: 1px solid rgba(10, 132, 255, 0.36); border-radius: 9px; }"));
        }
        else
        {
            pill->setText(QStringLiteral("Not configured"));
            pill->setStyleSheet(
                QStringLiteral("QLabel { background-color: rgba(128, 128, 128, 0.14); "
                               "border: 1px solid rgba(128, 128, 128, 0.28); border-radius: 9px; }"));
        }
    };

    const auto& gst = manager->state();
    google_row_subtitle->setText(manager->isSignedIn()
                                     ? (gst.email.isEmpty() ? QStringLiteral("Connected") : gst.email)
                                     : QStringLiteral("Not signed in"));
    setPill(google_row_status, manager->isSignedIn(), manager->hasClientCredentials());
    styleRow(google_row_btn, selected_provider == 0);

    const auto& mst = ms_manager->state();
    ms_row_subtitle->setText(ms_manager->isSignedIn()
                                 ? (mst.email.isEmpty() ? QStringLiteral("Connected") : mst.email)
                                 : QStringLiteral("Not signed in"));
    setPill(ms_row_status, ms_manager->isSignedIn(), ms_manager->hasClientCredentials());
    styleRow(ms_row_btn, selected_provider == 1);
}

void AccountsPane::refreshUi()
{
    refreshAccountSelector();
    refreshGoogleUi();
    refreshMicrosoftUi();
}

void AccountsPane::refreshGoogleUi()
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
        auth_btn->setText(busy ? QStringLiteral("Cancel") : QStringLiteral("Sign Out\u2026"));
        auth_btn->setEnabled(true);
    }
    else
    {
        name_label->setText(QStringLiteral("Google Account"));
        email_label->setText(QStringLiteral("Sign in to sync Drive, Calendar, Tasks, and Contacts"));
        cred_badge->setText(hasCreds ? QStringLiteral("Client ID ready") : QStringLiteral("No Client JSON imported"));
        auth_btn->setText(busy ? QStringLiteral("Cancel") : QStringLiteral("Sign In with Google\u2026"));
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

void AccountsPane::refreshMicrosoftUi()
{
    const auto& st = ms_manager->state();
    const bool hasCreds = ms_manager->hasClientCredentials();
    const bool signedIn = ms_manager->isSignedIn();
    const bool busy = ms_manager->isSignInInProgress();

    ms_config_card->setVisible(ms_config_expanded || (!hasCreds && !signedIn));
    ms_quota_card->setVisible(signedIn);

    if (signedIn)
    {
        ms_name_label->setText(st.name.isEmpty() ? QStringLiteral("Microsoft Account") : st.name);
        ms_email_label->setText(st.email.isEmpty() ? QStringLiteral("Connected") : st.email);
        ms_cred_badge->setText(SecretStore::isAvailable()
                                   ? QStringLiteral("Credentials stored in System Keyring")
                                   : QStringLiteral("Credentials stored privately (chmod 600)"));
        ms_auth_btn->setText(busy ? QStringLiteral("Cancel") : QStringLiteral("Sign Out\u2026"));
        ms_auth_btn->setEnabled(true);
    }
    else
    {
        ms_name_label->setText(QStringLiteral("Microsoft Account"));
        ms_email_label->setText(QStringLiteral("Sign in to sync OneDrive, Calendar, Reminders, and Contacts"));
        ms_cred_badge->setText(
            hasCreds ? QStringLiteral("App ID ready (%1)").arg(st.creds.tenant) : QStringLiteral("No App ID configured"));
        ms_auth_btn->setText(busy ? QStringLiteral("Cancel") : QStringLiteral("Sign In with Microsoft\u2026"));
        ms_auth_btn->setEnabled(hasCreds || busy);
    }

    ms_config_btn->setEnabled(!busy);
    ms_save_config_btn->setEnabled(!busy);

    const QSignalBlocker b1(ms_onedrive_check);
    const QSignalBlocker b2(ms_calendar_check);
    const QSignalBlocker b3(ms_tasks_check);
    const QSignalBlocker b4(ms_contacts_check);

    ms_onedrive_check->setEnabled(signedIn);
    ms_onedrive_check->setChecked(st.oneDriveEnabled);
    ms_remount_btn->setEnabled(signedIn && st.oneDriveEnabled);
    ms_open_onedrive_btn->setEnabled(signedIn && QDir(ms_manager->mountDir()).exists());

    ms_calendar_check->setEnabled(signedIn);
    ms_calendar_check->setChecked(st.calendarEnabled);
    ms_tasks_check->setEnabled(signedIn);
    ms_tasks_check->setChecked(st.tasksEnabled);
    ms_contacts_check->setEnabled(signedIn);
    ms_contacts_check->setChecked(st.contactsEnabled);
}

void AccountsPane::importGoogleClientJson()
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
        setBannerMessage(status_banner, err, QStringLiteral("rgba(255, 69, 58, 0.16)"),
                         QStringLiteral("rgba(255, 69, 58, 0.45)"));
        return;
    }

    setBannerMessage(status_banner,
                     QStringLiteral("Imported Client ID into ~/.config/mavernix/google-oauth.json (mode 600)."),
                     QStringLiteral("rgba(48, 209, 88, 0.16)"), QStringLiteral("rgba(48, 209, 88, 0.45)"));
    refreshUi();
}

void AccountsPane::handleGooglePrimaryAuthClick()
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

void AccountsPane::saveMicrosoftAppConfig()
{
    const QString cid = ms_client_id_edit->text().trimmed();
    QString tenant = ms_tenant_combo->currentData().toString();
    if (tenant == QLatin1String("custom"))
    {
        tenant = ms_custom_tenant_edit->text().trimmed();
    }

    QString err;
    if (!ms_manager->configureApp(cid, tenant, err))
    {
        setBannerMessage(ms_status_banner, err, QStringLiteral("rgba(255, 69, 58, 0.16)"),
                         QStringLiteral("rgba(255, 69, 58, 0.45)"));
        return;
    }

    ms_config_expanded = false;
    setBannerMessage(ms_status_banner,
                     QStringLiteral("Saved Microsoft App ID into ~/.config/mavernix/microsoft-oauth.json (mode 600)."),
                     QStringLiteral("rgba(48, 209, 88, 0.16)"), QStringLiteral("rgba(48, 209, 88, 0.45)"));
    refreshUi();
}

void AccountsPane::handleMicrosoftPrimaryAuthClick()
{
    if (ms_manager->isSignInInProgress())
    {
        ms_manager->cancelSignIn();
        return;
    }

    if (ms_manager->isSignedIn())
    {
        const auto answer = QMessageBox::question(
            this, QStringLiteral("Sign Out of Microsoft"),
            QStringLiteral("Disconnect this Microsoft account and unmount ~/OneDrive?\n\n"
                           "Your files in OneDrive and any cached local folders will not be deleted."),
            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
        if (answer == QMessageBox::Yes)
        {
            ms_status_banner->setVisible(false);
            ms_manager->signOut();
        }
        return;
    }

    ms_status_banner->setVisible(false);
    ms_manager->startSignIn();
}

void AccountsPane::openGoogleDriveFolder()
{
    const QString dir = manager->mountDir();
    QDir().mkpath(dir);
    QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
}

void AccountsPane::openOneDriveFolder()
{
    const QString dir = ms_manager->mountDir();
    QDir().mkpath(dir);
    QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
}
