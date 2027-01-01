#include "users-pane.hpp"

#include <QApplication>
#include <QBuffer>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
#include <QImage>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTimer>
#include <QVBoxLayout>

#include "avatar-picker.hpp"
#include "choices.hpp"
#include "pane-parts.hpp"
#include "settings-controls.hpp"

#include <cerrno>
#include <fcntl.h>
#include <random>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

namespace
{

void wipeQString(QString& s)
{
    if (!s.isEmpty())
    {
        explicit_bzero(s.data(), static_cast<size_t>(s.size()) * sizeof(QChar));
        s.clear();
    }
}

bool writeAvatarAtomicNoFollow(const QString& targetPath, const QImage& img, QString* outError)
{
    const QByteArray encoded = QFile::encodeName(targetPath);
    struct stat st{};
    if (::lstat(encoded.constData(), &st) == 0 && S_ISLNK(st.st_mode))
    {
        if (outError) *outError = QStringLiteral("Refusing to overwrite symlinked ~/.face file.");
        return false;
    }

    QByteArray pngBytes;
    QBuffer buf(&pngBytes);
    if (!buf.open(QIODevice::WriteOnly) || !img.save(&buf, "PNG") || pngBytes.isEmpty())
    {
        if (outError) *outError = QStringLiteral("Failed to encode PNG image.");
        return false;
    }

    std::random_device rd;
    QByteArray tmpEnc;
    int fd = -1;
    for (int attempt = 0; attempt < 8; ++attempt)
    {
        const quint64 r = (static_cast<quint64>(rd()) << 32) ^ static_cast<quint64>(rd());
        tmpEnc = encoded + QByteArray(".tmp.") + QByteArray::number(static_cast<qlonglong>(::getpid())) +
                 '.' + QByteArray::number(r, 16);
        fd = ::open(tmpEnc.constData(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0644);
        if (fd >= 0) break;
        if (errno != EEXIST)
        {
            if (outError) *outError = QStringLiteral("Failed to create temporary avatar file.");
            return false;
        }
    }
    if (fd < 0)
    {
        if (outError) *outError = QStringLiteral("Failed to allocate unique temporary avatar file.");
        return false;
    }

    qsizetype written = 0;
    bool ok = true;
    while (written < pngBytes.size())
    {
        const ssize_t n = ::write(fd, pngBytes.constData() + written,
            static_cast<size_t>(pngBytes.size() - written));
        if (n > 0)
        {
            written += n;
            continue;
        }
        if (n < 0 && errno == EINTR) continue;
        ok = false;
        break;
    }
    if (ok && ::fsync(fd) != 0) ok = false;
    if (::close(fd) != 0) ok = false;
    if (!ok)
    {
        ::unlink(tmpEnc.constData());
        if (outError) *outError = QStringLiteral("Failed to write temporary avatar file.");
        return false;
    }
    if (::rename(tmpEnc.constData(), encoded.constData()) != 0)
    {
        ::unlink(tmpEnc.constData());
        if (outError) *outError = QStringLiteral("Failed to replace ~/.face atomically.");
        return false;
    }
    return true;
}

void clearLayout(QLayout* layout)
{
    if (!layout)
    {
        return;
    }
    while (QLayoutItem* item = layout->takeAt(0))
    {
        if (QWidget* w = item->widget())
        {
            w->hide();
            w->setParent(nullptr);
            w->deleteLater();
            delete item;
        }
        else if (QLayout* sub = item->layout())
        {
            clearLayout(sub);
            delete sub; // QLayout inherits QLayoutItem (sub == item)
        }
        else
        {
            delete item;
        }
    }
}

QPixmap roundAvatarPixmap(const QPixmap& source, int size)
{
    const int dpr = 2;
    QPixmap out(size * dpr, size * dpr);
    out.setDevicePixelRatio(dpr);
    out.fill(Qt::transparent);

    QPainter painter(&out);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    QPainterPath clip;
    clip.addEllipse(0, 0, size, size);
    painter.setClipPath(clip);

    const QPixmap scaled = source.scaled(size * dpr, size * dpr, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
    const int sx = (scaled.width() - size * dpr) / 2;
    const int sy = (scaled.height() - size * dpr) / 2;
    painter.drawPixmap(QRect(0, 0, size, size), scaled, QRect(sx, sy, size * dpr, size * dpr));

    painter.setClipping(false);
    painter.setPen(QPen(QColor(0, 0, 0, 38), 1.0));
    painter.setBrush(Qt::NoBrush);
    painter.drawEllipse(QRectF(0.5, 0.5, size - 1.0, size - 1.0));
    painter.end();
    return out;
}

QString suggestUsernameFromFullName(const QString& fullName)
{
    QString out;
    for (const QChar ch : fullName.toLower())
    {
        if ((ch >= QLatin1Char('a') && ch <= QLatin1Char('z')) ||
            (ch >= QLatin1Char('0') && ch <= QLatin1Char('9')))
        {
            out.append(ch);
        }
        if (out.size() >= 20)
        {
            break;
        }
    }
    return out;
}

QString formatHowdyTimestamp(qint64 epoch)
{
    if (epoch <= 0)
    {
        return QStringLiteral("Unknown date");
    }
    return QDateTime::fromSecsSinceEpoch(epoch).toString(QStringLiteral("MMM d, yyyy"));
}

// Run Howdy unbuffered across pkexec (pkexec scrubs PYTHONUNBUFFERED from env).
QStringList buildHowdyPkexecArgs(const QStringList& howdyArgs)
{
    if (QFile::exists(QStringLiteral("/usr/lib/howdy/cli.py")) &&
        QFile::exists(QStringLiteral("/usr/bin/python3")))
    {
        return QStringList{QStringLiteral("/usr/bin/python3"), QStringLiteral("-u"),
                   QStringLiteral("/usr/lib/howdy/cli.py")} +
               howdyArgs;
    }
    if (QFile::exists(QStringLiteral("/usr/bin/howdy")))
    {
        if (QFile::exists(QStringLiteral("/usr/bin/stdbuf")))
        {
            return QStringList{QStringLiteral("/usr/bin/stdbuf"), QStringLiteral("-oL"), QStringLiteral("-eL"),
                       QStringLiteral("/usr/bin/howdy")} +
                   howdyArgs;
        }
        return QStringList{QStringLiteral("/usr/bin/howdy")} + howdyArgs;
    }
    return {};
}

} // namespace

class AvatarButton : public QPushButton
{
  public:
    explicit AvatarButton(int diameter, QWidget* parent = nullptr) : QPushButton(parent), size_px(diameter)
    {
        setFixedSize(diameter, diameter);
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        setFlat(true);
        setProperty("modernCustom", true);
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover, true);
        setToolTip(QStringLiteral("Click to change picture"));
    }

    QSize sizeHint() const override { return QSize(size_px, size_px); }
    QSize minimumSizeHint() const override { return QSize(size_px, size_px); }

    void setAvatarPixmap(const QPixmap& pixmap)
    {
        avatar = pixmap;
        update();
    }

    void setEditable(bool canEdit)
    {
        editable = canEdit;
        setCursor(editable ? Qt::PointingHandCursor : Qt::ArrowCursor);
        setToolTip(editable ? QStringLiteral("Click to change picture") : QString());
        update();
    }

  protected:
    void enterEvent(QEnterEvent* event) override
    {
        hovered = true;
        update();
        QPushButton::enterEvent(event);
    }

    void leaveEvent(QEvent* event) override
    {
        hovered = false;
        update();
        QPushButton::leaveEvent(event);
    }

    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setRenderHint(QPainter::SmoothPixmapTransform);

        if (!avatar.isNull())
        {
            p.drawPixmap(0, 0, size_px, size_px, avatar);
        }

        if (editable && (hovered || hasFocus()))
        {
            QPainterPath clip;
            clip.addEllipse(0, 0, size_px, size_px);
            p.setClipPath(clip);
            const int band_h = 22;
            p.fillRect(QRect(0, size_px - band_h, size_px, band_h), QColor(0, 0, 0, 155));
            QFont f = font();
            f.setPointSize(9);
            f.setBold(true);
            p.setFont(f);
            p.setPen(Qt::white);
            p.drawText(QRect(0, size_px - band_h, size_px, band_h - 1), Qt::AlignCenter, QStringLiteral("edit"));
            p.setClipping(false);
        }

        p.setPen(QPen(hasFocus() && editable ? QColor(0x00, 0x7a, 0xff) : QColor(0, 0, 0, 42),
            hasFocus() && editable ? 2.0 : 1.0));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(QRectF(0.75, 0.75, size_px - 1.5, size_px - 1.5));
    }

  private:
    int size_px = 80;
    QPixmap avatar;
    bool hovered = false;
    bool editable = true;
};

UsersPane::UsersPane(Choices& choices, QWidget* parent) : QWidget(parent), choices(choices)
{
    const QVariantMap words = choices.configTable(QStringLiteral("settings")).value(QStringLiteral("words")).toMap();
    const auto word = [&words](const char* key, const char* fallback) {
        return words.value(QLatin1String(key), QString::fromUtf8(fallback)).toString();
    };
    const QString mutedCss = SettingsUI::cssRgba(SettingsUI::mutedTextColor(palette()));
    const bool dark = SettingsUI::isDarkPalette(palette());

    setFixedWidth(intro_width_px);
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(12);

    // --- Section 1: Top Profile Hero Card -----------------------------------
    auto* hero_card = new SettingsUI::SettingsCard(this);
    auto* hero_host = new QWidget(hero_card);
    auto* header = new QHBoxLayout(hero_host);
    header->setContentsMargins(0, 0, 0, 0);
    header->setSpacing(14);

    avatar_button = new AvatarButton(80, hero_host);
    connect(avatar_button, &QPushButton::clicked, this, &UsersPane::openAvatarPicker);
    header->addWidget(avatar_button);

    auto* header_text = new QVBoxLayout;
    header_text->setSpacing(3);
    header_text->addStretch();
    display_name_label = new QLabel(hero_host);
    display_name_label->setTextFormat(Qt::PlainText);
    QFont name_font = SettingsUI::adjustedFont(display_name_label->font(), 4);
    name_font.setBold(true);
    display_name_label->setFont(name_font);
    header_text->addWidget(display_name_label);

    account_subtitle = new QLabel(hero_host);
    account_subtitle->setTextFormat(Qt::PlainText);
    account_subtitle->setStyleSheet(QStringLiteral("color: %1;").arg(mutedCss));
    header_text->addWidget(account_subtitle);

    avatar_note = new QLabel(hero_host);
    avatar_note->setTextFormat(Qt::PlainText);
    avatar_note->setFont(scaled_font(avatar_note->font(), small_words_scale));
    avatar_note->setStyleSheet(QStringLiteral("color: %1;").arg(mutedCss));
    avatar_note->setWordWrap(true);
    header_text->addWidget(avatar_note);
    header_text->addStretch();
    header->addLayout(header_text, 1);

    auto* hero_btns = new QVBoxLayout;
    hero_btns->setSpacing(6);
    login_items_btn = new QPushButton(word("users_login_items", "Login Items\u2026"), hero_host);
    connect(login_items_btn, &QPushButton::clicked, this, [this]() { emit openPaneRequested(QStringLiteral("startup")); });
    hero_btns->addWidget(login_items_btn);
    hero_password_btn = new QPushButton(QStringLiteral("Reset Password\u2026"), hero_host);
    connect(hero_password_btn, &QPushButton::clicked, this, &UsersPane::openPasswordDialog);
    hero_btns->addWidget(hero_password_btn);
    header->addLayout(hero_btns);

    hero_card->addCustomWidget(hero_host, 18, 16);
    root->addWidget(hero_card);

    // --- Prominent Fault-Finding Error Card ---------------------------------
    error_card = new QFrame(this);
    error_card->setObjectName(QStringLiteral("usersErrorCard"));
    error_card->setStyleSheet(
        QStringLiteral("QFrame#usersErrorCard { background-color: %1; border: 1px solid #ff3b30; border-radius: 12px; }")
            .arg(dark ? QStringLiteral("rgba(255,59,48,0.12)") : QStringLiteral("rgba(255,59,48,0.08)")));
    auto* errLay = new QVBoxLayout(error_card);
    errLay->setContentsMargins(16, 12, 16, 12);
    errLay->setSpacing(6);

    error_title = new QLabel(error_card);
    error_title->setTextFormat(Qt::PlainText);
    error_title->setWordWrap(true);
    QFont ef = error_title->font();
    ef.setBold(true);
    error_title->setFont(ef);
    error_title->setStyleSheet(QStringLiteral("color: #ff3b30; background: transparent; border: none;"));
    errLay->addWidget(error_title);

    error_cmd = new QLabel(error_card);
    error_cmd->setTextFormat(Qt::PlainText);
    error_cmd->setWordWrap(true);
    error_cmd->setTextInteractionFlags(Qt::TextSelectableByMouse);
    error_cmd->setFont(QFont(QStringLiteral("monospace"), 9));
    error_cmd->setStyleSheet(QStringLiteral("color: %1; background: transparent; border: none;").arg(mutedCss));
    errLay->addWidget(error_cmd);

    error_output = new QPlainTextEdit(error_card);
    error_output->setReadOnly(true);
    error_output->setMinimumHeight(80);
    error_output->setMaximumHeight(200);
    error_output->setFont(QFont(QStringLiteral("monospace"), 9));
    error_output->setStyleSheet(
        QStringLiteral("QPlainTextEdit { background: %1; color: %2; border: 1px solid rgba(255,59,48,0.35); border-radius: 6px; padding: 6px; }")
            .arg(dark ? QStringLiteral("#1b1515") : QStringLiteral("#ffffff"),
                 dark ? QStringLiteral("#ffd6d6") : QStringLiteral("#421414")));
    errLay->addWidget(error_output);

    auto* errBtns = new QHBoxLayout;
    auto* copyBtn = new QPushButton(QStringLiteral("Copy Error Report"), error_card);
    copy_error_btn = copyBtn;
    connect(copyBtn, &QPushButton::clicked, this, &UsersPane::copyErrorReport);
    errBtns->addWidget(copyBtn);
    errBtns->addStretch(1);
    auto* dismissBtn = new QPushButton(QStringLiteral("Dismiss"), error_card);
    connect(dismissBtn, &QPushButton::clicked, this, &UsersPane::clearError);
    errBtns->addWidget(dismissBtn);
    errLay->addLayout(errBtns);
    error_card->setVisible(false);
    root->addWidget(error_card);

    // --- Section 2: Account Details -----------------------------------------
    root->addWidget(SettingsUI::makeSectionHeading(word("users_details_heading", "Account Details")));
    auto* details_card = new SettingsUI::SettingsCard(this);

    full_name_edit = new QLineEdit(details_card);
    full_name_edit->setFixedWidth(210);
    apply_name_btn = new QPushButton(word("users_apply", "Apply"), details_card);
    apply_name_btn->setEnabled(false);
    connect(full_name_edit, &QLineEdit::textChanged, this, &UsersPane::updateNameButton);
    connect(apply_name_btn, &QPushButton::clicked, this, &UsersPane::applyFullName);
    auto* name_wrap = new QWidget(details_card);
    auto* name_row = new QHBoxLayout(name_wrap);
    name_row->setContentsMargins(0, 0, 0, 0);
    name_row->setSpacing(6);
    name_row->addWidget(full_name_edit);
    name_row->addWidget(apply_name_btn);
    details_card->addRow(word("users_full_name", "Full name"), name_wrap);

    username_value = new QLabel(details_card);
    username_value->setTextFormat(Qt::PlainText);
    details_card->addRow(word("users_username", "User name"), username_value);

    account_type_combo = new QComboBox(details_card);
    account_type_combo->addItem(QStringLiteral("Standard"), false);
    account_type_combo->addItem(QStringLiteral("Administrator"), true);
    connect(account_type_combo, qOverload<int>(&QComboBox::currentIndexChanged), this, &UsersPane::onAccountTypeChanged);
    details_card->addRow(word("users_account_type", "Account type"), account_type_combo);

    password_btn = new QPushButton(QStringLiteral("Change\u2026"), details_card);
    connect(password_btn, &QPushButton::clicked, this, &UsersPane::openPasswordDialog);
    details_card->addRow(QStringLiteral("Password"), password_btn);

    shell_combo = new QComboBox(details_card);
    for (const QString& sh : UsersAdmin::loadAvailableShells())
    {
        shell_combo->addItem(sh, sh);
    }
    connect(shell_combo, qOverload<int>(&QComboBox::currentIndexChanged), this, &UsersPane::onShellChanged);
    details_card->addRow(word("users_shell", "Login shell"), shell_combo);

    home_value = new QLabel(details_card);
    home_value->setTextFormat(Qt::PlainText);
    home_value->setTextInteractionFlags(Qt::TextSelectableByMouse);
    details_card->addRow(word("users_home", "Home folder"), home_value);

    auto* groups_wrap = new QWidget(details_card);
    auto* groups_row = new QHBoxLayout(groups_wrap);
    groups_row->setContentsMargins(0, 0, 0, 0);
    groups_row->setSpacing(8);
    groups_summary = new QLabel(groups_wrap);
    groups_summary->setTextFormat(Qt::PlainText);
    groups_summary->setStyleSheet(QStringLiteral("color: %1; font-size: 12px;").arg(mutedCss));
    groups_summary->setMaximumWidth(230);
    groups_row->addWidget(groups_summary);
    manage_groups_btn = new QPushButton(QStringLiteral("Manage\u2026"), groups_wrap);
    connect(manage_groups_btn, &QPushButton::clicked, this, &UsersPane::openGroupsDialog);
    groups_row->addWidget(manage_groups_btn);
    details_card->addRow(QStringLiteral("Groups"), groups_wrap);

    auto_login_toggle = details_card->addToggleRow(QStringLiteral("Automatic login"), false,
        QStringLiteral("Sign in to this account automatically at startup."));
    connect(auto_login_toggle, &QAbstractButton::toggled, this, &UsersPane::onAutoLoginToggled);

    locked_toggle = new SettingsUI::ToggleSwitch(false, details_card);
    locked_row = details_card->addRow(QStringLiteral("Disable account"), locked_toggle,
        QStringLiteral("Prevent this user from signing in."));
    connect(locked_toggle, &QAbstractButton::toggled, this, &UsersPane::onLockedToggled);
    root->addWidget(details_card);

    // --- Section 3: Users ---------------------------------------------------
    root->addWidget(SettingsUI::makeSectionHeading(word("users_list_heading", "Users")));
    auto* users_card = new SettingsUI::SettingsCard(this);
    user_list = new QListWidget(users_card);
    user_list->setIconSize(QSize(32, 32));
    user_list->setSpacing(2);
    users_card->addCustomWidget(user_list, 10, 8);

    auto* user_btns_host = new QWidget(users_card);
    auto* user_btns = new QHBoxLayout(user_btns_host);
    user_btns->setContentsMargins(0, 0, 0, 0);
    user_btns->setSpacing(8);
    add_user_btn = new QPushButton(QStringLiteral("Add User\u2026"), user_btns_host);
    connect(add_user_btn, &QPushButton::clicked, this, &UsersPane::openAddUserDialog);
    user_btns->addWidget(add_user_btn);
    delete_user_btn = new QPushButton(QStringLiteral("Delete User\u2026"), user_btns_host);
    delete_user_btn->setStyleSheet(
        QStringLiteral("QPushButton:enabled { color: #ff3b30; }"));
    connect(delete_user_btn, &QPushButton::clicked, this, &UsersPane::openDeleteUserDialog);
    user_btns->addWidget(delete_user_btn);
    user_btns->addStretch(1);
    users_card->addCustomWidget(user_btns_host, 12, 8);
    root->addWidget(users_card);

    connect(user_list, &QListWidget::currentRowChanged, this, &UsersPane::showAccount);

    // --- Section 4: Face Recognition (Howdy) --------------------------------
    howdy_section_host = new QWidget(this);
    auto* howdy_outer = new QVBoxLayout(howdy_section_host);
    howdy_outer->setContentsMargins(0, 0, 0, 0);
    howdy_outer->setSpacing(10);
    howdy_outer->addWidget(SettingsUI::makeSectionHeading(QStringLiteral("Face Recognition (Howdy)")));

    auto* howdy_card = new SettingsUI::SettingsCard(howdy_section_host);
    howdy_cfg = HowdyAdmin::loadHowdyConfig();
    if (!howdy_cfg.installed)
    {
        auto* lbl = new QLabel(
            QStringLiteral("Howdy is not installed on this system. Install the <code>howdy</code> package to manage "
                           "face recognition here."),
            howdy_card);
        lbl->setWordWrap(true);
        lbl->setStyleSheet(QStringLiteral("color: %1; font-size: 12px;").arg(mutedCss));
        howdy_card->addCustomWidget(lbl, 16, 12);
    }
    else
    {
        howdy_enabled_toggle = howdy_card->addToggleRow(QStringLiteral("Enable Face Recognition"),
            !howdy_cfg.disabled, QStringLiteral("Use your IR/webcam via Howdy for authentication prompts."));
        connect(howdy_enabled_toggle, &QAbstractButton::toggled, this, [this](bool enabled) {
            if (updating_ui) return;
            runHowdyCommand(enabled ? QStringLiteral("Enabling Howdy\u2026") : QStringLiteral("Disabling Howdy\u2026"),
                {QStringLiteral("disable"), enabled ? QStringLiteral("0") : QStringLiteral("1")});
        });

        auto* dev_wrap = new QWidget(howdy_card);
        auto* dev_row = new QHBoxLayout(dev_wrap);
        dev_row->setContentsMargins(0, 0, 0, 0);
        dev_row->setSpacing(6);
        howdy_device_combo = new QComboBox(dev_wrap);
        howdy_device_combo->setMinimumWidth(220);
        howdy_device_apply_btn = new QPushButton(QStringLiteral("Apply"), dev_wrap);
        connect(howdy_device_apply_btn, &QPushButton::clicked, this, &UsersPane::applyHowdyDevice);
        dev_row->addWidget(howdy_device_combo);
        dev_row->addWidget(howdy_device_apply_btn);
        howdy_card->addRow(QStringLiteral("Camera device"), dev_wrap);

        auto* cfg_wrap = new QWidget(howdy_card);
        auto* cfg_row = new QHBoxLayout(cfg_wrap);
        cfg_row->setContentsMargins(0, 0, 0, 0);
        cfg_row->setSpacing(8);
        howdy_settings_summary = new QLabel(cfg_wrap);
        howdy_settings_summary->setStyleSheet(QStringLiteral("color: %1; font-size: 12px;").arg(mutedCss));
        cfg_row->addWidget(howdy_settings_summary);
        howdy_configure_btn = new QPushButton(QStringLiteral("Configure\u2026"), cfg_wrap);
        connect(howdy_configure_btn, &QPushButton::clicked, this, &UsersPane::openHowdySettingsDialog);
        cfg_row->addWidget(howdy_configure_btn);
        howdy_card->addRow(QStringLiteral("Recognition"), cfg_wrap);

        auto* models_host = new QWidget(howdy_card);
        auto* mh_lay = new QVBoxLayout(models_host);
        mh_lay->setContentsMargins(0, 0, 0, 0);
        mh_lay->setSpacing(8);

        auto* models_hdr = new QHBoxLayout;
        auto* m_title = new QLabel(QStringLiteral("Enrolled Faces"), models_host);
        QFont mf = m_title->font();
        mf.setBold(true);
        m_title->setFont(mf);
        models_hdr->addWidget(m_title, 1);
        howdy_enroll_btn = new QPushButton(QStringLiteral("Enroll Face\u2026"), models_host);
        connect(howdy_enroll_btn, &QPushButton::clicked, this, &UsersPane::enrollHowdyFace);
        models_hdr->addWidget(howdy_enroll_btn);
        howdy_clear_btn = new QPushButton(QStringLiteral("Clear All"), models_host);
        howdy_clear_btn->setStyleSheet(QStringLiteral("QPushButton:enabled { color: #ff3b30; }"));
        connect(howdy_clear_btn, &QPushButton::clicked, this, &UsersPane::clearHowdyFaces);
        models_hdr->addWidget(howdy_clear_btn);
        mh_lay->addLayout(models_hdr);

        howdy_models_layout = new QVBoxLayout;
        howdy_models_layout->setSpacing(4);
        mh_lay->addLayout(howdy_models_layout);

        howdy_status_label = new QLabel(models_host);
        howdy_status_label->setTextFormat(Qt::PlainText);
        howdy_status_label->setWordWrap(true);
        howdy_status_label->setStyleSheet(QStringLiteral("color: %1; font-size: 11px;").arg(mutedCss));
        howdy_status_label->setVisible(false);
        mh_lay->addWidget(howdy_status_label);

        howdy_live_log = new QPlainTextEdit(models_host);
        howdy_live_log->setReadOnly(true);
        howdy_live_log->setMaximumBlockCount(5000);
        howdy_live_log->setMinimumHeight(70);
        howdy_live_log->setMaximumHeight(140);
        howdy_live_log->setFont(QFont(QStringLiteral("monospace"), 9));
        howdy_live_log->setVisible(false);
        mh_lay->addWidget(howdy_live_log);

        howdy_card->addCustomWidget(models_host, 16, 12);
    }
    howdy_outer->addWidget(howdy_card);
    root->addWidget(howdy_section_host);

    reloadAll();
}

void UsersPane::reloadAll(const QString& selectUsername)
{
    accounts = UsersAdmin::enumerateAccounts();
    populateUserList(selectUsername);
    refreshHowdyUi();
}

void UsersPane::populateUserList(const QString& selectUsername)
{
    QSignalBlocker block(user_list);
    user_list->clear();
    int pick = 0;
    for (int i = 0; i < accounts.size(); ++i)
    {
        const auto& acc = accounts[i];
        const QString title = acc.fullName.isEmpty() ? acc.username : acc.fullName;
        QString sub = acc.isAdmin ? QStringLiteral("Administrator") : QStringLiteral("Standard");
        if (acc.isLocked)
        {
            sub += QStringLiteral(" \u00B7 Disabled");
        }
        auto* item = new QListWidgetItem(QIcon(avatarForAccount(acc, 32)), title + QLatin1Char('\n') + sub, user_list);
        item->setSizeHint(QSize(intro_width_px - 40, 44));
        if (!selectUsername.isEmpty() && acc.username == selectUsername)
        {
            pick = i;
        }
    }
    user_list->setFixedHeight(qBound(56, static_cast<int>(accounts.size()) * 48 + 8, 200));
    if (!accounts.isEmpty())
    {
        user_list->setCurrentRow(pick);
        showAccount(pick);
    }
}

void UsersPane::showAccount(int index)
{
    if (index < 0 || index >= accounts.size())
    {
        return;
    }
    updating_ui = true;
    selected_index = index;
    const auto& acc = accounts[index];

    const QString display = acc.fullName.isEmpty() ? acc.username : acc.fullName;
    display_name_label->setText(display);
    QString sub = acc.isAdmin ? QStringLiteral("Administrator") : QStringLiteral("Standard");
    if (acc.isCurrent) sub += QStringLiteral("  \u00B7  Current User");
    if (acc.isLocked) sub += QStringLiteral("  \u00B7  Disabled");
    account_subtitle->setText(sub);

    avatar_button->setEditable(acc.isCurrent);
    avatar_button->setEnabled(acc.isCurrent);
    avatar_button->setAvatarPixmap(avatarForAccount(acc, 80));
    avatar_note->setText(acc.isCurrent ? QStringLiteral("Click your picture to choose an avatar or photo.")
                                       : QStringLiteral("Managing another account requires administrator authorization."));

    full_name_edit->setText(acc.fullName);
    full_name_edit->setEnabled(true);
    username_value->setText(acc.username);
    account_type_combo->setCurrentIndex(acc.isAdmin ? 1 : 0);
    password_btn->setText(acc.isCurrent ? QStringLiteral("Change\u2026") : QStringLiteral("Reset\u2026"));
    hero_password_btn->setText(acc.isCurrent ? QStringLiteral("Change Password\u2026") : QStringLiteral("Reset Password\u2026"));

    if (shell_combo->findData(acc.loginShell) < 0 && !acc.loginShell.isEmpty())
    {
        shell_combo->addItem(acc.loginShell, acc.loginShell);
    }
    shell_combo->setCurrentIndex(qMax(0, shell_combo->findData(acc.loginShell)));

    home_value->setText(acc.homeDir);
    const QString grpText = acc.supplementaryGroups.isEmpty()
                                ? QStringLiteral("None")
                                : acc.supplementaryGroups.join(QStringLiteral(", "));
    groups_summary->setText(fontMetrics().elidedText(grpText, Qt::ElideRight, 220));
    groups_summary->setToolTip(grpText);

    auto_login_toggle->setChecked(acc.autoLogin);
    if (locked_row)
    {
        locked_row->setVisible(!acc.isCurrent);
    }
    locked_toggle->setChecked(acc.isLocked);
    login_items_btn->setEnabled(acc.isCurrent);

    QString delReason;
    delete_user_btn->setEnabled(UsersAdmin::canDemoteOrDeleteAccount(accounts, acc.username, true, &delReason));
    delete_user_btn->setToolTip(delReason);

    updateNameButton();
    updating_ui = false;
    rebuildHowdyModelsList();
}

QPixmap UsersPane::avatarForAccount(const UsersAdmin::UserAccount& account, int size) const
{
    const QStringList candidates = {
        account.homeDir + QStringLiteral("/.face"),
        account.homeDir + QStringLiteral("/.face.icon"),
        QStringLiteral("/var/lib/AccountsService/icons/") + account.username,
    };

    QPixmap raw;
    for (const QString& path : candidates)
    {
        if (QFile::exists(path) && raw.load(path))
        {
            break;
        }
    }
    if (raw.isNull())
    {
        const QIcon fallback = QIcon::fromTheme(QStringLiteral("avatar-default"),
            QIcon::fromTheme(QStringLiteral("user-identity")));
        raw = fallback.pixmap(size * 2, size * 2);
    }
    return roundAvatarPixmap(raw, size);
}

void UsersPane::refreshCurrentAvatar()
{
    if (accounts.isEmpty()) return;
    const auto& current = accounts[0];
    if (QListWidgetItem* item = user_list->item(0))
    {
        item->setIcon(QIcon(avatarForAccount(current, 32)));
    }
    if (selected_index == 0)
    {
        avatar_button->setAvatarPixmap(avatarForAccount(current, 80));
    }
}

void UsersPane::openAvatarPicker()
{
    if (selected_index != 0 || accounts.isEmpty()) return;
    clearError();
    const auto& current = accounts[0];
    const QString face = current.homeDir + QStringLiteral("/.face");
    const QString initial_name = current.fullName.isEmpty() ? current.username : current.fullName;

    AvatarPickerDialog dialog(initial_name, face, this);
    if (dialog.exec() != QDialog::Accepted) return;

    if (dialog.removeRequested())
    {
        if (QFile::exists(face) && !QFile::remove(face))
        {
            showError({false, QStringLiteral("Could not remove avatar"), face, -1, {}, QStringLiteral("Permission denied or file in use.")});
            return;
        }
        avatar_note->setText(QStringLiteral("Removed ~/.face. Lock Screen updates on next reload or login."));
        QProcess::startDetached(QStringLiteral("mavernix-sync-greeter"), {});
        refreshCurrentAvatar();
        return;
    }

    const QImage img = dialog.selectedImage();
    QString avatarErr;
    if (img.isNull() || !writeAvatarAtomicNoFollow(face, img, &avatarErr))
    {
        showError({false, QStringLiteral("Could not save avatar"), face, -1, {},
            avatarErr.isEmpty() ? QStringLiteral("Failed to write PNG image.") : avatarErr});
        return;
    }
    if (!current.dbusPath.isEmpty())
    {
        const auto iconRes = UsersAdmin::setIconFile(current.dbusPath, face);
        if (!iconRes.ok)
        {
            showError(iconRes);
        }
    }
    avatar_note->setText(QStringLiteral("Saved to ~/.face. Lock Screen updates on next reload or login."));
    QProcess::startDetached(QStringLiteral("mavernix-sync-greeter"), {});
    refreshCurrentAvatar();
}

void UsersPane::updateNameButton()
{
    if (selected_index < 0 || selected_index >= accounts.size())
    {
        apply_name_btn->setEnabled(false);
        return;
    }
    const QString text = full_name_edit->text().trimmed();
    apply_name_btn->setEnabled(UsersAdmin::isValidFullName(text) && text != accounts[selected_index].fullName);
}

void UsersPane::applyFullName()
{
    if (selected_index < 0 || selected_index >= accounts.size()) return;
    const auto& acc = accounts[selected_index];
    const QString next = full_name_edit->text().trimmed();
    clearError();
    const auto res = UsersAdmin::setRealName(acc.dbusPath, acc.username, next);
    if (!res.ok)
    {
        showError(res);
        return;
    }
    reloadAll(acc.username);
}

void UsersPane::onAccountTypeChanged(int comboIndex)
{
    if (updating_ui || selected_index < 0 || selected_index >= accounts.size()) return;
    const auto& acc = accounts[selected_index];
    const bool wantAdmin = account_type_combo->itemData(comboIndex).toBool();
    if (wantAdmin == acc.isAdmin) return;

    if (!wantAdmin)
    {
        QString reason;
        if (!UsersAdmin::canDemoteOrDeleteAccount(accounts, acc.username, false, &reason))
        {
            QMessageBox::warning(this, QStringLiteral("Cannot Change Account Type"), reason);
            QSignalBlocker b(account_type_combo);
            account_type_combo->setCurrentIndex(acc.isAdmin ? 1 : 0);
            return;
        }
    }

    clearError();
    const auto res = UsersAdmin::setAccountType(acc.dbusPath, wantAdmin);
    if (!res.ok)
    {
        showError(res);
        QSignalBlocker b(account_type_combo);
        account_type_combo->setCurrentIndex(acc.isAdmin ? 1 : 0);
        return;
    }
    reloadAll(acc.username);
}

void UsersPane::onShellChanged(int comboIndex)
{
    if (updating_ui || selected_index < 0 || selected_index >= accounts.size()) return;
    const auto& acc = accounts[selected_index];
    const QString nextShell = shell_combo->itemData(comboIndex).toString();
    if (nextShell.isEmpty() || nextShell == acc.loginShell) return;

    clearError();
    const auto res = UsersAdmin::setLoginShell(acc.dbusPath, nextShell);
    if (!res.ok)
    {
        showError(res);
        QSignalBlocker b(shell_combo);
        shell_combo->setCurrentIndex(qMax(0, shell_combo->findData(acc.loginShell)));
        return;
    }
    reloadAll(acc.username);
}

void UsersPane::onAutoLoginToggled(bool checked)
{
    if (updating_ui || selected_index < 0 || selected_index >= accounts.size()) return;
    const auto& acc = accounts[selected_index];
    clearError();
    const auto res = UsersAdmin::setAutomaticLogin(acc.dbusPath, checked);
    if (!res.ok)
    {
        showError(res);
        QSignalBlocker b(auto_login_toggle);
        auto_login_toggle->setChecked(acc.autoLogin);
        return;
    }
    reloadAll(acc.username);
}

void UsersPane::onLockedToggled(bool checked)
{
    if (updating_ui || selected_index < 0 || selected_index >= accounts.size()) return;
    const auto& acc = accounts[selected_index];
    if (checked)
    {
        QString reason;
        if (!UsersAdmin::canDemoteOrDeleteAccount(accounts, acc.username, false, &reason))
        {
            QMessageBox::warning(this, QStringLiteral("Cannot Disable Account"), reason);
            QSignalBlocker b(locked_toggle);
            locked_toggle->setChecked(acc.isLocked);
            return;
        }
    }
    clearError();
    const auto res = UsersAdmin::setLocked(acc.dbusPath, checked);
    if (!res.ok)
    {
        showError(res);
        QSignalBlocker b(locked_toggle);
        locked_toggle->setChecked(acc.isLocked);
        return;
    }
    reloadAll(acc.username);
}

void UsersPane::openPasswordDialog()
{
    if (selected_index < 0 || selected_index >= accounts.size()) return;
    const auto& acc = accounts[selected_index];

    QDialog dlg(this);
    dlg.setWindowTitle(acc.isCurrent ? QStringLiteral("Change Password")
                                     : QStringLiteral("Reset Password for %1").arg(acc.username));
    dlg.setMinimumWidth(380);
    auto* lay = new QVBoxLayout(&dlg);
    auto* form = new QFormLayout;

    auto* pw1 = new QLineEdit(&dlg);
    pw1->setEchoMode(QLineEdit::Password);
    auto* pw2 = new QLineEdit(&dlg);
    pw2->setEchoMode(QLineEdit::Password);
    auto* hint = new QLineEdit(acc.passwordHint, &dlg);
    auto* showChk = new QCheckBox(QStringLiteral("Show password"), &dlg);
    connect(showChk, &QCheckBox::toggled, &dlg, [pw1, pw2](bool on) {
        pw1->setEchoMode(on ? QLineEdit::Normal : QLineEdit::Password);
        pw2->setEchoMode(on ? QLineEdit::Normal : QLineEdit::Password);
    });

    form->addRow(QStringLiteral("New password:"), pw1);
    form->addRow(QStringLiteral("Verify password:"), pw2);
    form->addRow(QStringLiteral("Password hint:"), hint);
    form->addRow(QString(), showChk);
    lay->addLayout(form);

    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    connect(box, &QDialogButtonBox::accepted, &dlg, [&]() {
        if (pw1->text().isEmpty())
        {
            QMessageBox::warning(&dlg, QStringLiteral("Password"), QStringLiteral("Password cannot be empty."));
            return;
        }
        if (pw1->text() != pw2->text())
        {
            QMessageBox::warning(&dlg, QStringLiteral("Password"), QStringLiteral("Passwords do not match."));
            return;
        }
        dlg.accept();
    });
    connect(box, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    lay->addWidget(box);

    if (dlg.exec() != QDialog::Accepted)
    {
        pw1->clear();
        pw2->clear();
        return;
    }
    QString pw = pw1->text();
    pw1->clear();
    pw2->clear();
    clearError();
    const auto res = UsersAdmin::setPassword(acc.dbusPath, pw, hint->text().trimmed());
    wipeQString(pw);
    if (!res.ok)
    {
        showError(res);
        return;
    }
    avatar_note->setText(QStringLiteral("Password updated for %1.").arg(acc.username));
    reloadAll(acc.username);
}

void UsersPane::openGroupsDialog()
{
    if (selected_index < 0 || selected_index >= accounts.size()) return;
    const auto& acc = accounts[selected_index];

    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Groups for %1").arg(acc.username));
    dlg.setMinimumWidth(360);
    auto* lay = new QVBoxLayout(&dlg);
    lay->addWidget(new QLabel(
        QStringLiteral("Select supplementary groups for <b>%1</b>:").arg(acc.username.toHtmlEscaped()), &dlg));

    auto* list = new QListWidget(&dlg);
    list->setMinimumHeight(240);
    const QStringList allGroups = UsersAdmin::commonSupplementaryGroups(acc.supplementaryGroups);
    for (const QString& g : allGroups)
    {
        auto* item = new QListWidgetItem(g, list);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(acc.supplementaryGroups.contains(g) ? Qt::Checked : Qt::Unchecked);
    }
    lay->addWidget(list);

    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    connect(box, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    lay->addWidget(box);

    if (dlg.exec() != QDialog::Accepted) return;
    QStringList chosen;
    for (int i = 0; i < list->count(); ++i)
    {
        if (list->item(i)->checkState() == Qt::Checked)
        {
            chosen.append(list->item(i)->text());
        }
    }

    const bool hadAdminGroup = acc.supplementaryGroups.contains(QStringLiteral("wheel")) ||
                               acc.supplementaryGroups.contains(QStringLiteral("sudo"));
    const bool hasAdminGroup = chosen.contains(QStringLiteral("wheel")) ||
                               chosen.contains(QStringLiteral("sudo"));
    if (hadAdminGroup && !hasAdminGroup)
    {
        QString reason;
        if (!UsersAdmin::canDemoteOrDeleteAccount(accounts, acc.username, false, &reason))
        {
            QMessageBox::warning(this, QStringLiteral("Cannot Remove Admin Group"), reason);
            return;
        }
    }

    clearError();
    const auto res = UsersAdmin::setSupplementaryGroups(acc.username, chosen);
    if (!res.ok)
    {
        showError(res);
        return;
    }
    reloadAll(acc.username);
}

void UsersPane::openAddUserDialog()
{
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Add User"));
    dlg.setMinimumWidth(410);
    auto* lay = new QVBoxLayout(&dlg);
    auto* form = new QFormLayout;

    auto* typeCombo = new QComboBox(&dlg);
    typeCombo->addItem(QStringLiteral("Standard"), false);
    typeCombo->addItem(QStringLiteral("Administrator"), true);
    auto* fullName = new QLineEdit(&dlg);
    auto* username = new QLineEdit(&dlg);
    bool userEditedUsername = false;
    connect(username, &QLineEdit::textEdited, &dlg, [&userEditedUsername]() { userEditedUsername = true; });
    connect(fullName, &QLineEdit::textChanged, &dlg, [username, &userEditedUsername](const QString& text) {
        if (!userEditedUsername) username->setText(suggestUsernameFromFullName(text));
    });

    auto* pw1 = new QLineEdit(&dlg);
    pw1->setEchoMode(QLineEdit::Password);
    auto* pw2 = new QLineEdit(&dlg);
    pw2->setEchoMode(QLineEdit::Password);
    auto* hint = new QLineEdit(&dlg);
    auto* shellPick = new QComboBox(&dlg);
    for (const QString& sh : UsersAdmin::loadAvailableShells())
    {
        shellPick->addItem(sh, sh);
    }

    form->addRow(QStringLiteral("New account:"), typeCombo);
    form->addRow(QStringLiteral("Full name:"), fullName);
    form->addRow(QStringLiteral("Account name:"), username);
    form->addRow(QStringLiteral("Password:"), pw1);
    form->addRow(QStringLiteral("Verify password:"), pw2);
    form->addRow(QStringLiteral("Password hint:"), hint);
    form->addRow(QStringLiteral("Login shell:"), shellPick);
    lay->addLayout(form);

    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    connect(box, &QDialogButtonBox::accepted, &dlg, [&]() {
        const QString u = username->text().trimmed();
        if (!UsersAdmin::isValidUsername(u))
        {
            QMessageBox::warning(&dlg, QStringLiteral("Invalid Account Name"),
                QStringLiteral("Use lowercase letters, digits, '-' or '_' starting with a letter or '_'."));
            return;
        }
        if (!UsersAdmin::isValidFullName(fullName->text().trimmed()))
        {
            QMessageBox::warning(&dlg, QStringLiteral("Invalid Full Name"),
                QStringLiteral("Full name cannot contain ':', ',', or newlines."));
            return;
        }
        if (pw1->text().isEmpty())
        {
            QMessageBox::warning(&dlg, QStringLiteral("Password"), QStringLiteral("Password cannot be empty."));
            return;
        }
        if (pw1->text() != pw2->text())
        {
            QMessageBox::warning(&dlg, QStringLiteral("Password Mismatch"), QStringLiteral("Passwords do not match."));
            return;
        }
        dlg.accept();
    });
    connect(box, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    lay->addWidget(box);

    if (dlg.exec() != QDialog::Accepted)
    {
        pw1->clear();
        pw2->clear();
        return;
    }
    QString pw = pw1->text();
    pw1->clear();
    pw2->clear();
    clearError();
    const QString uname = username->text().trimmed();
    const auto res = UsersAdmin::createUser(uname, fullName->text().trimmed(),
        typeCombo->currentData().toBool(), pw, hint->text().trimmed(),
        shellPick->currentData().toString());
    wipeQString(pw);
    if (!res.ok)
    {
        showError(res);
        return;
    }
    reloadAll(uname);
}

void UsersPane::openDeleteUserDialog()
{
    if (selected_index < 0 || selected_index >= accounts.size()) return;
    const auto& acc = accounts[selected_index];
    QString reason;
    if (!UsersAdmin::canDemoteOrDeleteAccount(accounts, acc.username, true, &reason))
    {
        QMessageBox::warning(this, QStringLiteral("Cannot Delete User"), reason);
        return;
    }

    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Delete User '%1'").arg(acc.username));
    dlg.setMinimumWidth(380);
    auto* lay = new QVBoxLayout(&dlg);
    lay->addWidget(new QLabel(
        QStringLiteral("Are you sure you want to delete account <b>%1</b> (%2)?")
            .arg(acc.username.toHtmlEscaped(), acc.fullName.toHtmlEscaped()),
        &dlg));
    auto* rmHome = new QCheckBox(QStringLiteral("Delete home folder and files (%1)").arg(acc.homeDir), &dlg);
    rmHome->setChecked(false);
    lay->addWidget(rmHome);

    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    box->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Delete User"));
    connect(box, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    lay->addWidget(box);

    if (dlg.exec() != QDialog::Accepted) return;
    clearError();
    const auto res = UsersAdmin::deleteUser(acc.uid, rmHome->isChecked());
    if (!res.ok)
    {
        showError(res);
        return;
    }
    reloadAll();
}

// --- Howdy Face Authentication ----------------------------------------------

void UsersPane::refreshHowdyUi()
{
    howdy_cfg = HowdyAdmin::loadHowdyConfig();
    if (!howdy_cfg.installed || !howdy_enabled_toggle)
    {
        return;
    }
    updating_ui = true;
    howdy_enabled_toggle->setChecked(!howdy_cfg.disabled);

    video_devices = HowdyAdmin::enumerateVideoDevices();
    howdy_device_combo->clear();
    for (const auto& d : video_devices)
    {
        const QString lbl = d.name.isEmpty() ? d.path : QStringLiteral("%1 (%2)").arg(d.path, d.name);
        howdy_device_combo->addItem(lbl, d.path);
    }
    if (!howdy_cfg.devicePath.isEmpty() && HowdyAdmin::isValidVideoDevicePath(howdy_cfg.devicePath) &&
        howdy_device_combo->findData(howdy_cfg.devicePath) < 0)
    {
        howdy_device_combo->addItem(howdy_cfg.devicePath, howdy_cfg.devicePath);
    }
    const int dIdx = howdy_device_combo->findData(howdy_cfg.devicePath);
    if (dIdx >= 0) howdy_device_combo->setCurrentIndex(dIdx);

    howdy_settings_summary->setText(
        QStringLiteral("Certainty %1 \u00B7 Timeout %2s \u00B7 Dark %3")
            .arg(howdy_cfg.certainty, 0, 'f', 1)
            .arg(howdy_cfg.timeout)
            .arg(howdy_cfg.darkThreshold));
    updating_ui = false;
    rebuildHowdyModelsList();
}

void UsersPane::rebuildHowdyModelsList()
{
    if (!howdy_models_layout || selected_index < 0 || selected_index >= accounts.size())
    {
        return;
    }
    clearLayout(howdy_models_layout);
    const auto& acc = accounts[selected_index];
    howdy_models = HowdyAdmin::loadHowdyModelsForUser(acc.username);
    howdy_clear_btn->setEnabled(!howdy_models.isEmpty() && howdy_proc == nullptr);

    const QString mutedCss = SettingsUI::cssRgba(SettingsUI::mutedTextColor(palette()));
    if (howdy_models.isEmpty())
    {
        auto* empty = new QLabel(QStringLiteral("No face models enrolled for %1.").arg(acc.username));
        empty->setStyleSheet(QStringLiteral("color: %1; font-size: 12px;").arg(mutedCss));
        howdy_models_layout->addWidget(empty);
        return;
    }

    for (const auto& m : howdy_models)
    {
        auto* row = new QWidget;
        auto* rl = new QHBoxLayout(row);
        rl->setContentsMargins(0, 2, 0, 2);
        auto* lbl = new QLabel(QStringLiteral("#%1  <b>%2</b>  <span style='color:%3;'>\u00B7  %4</span>")
                                   .arg(m.id)
                                   .arg(m.label.toHtmlEscaped(), mutedCss, formatHowdyTimestamp(m.createdEpoch)),
            row);
        rl->addWidget(lbl, 1);
        auto* rmBtn = new QPushButton(QStringLiteral("Remove"), row);
        rmBtn->setEnabled(howdy_proc == nullptr);
        const int id = m.id;
        const QString name = m.label;
        connect(rmBtn, &QPushButton::clicked, this, [this, id, name]() { removeHowdyFace(id, name); });
        rl->addWidget(rmBtn);
        howdy_models_layout->addWidget(row);
    }
}

void UsersPane::applyHowdyDevice()
{
    const QString dev = howdy_device_combo->currentData().toString();
    if (!HowdyAdmin::isValidVideoDevicePath(dev))
    {
        showError({false, QStringLiteral("Invalid camera device path"), dev, -1, {},
            QStringLiteral("Expected a path like /dev/video0.")});
        return;
    }
    runHowdyCommand(QStringLiteral("Updating Howdy camera device\u2026"),
        {QStringLiteral("set"), QStringLiteral("device_path"), dev});
}

void UsersPane::openHowdySettingsDialog()
{
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Howdy Recognition Settings"));
    dlg.setMinimumWidth(380);
    auto* lay = new QVBoxLayout(&dlg);
    auto* form = new QFormLayout;

    auto* certSpin = new QDoubleSpinBox(&dlg);
    certSpin->setRange(1.0, 10.0);
    certSpin->setSingleStep(0.1);
    certSpin->setValue(howdy_cfg.certainty);

    auto* timeoutSpin = new QSpinBox(&dlg);
    timeoutSpin->setRange(1, 30);
    timeoutSpin->setSuffix(QStringLiteral(" s"));
    timeoutSpin->setValue(howdy_cfg.timeout);

    auto* darkSpin = new QSpinBox(&dlg);
    darkSpin->setRange(1, 100);
    darkSpin->setValue(howdy_cfg.darkThreshold);

    auto* noticeChk = new QCheckBox(QStringLiteral("Show detection notice"), &dlg);
    noticeChk->setChecked(howdy_cfg.detectionNotice);
    auto* sshChk = new QCheckBox(QStringLiteral("Skip Howdy on SSH sessions"), &dlg);
    sshChk->setChecked(howdy_cfg.abortIfSsh);
    auto* lidChk = new QCheckBox(QStringLiteral("Skip Howdy when laptop lid is closed"), &dlg);
    lidChk->setChecked(howdy_cfg.abortIfLidClosed);

    form->addRow(QStringLiteral("Certainty (lower = stricter):"), certSpin);
    form->addRow(QStringLiteral("Timeout:"), timeoutSpin);
    form->addRow(QStringLiteral("Darkness threshold:"), darkSpin);
    form->addRow(QString(), noticeChk);
    form->addRow(QString(), sshChk);
    form->addRow(QString(), lidChk);
    lay->addLayout(form);

    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    connect(box, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    lay->addWidget(box);

    if (dlg.exec() != QDialog::Accepted) return;

    QVector<QStringList> batch;
    if (qAbs(certSpin->value() - howdy_cfg.certainty) > 0.01)
    {
        batch.append({QStringLiteral("set"), QStringLiteral("certainty"), QString::number(certSpin->value(), 'f', 1)});
    }
    if (timeoutSpin->value() != howdy_cfg.timeout)
    {
        batch.append({QStringLiteral("set"), QStringLiteral("timeout"), QString::number(timeoutSpin->value())});
    }
    if (darkSpin->value() != howdy_cfg.darkThreshold)
    {
        batch.append({QStringLiteral("set"), QStringLiteral("dark_threshold"), QString::number(darkSpin->value())});
    }
    if (noticeChk->isChecked() != howdy_cfg.detectionNotice)
    {
        batch.append({QStringLiteral("set"), QStringLiteral("detection_notice"),
            noticeChk->isChecked() ? QStringLiteral("true") : QStringLiteral("false")});
    }
    if (sshChk->isChecked() != howdy_cfg.abortIfSsh)
    {
        batch.append({QStringLiteral("set"), QStringLiteral("abort_if_ssh"),
            sshChk->isChecked() ? QStringLiteral("true") : QStringLiteral("false")});
    }
    if (lidChk->isChecked() != howdy_cfg.abortIfLidClosed)
    {
        batch.append({QStringLiteral("set"), QStringLiteral("abort_if_lid_closed"),
            lidChk->isChecked() ? QStringLiteral("true") : QStringLiteral("false")});
    }
    if (!batch.isEmpty())
    {
        runHowdyBatch(QStringLiteral("Updating Howdy settings\u2026"), batch);
    }
}

void UsersPane::enrollHowdyFace()
{
    if (selected_index < 0 || selected_index >= accounts.size() || howdy_proc != nullptr) return;
    const auto& acc = accounts[selected_index];
    if (!UsersAdmin::isValidUsername(acc.username))
    {
        showError({false, QStringLiteral("Invalid username"), acc.username, -1, {},
            QStringLiteral("Cannot enroll face for an invalid username.")});
        return;
    }
    bool ok = false;
    const QString raw = QInputDialog::getText(this, QStringLiteral("Enroll Face"),
        QStringLiteral("Enter a label for %1's face model (e.g. Glasses, Desk):").arg(acc.username),
        QLineEdit::Normal, QStringLiteral("Face %1").arg(howdy_models.size() + 1), &ok);
    if (!ok) return;
    const QString label = HowdyAdmin::sanitizeHowdyLabel(raw);
    if (label.isEmpty()) return;

    clearError();
    const QStringList howdyArgs = {QStringLiteral("-U"), acc.username, QStringLiteral("-y"), QStringLiteral("add"), label};
    const QStringList pkexecArgs = buildHowdyPkexecArgs(howdyArgs);
    if (pkexecArgs.isEmpty())
    {
        showError({false, QStringLiteral("Howdy not available"), QString(), -1, {},
            QStringLiteral("Trusted /usr/bin/howdy or /usr/bin/python3 helper not found.")});
        return;
    }
    const QString cmdLine = QStringLiteral("/usr/bin/pkexec ") + pkexecArgs.join(QLatin1Char(' '));

    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Enroll Face"));
    dlg.setMinimumWidth(460);
    auto* lay = new QVBoxLayout(&dlg);
    lay->setSpacing(10);

    auto* statusLbl = new QLabel(
        QStringLiteral("Authorize as administrator, then look straight into the camera."), &dlg);
    statusLbl->setWordWrap(true);
    QFont sf = SettingsUI::adjustedFont(statusLbl->font(), 2);
    sf.setBold(true);
    statusLbl->setFont(sf);
    lay->addWidget(statusLbl);

    auto* bar = new QProgressBar(&dlg);
    bar->setRange(0, 0);
    bar->setTextVisible(false);
    bar->setFixedHeight(8);
    lay->addWidget(bar);

    auto* logEdit = new QPlainTextEdit(&dlg);
    logEdit->setReadOnly(true);
    logEdit->setMaximumBlockCount(5000);
    logEdit->setMinimumHeight(140);
    logEdit->setFont(QFont(QStringLiteral("monospace"), 9));
    lay->addWidget(logEdit);

    auto* btnRow = new QHBoxLayout;
    auto* copyBtn = new QPushButton(QStringLiteral("Copy Error Report"), &dlg);
    copyBtn->setVisible(false);
    btnRow->addWidget(copyBtn);
    btnRow->addStretch(1);
    auto* actionBtn = new QPushButton(QStringLiteral("Cancel"), &dlg);
    btnRow->addWidget(actionBtn);
    lay->addLayout(btnRow);

    QByteArray outAccum;
    QByteArray errAccum;
    bool finished = false;
    QString errReport;

    auto* proc = new QProcess(&dlg);
    proc->setChildProcessModifier([]() { ::setsid(); });
    howdy_proc = proc;

    auto handleText = [statusLbl, logEdit](const QString& text, bool isErr) {
        if (text.isEmpty()) return;
        for (const QString& line : text.split(QRegularExpression(QStringLiteral("[\r\n]+")), Qt::SkipEmptyParts))
        {
            logEdit->appendPlainText(isErr ? (QStringLiteral("[stderr] ") + line) : line);
            const QString lower = line.toLower();
            if (lower.contains(QStringLiteral("look straight into the camera")))
            {
                statusLbl->setText(QStringLiteral("Look straight into the camera now\u2026"));
                statusLbl->setStyleSheet(QStringLiteral("color: #007aff;"));
            }
            else if (lower.contains(QStringLiteral("adding face model")) ||
                     lower.contains(QStringLiteral("using default label")))
            {
                statusLbl->setText(QStringLiteral("Starting camera \u2014 please look straight into the camera\u2026"));
            }
        }
    };

    connect(proc, &QProcess::readyReadStandardOutput, &dlg, [proc, &outAccum, handleText]() {
        const QByteArray chunk = proc->readAllStandardOutput();
        outAccum.append(chunk);
        handleText(QString::fromUtf8(chunk), false);
    });
    connect(proc, &QProcess::readyReadStandardError, &dlg, [proc, &errAccum, handleText]() {
        const QByteArray chunk = proc->readAllStandardError();
        errAccum.append(chunk);
        handleText(QString::fromUtf8(chunk), true);
    });
    connect(proc, &QProcess::errorOccurred, &dlg,
        [this, proc, bar, statusLbl, actionBtn, copyBtn, &finished, &errReport, cmdLine](QProcess::ProcessError pe) {
            if (pe == QProcess::FailedToStart && !finished)
            {
                finished = true;
                if (howdy_proc == proc) howdy_proc = nullptr;
                bar->setRange(0, 100);
                bar->setValue(100);
                statusLbl->setText(QStringLiteral("Failed to launch pkexec."));
                statusLbl->setStyleSheet(QStringLiteral("color: #ff3b30;"));
                actionBtn->setText(QStringLiteral("Close"));
                copyBtn->setVisible(true);
                UsersAdmin::AdminOpResult res{false, QStringLiteral("Howdy face enrollment failed to start"), cmdLine,
                    -1, {}, proc->errorString()};
                errReport = QStringLiteral("Title: %1\nCommand: %2\nExit code: %3\n\nstderr:\n%4")
                                .arg(res.title, res.command)
                                .arg(res.exitCode)
                                .arg(res.stderrText);
                showError(res);
                refreshHowdyUi();
            }
        });
    connect(proc, &QProcess::finished, &dlg,
        [this, proc, bar, statusLbl, actionBtn, copyBtn, &outAccum, &errAccum, &finished, &errReport, handleText, cmdLine](
            int exitCode, QProcess::ExitStatus status) {
            const QByteArray tailOut = proc->readAllStandardOutput();
            const QByteArray tailErr = proc->readAllStandardError();
            outAccum.append(tailOut);
            errAccum.append(tailErr);
            handleText(QString::fromUtf8(tailOut), false);
            handleText(QString::fromUtf8(tailErr), true);
            finished = true;
            howdy_proc = nullptr;

            const QString outStr = QString::fromUtf8(outAccum).trimmed();
            const QString errStr = QString::fromUtf8(errAccum).trimmed();
            bar->setRange(0, 100);
            bar->setValue(100);

            if (status == QProcess::NormalExit && exitCode == 0)
            {
                statusLbl->setText(QStringLiteral("Face model added!"));
                statusLbl->setStyleSheet(QStringLiteral("color: #34c759;"));
                actionBtn->setText(QStringLiteral("Done"));
                refreshHowdyUi();
                return;
            }

            statusLbl->setText(QStringLiteral("Face enrollment failed."));
            statusLbl->setStyleSheet(QStringLiteral("color: #ff3b30;"));
            actionBtn->setText(QStringLiteral("Close"));
            copyBtn->setVisible(true);
            UsersAdmin::AdminOpResult res{false, QStringLiteral("Howdy face enrollment failed"), cmdLine, exitCode,
                outStr, errStr};
            errReport = QStringLiteral("Title: %1\nCommand: %2\nExit code: %3\n\nstderr:\n%4\n\nstdout:\n%5")
                            .arg(res.title, res.command)
                            .arg(res.exitCode)
                            .arg(res.stderrText, res.stdoutText);
            showError(res);
            refreshHowdyUi();
        });

    connect(copyBtn, &QPushButton::clicked, &dlg, [copyBtn, &errReport]() {
        QApplication::clipboard()->setText(errReport);
        copyBtn->setText(QStringLiteral("Copied!"));
    });
    connect(actionBtn, &QPushButton::clicked, &dlg, [&dlg, proc, &finished]() {
        if (!finished && proc->state() != QProcess::NotRunning)
        {
            proc->terminate();
            if (!proc->waitForFinished(1500)) proc->kill();
        }
        dlg.accept();
    });

    logEdit->appendPlainText(QStringLiteral("$ ") + cmdLine);
    QTimer::singleShot(0, &dlg, [proc, pkexecArgs]() {
        proc->start(QStringLiteral("/usr/bin/pkexec"), pkexecArgs);
    });
    dlg.exec();
    if (howdy_proc == proc)
    {
        howdy_proc = nullptr;
    }
}

void UsersPane::removeHowdyFace(int modelId, const QString& label)
{
    if (selected_index < 0 || selected_index >= accounts.size()) return;
    const auto& acc = accounts[selected_index];
    if (!UsersAdmin::isValidUsername(acc.username)) return;
    QMessageBox box(this);
    box.setIcon(QMessageBox::Question);
    box.setTextFormat(Qt::PlainText);
    box.setWindowTitle(QStringLiteral("Remove Face Model"));
    box.setText(QStringLiteral("Remove face model #%1 (%2) for %3?").arg(modelId).arg(label, acc.username));
    box.setStandardButtons(QMessageBox::Yes | QMessageBox::Cancel);
    box.setDefaultButton(QMessageBox::Cancel);
    if (box.exec() != QMessageBox::Yes)
    {
        return;
    }
    runHowdyCommand(QStringLiteral("Removing face model\u2026"),
        {QStringLiteral("-U"), acc.username, QStringLiteral("-y"), QStringLiteral("remove"), QString::number(modelId)});
}

void UsersPane::clearHowdyFaces()
{
    if (selected_index < 0 || selected_index >= accounts.size()) return;
    const auto& acc = accounts[selected_index];
    if (!UsersAdmin::isValidUsername(acc.username)) return;
    QMessageBox box(this);
    box.setIcon(QMessageBox::Question);
    box.setTextFormat(Qt::PlainText);
    box.setWindowTitle(QStringLiteral("Clear All Face Models"));
    box.setText(QStringLiteral("Remove all enrolled face models for %1?").arg(acc.username));
    box.setStandardButtons(QMessageBox::Yes | QMessageBox::Cancel);
    box.setDefaultButton(QMessageBox::Cancel);
    if (box.exec() != QMessageBox::Yes)
    {
        return;
    }
    runHowdyCommand(QStringLiteral("Clearing face models\u2026"),
        {QStringLiteral("-U"), acc.username, QStringLiteral("-y"), QStringLiteral("clear")});
}

void UsersPane::runHowdyCommand(const QString& statusText, const QStringList& args)
{
    runHowdyBatch(statusText, {args});
}

void UsersPane::runHowdyBatch(const QString& statusText, const QVector<QStringList>& argSets)
{
    if (howdy_proc || argSets.isEmpty()) return;
    for (const QStringList& candidate : argSets)
    {
        if (!candidate.isEmpty() && candidate[0] == QLatin1String("set"))
        {
            if (candidate.size() < 3 || !HowdyAdmin::isAllowedHowdySettingKey(candidate[1]))
            {
                showError({false, QStringLiteral("Blocked disallowed Howdy setting"),
                    candidate.join(QLatin1Char(' ')), -1, {},
                    QStringLiteral("The requested Howdy configuration key is not permitted.")});
                return;
            }
            if (candidate[1] == QLatin1String("device_path") &&
                !HowdyAdmin::isValidVideoDevicePath(candidate[2]))
            {
                showError({false, QStringLiteral("Invalid camera device path"),
                    candidate[2], -1, {}, QStringLiteral("Expected a path like /dev/video0.")});
                return;
            }
        }
    }
    clearError();
    howdy_queue = argSets;
    howdy_current_title = statusText;
    howdy_live_log->clear();
    howdy_live_log->setVisible(true);
    howdy_status_label->setText(statusText);
    howdy_status_label->setVisible(true);
    howdy_enroll_btn->setEnabled(false);
    howdy_clear_btn->setEnabled(false);

    const QStringList args = howdy_queue.takeFirst();
    const QStringList pkexecArgs = buildHowdyPkexecArgs(args);
    if (pkexecArgs.isEmpty())
    {
        howdy_queue.clear();
        howdy_status_label->setVisible(false);
        howdy_enroll_btn->setEnabled(true);
        showError({false, QStringLiteral("Howdy not available"), QString(), -1, {},
            QStringLiteral("Trusted /usr/bin/howdy or /usr/bin/python3 helper not found.")});
        refreshHowdyUi();
        return;
    }
    howdy_current_cmd = QStringLiteral("/usr/bin/pkexec ") + pkexecArgs.join(QLatin1Char(' '));
    howdy_stdout.clear();
    howdy_stderr.clear();

    auto* proc = new QProcess(this);
    proc->setChildProcessModifier([]() { ::setsid(); });
    howdy_proc = proc;
    connect(proc, &QProcess::readyReadStandardOutput, this, [this, proc]() {
        const QByteArray chunk = proc->readAllStandardOutput();
        howdy_stdout.append(chunk);
        howdy_live_log->appendPlainText(QString::fromUtf8(chunk).trimmed());
    });
    connect(proc, &QProcess::readyReadStandardError, this, [this, proc]() {
        const QByteArray chunk = proc->readAllStandardError();
        howdy_stderr.append(chunk);
        howdy_live_log->appendPlainText(QStringLiteral("[stderr] ") + QString::fromUtf8(chunk).trimmed());
    });
    connect(proc, &QProcess::errorOccurred, this, [this, proc](QProcess::ProcessError pe) {
        if (pe == QProcess::FailedToStart && howdy_proc == proc)
        {
            const QString cmd = howdy_current_cmd;
            howdy_queue.clear();
            howdy_proc = nullptr;
            howdy_status_label->setVisible(false);
            howdy_enroll_btn->setEnabled(true);
            showError({false, QStringLiteral("Howdy command failed to start"), cmd, -1, {}, proc->errorString()});
            proc->deleteLater();
            refreshHowdyUi();
        }
    });
    connect(proc, &QProcess::finished, this, [this, proc](int exitCode, QProcess::ExitStatus status) {
        howdy_stdout.append(proc->readAllStandardOutput());
        howdy_stderr.append(proc->readAllStandardError());
        const QString cmd = howdy_current_cmd;
        const QString outStr = QString::fromUtf8(howdy_stdout).trimmed();
        const QString errStr = QString::fromUtf8(howdy_stderr).trimmed();
        howdy_proc = nullptr;
        proc->deleteLater();

        if (status != QProcess::NormalExit || exitCode != 0)
        {
            howdy_queue.clear();
            howdy_status_label->setVisible(false);
            howdy_enroll_btn->setEnabled(true);
            showError({false, QStringLiteral("Howdy command failed"), cmd, exitCode, outStr, errStr});
            refreshHowdyUi();
            return;
        }

        if (!howdy_queue.isEmpty())
        {
            const auto remaining = howdy_queue;
            howdy_queue.clear();
            runHowdyBatch(howdy_current_title, remaining);
            return;
        }

        howdy_status_label->setText(QStringLiteral("Done."));
        howdy_enroll_btn->setEnabled(true);
        refreshHowdyUi();
    });
    proc->start(QStringLiteral("/usr/bin/pkexec"), pkexecArgs);
}

void UsersPane::showError(const UsersAdmin::AdminOpResult& res)
{
    last_error = res;
    error_title->setText(res.title.isEmpty() ? QStringLiteral("Action failed") : res.title);
    error_cmd->setText(res.command.isEmpty()
                           ? QString()
                           : QStringLiteral("$ %1  (exit %2)").arg(res.command).arg(res.exitCode));
    error_cmd->setVisible(!res.command.isEmpty());

    QString details;
    if (!res.stderrText.isEmpty()) details += QStringLiteral("stderr:\n") + res.stderrText;
    if (!res.stdoutText.isEmpty())
    {
        if (!details.isEmpty()) details += QStringLiteral("\n\n");
        details += QStringLiteral("stdout:\n") + res.stdoutText;
    }
    error_output->setPlainText(details.isEmpty() ? QStringLiteral("(no diagnostic output)") : details);
    error_card->setVisible(true);
}

void UsersPane::clearError()
{
    last_error = {};
    if (error_card) error_card->setVisible(false);
}

void UsersPane::copyErrorReport()
{
    const QString report = QStringLiteral("Title: %1\nCommand: %2\nExit code: %3\n\n%4")
                               .arg(last_error.title, last_error.command)
                               .arg(last_error.exitCode)
                               .arg(error_output->toPlainText());
    QApplication::clipboard()->setText(report);
    if (copy_error_btn)
    {
        copy_error_btn->setText(QStringLiteral("Copied!"));
        QTimer::singleShot(1500, this, [this]() {
            if (copy_error_btn) copy_error_btn->setText(QStringLiteral("Copy Error Report"));
        });
    }
}
