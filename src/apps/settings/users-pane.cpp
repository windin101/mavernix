#include "users-pane.hpp"

#include <grp.h>
#include <pwd.h>
#include <unistd.h>

#include <QDir>
#include <QFile>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QProcess>
#include <QPushButton>
#include <QVBoxLayout>
#include <vector>

#include "avatar-picker.hpp"
#include "choices.hpp"
#include "pane-parts.hpp"
#include "settings-controls.hpp"

static QPixmap roundAvatarPixmap(const QPixmap& source, int size)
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

static bool isAdminUser(const struct passwd* pw)
{
    if (pw == nullptr)
    {
        return false;
    }
    int ngroups = 16;
    std::vector<gid_t> groups(ngroups);
    if (getgrouplist(pw->pw_name, pw->pw_gid, groups.data(), &ngroups) == -1)
    {
        groups.resize(ngroups);
        getgrouplist(pw->pw_name, pw->pw_gid, groups.data(), &ngroups);
    }
    for (int i = 0; i < ngroups; i++)
    {
        struct group* gr = getgrgid(groups[i]);
        if (gr != nullptr)
        {
            const QString gname = QString::fromLocal8Bit(gr->gr_name);
            if (gname == QLatin1String("wheel") || gname == QLatin1String("sudo"))
            {
                return true;
            }
        }
    }
    return false;
}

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

    loadAccounts();

    setFixedWidth(intro_width_px);
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(12);

    // --- Top Profile Hero Card ----------------------------------------------
    auto* hero_card = new SettingsUI::SettingsCard(this);
    auto* hero_host = new QWidget;
    auto* header = new QHBoxLayout(hero_host);
    header->setContentsMargins(0, 0, 0, 0);
    header->setSpacing(14);

    avatar_button = new AvatarButton(80);
    connect(avatar_button, &QPushButton::clicked, this, &UsersPane::openAvatarPicker);
    header->addWidget(avatar_button);

    auto* header_text = new QVBoxLayout;
    header_text->setSpacing(3);
    header_text->addStretch();
    display_name_label = new QLabel;
    QFont name_font = SettingsUI::adjustedFont(display_name_label->font(), 4);
    name_font.setBold(true);
    display_name_label->setFont(name_font);
    header_text->addWidget(display_name_label);

    account_subtitle = new QLabel;
    account_subtitle->setStyleSheet(
        QStringLiteral("color: %1;").arg(SettingsUI::cssRgba(SettingsUI::mutedTextColor(palette()))));
    header_text->addWidget(account_subtitle);

    avatar_note = new QLabel;
    avatar_note->setFont(scaled_font(avatar_note->font(), small_words_scale));
    avatar_note->setStyleSheet(
        QStringLiteral("color: %1;").arg(SettingsUI::cssRgba(SettingsUI::mutedTextColor(palette()))));
    avatar_note->setWordWrap(true);
    header_text->addWidget(avatar_note);
    header_text->addStretch();
    header->addLayout(header_text, 1);

    login_items_btn = new QPushButton(word("users_login_items", "Login Items…"));
    connect(login_items_btn, &QPushButton::clicked, this, [this]() { emit openPaneRequested(QStringLiteral("startup")); });
    header->addWidget(login_items_btn, 0, Qt::AlignVCenter);

    hero_card->addCustomWidget(hero_host, 18, 16);
    root->addWidget(hero_card);

    // --- Section: Account Details -------------------------------------------
    root->addWidget(SettingsUI::makeSectionHeading(word("users_details_heading", "Account Details")));
    auto* details_card = new SettingsUI::SettingsCard(this);

    full_name_edit = new QLineEdit;
    full_name_edit->setFixedWidth(210);
    apply_name_btn = new QPushButton(word("users_apply", "Apply"));
    apply_name_btn->setEnabled(false);
    connect(full_name_edit, &QLineEdit::textChanged, this, &UsersPane::updateNameButton);
    connect(apply_name_btn, &QPushButton::clicked, this, &UsersPane::applyFullName);

    auto* name_wrap = new QWidget;
    auto* name_row = new QHBoxLayout(name_wrap);
    name_row->setContentsMargins(0, 0, 0, 0);
    name_row->setSpacing(6);
    name_row->addWidget(full_name_edit);
    name_row->addWidget(apply_name_btn);
    details_card->addRow(word("users_full_name", "Full name"), name_wrap);

    username_value = new QLabel;
    account_type_value = new QLabel;
    home_value = new QLabel;
    home_value->setTextInteractionFlags(Qt::TextSelectableByMouse);
    shell_value = new QLabel;

    details_card->addRow(word("users_username", "User name"), username_value);
    details_card->addRow(word("users_account_type", "Account type"), account_type_value);
    details_card->addRow(word("users_home", "Home folder"), home_value);
    details_card->addRow(word("users_shell", "Login shell"), shell_value);
    root->addWidget(details_card);

    problem_label = new QLabel;
    problem_label->setWordWrap(true);
    problem_label->setFont(scaled_font(problem_label->font(), small_words_scale));
    root->addWidget(problem_label);

    // --- Section: Users -----------------------------------------------------
    root->addWidget(SettingsUI::makeSectionHeading(word("users_list_heading", "Users")));
    auto* users_card = new SettingsUI::SettingsCard(this);
    user_list = new QListWidget;
    user_list->setFixedHeight(accounts.size() > 1 ? 112 : 56);
    user_list->setIconSize(QSize(32, 32));
    user_list->setSpacing(2);
    for (const AccountInfo& acc : accounts)
    {
        const QString title = acc.full_name.isEmpty() ? acc.username : acc.full_name;
        const QString label = title + QLatin1Char('\n') + acc.account_type;
        auto* item = new QListWidgetItem(QIcon(avatarForAccount(acc, 32)), label, user_list);
        item->setSizeHint(QSize(intro_width_px - 40, 44));
    }
    users_card->addCustomWidget(user_list, 10, 8);
    root->addWidget(users_card);

    connect(user_list, &QListWidget::currentRowChanged, this, &UsersPane::showAccount);
    if (!accounts.isEmpty())
    {
        user_list->setCurrentRow(0);
    }
}

void UsersPane::loadAccounts()
{
    accounts.clear();
    const uid_t my_uid = getuid();

    AccountInfo current;
    struct passwd* pw = getpwuid(my_uid);
    if (pw != nullptr)
    {
        current.username = QString::fromLocal8Bit(pw->pw_name);
        current.full_name = QString::fromLocal8Bit(pw->pw_gecos).section(QLatin1Char(','), 0, 0);
        current.home_dir = QString::fromLocal8Bit(pw->pw_dir);
        current.login_shell = QString::fromLocal8Bit(pw->pw_shell);
        current.account_type = isAdminUser(pw) ? QStringLiteral("Administrator") : QStringLiteral("Standard");
        current.is_current = true;
    }
    else
    {
        current.username = qEnvironmentVariable("USER");
        current.home_dir = QDir::homePath();
        current.account_type = QStringLiteral("Standard");
        current.is_current = true;
    }
    accounts.append(current);

    setpwent();
    while (struct passwd* entry = getpwent())
    {
        if (entry->pw_uid < 1000 || entry->pw_uid >= 65534 || entry->pw_uid == my_uid)
        {
            continue;
        }
        AccountInfo other;
        other.username = QString::fromLocal8Bit(entry->pw_name);
        other.full_name = QString::fromLocal8Bit(entry->pw_gecos).section(QLatin1Char(','), 0, 0);
        other.home_dir = QString::fromLocal8Bit(entry->pw_dir);
        other.login_shell = QString::fromLocal8Bit(entry->pw_shell);
        other.account_type = isAdminUser(entry) ? QStringLiteral("Administrator") : QStringLiteral("Standard");
        other.is_current = false;
        accounts.append(other);
    }
    endpwent();
}

void UsersPane::showAccount(int index)
{
    if (index < 0 || index >= accounts.size())
    {
        return;
    }
    selected_index = index;
    const AccountInfo& acc = accounts[index];

    const QString display = acc.full_name.isEmpty() ? acc.username : acc.full_name;
    display_name_label->setText(display);
    account_subtitle->setText(acc.account_type + (acc.is_current ? QStringLiteral("  ·  Current User") : QString()));
    avatar_button->setEditable(acc.is_current);
    avatar_button->setEnabled(acc.is_current);
    avatar_button->setAvatarPixmap(avatarForAccount(acc, 80));
    avatar_note->setText(acc.is_current ? QStringLiteral("Click your picture to choose an avatar or photo.")
                                        : QStringLiteral("Sign in as this user to edit their settings."));

    full_name_edit->setText(acc.full_name);
    full_name_edit->setEnabled(acc.is_current);
    username_value->setText(acc.username);
    account_type_value->setText(acc.account_type);
    home_value->setText(acc.home_dir);
    shell_value->setText(acc.login_shell);
    login_items_btn->setEnabled(acc.is_current);
    problem_label->clear();
    updateNameButton();
}

QPixmap UsersPane::avatarForAccount(const AccountInfo& account, int size) const
{
    const QStringList candidates = {
        account.home_dir + QStringLiteral("/.face"),
        account.home_dir + QStringLiteral("/.face.icon"),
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
    if (accounts.isEmpty())
    {
        return;
    }
    const AccountInfo& current = accounts[0];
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
    if (selected_index != 0 || accounts.isEmpty())
    {
        return;
    }
    problem_label->clear();
    const AccountInfo& current = accounts[0];
    const QString face = current.home_dir + QStringLiteral("/.face");
    const QString initial_name = current.full_name.isEmpty() ? current.username : current.full_name;

    AvatarPickerDialog dialog(initial_name, face, this);
    if (dialog.exec() != QDialog::Accepted)
    {
        return;
    }

    if (dialog.removeRequested())
    {
        if (QFile::exists(face) && !QFile::remove(face))
        {
            problem_label->setText(QStringLiteral("Could not remove %1.").arg(face));
            return;
        }
        avatar_note->setText(QStringLiteral("Removed ~/.face. Lock Screen updates on next reload or login."));
        QProcess::startDetached(QStringLiteral("mavernix-sync-greeter"), {});
        refreshCurrentAvatar();
        return;
    }

    const QImage img = dialog.selectedImage();
    if (img.isNull())
    {
        problem_label->setText(QStringLiteral("No image was selected."));
        return;
    }
    if (!img.save(face, "PNG"))
    {
        problem_label->setText(QStringLiteral("Could not save %1.").arg(face));
        return;
    }

    avatar_note->setText(QStringLiteral("Saved to ~/.face. Lock Screen updates on next reload or login."));
    QProcess::startDetached(QStringLiteral("mavernix-sync-greeter"), {});
    refreshCurrentAvatar();
}

void UsersPane::updateNameButton()
{
    if (selected_index != 0 || accounts.isEmpty())
    {
        apply_name_btn->setEnabled(false);
        return;
    }
    const QString text = full_name_edit->text().trimmed();
    const bool valid = !text.contains(QLatin1Char(':')) && !text.contains(QLatin1Char(',')) &&
                       !text.contains(QLatin1Char('\n')) && !text.contains(QLatin1Char('\r'));
    apply_name_btn->setEnabled(valid && text != accounts[0].full_name);
}

void UsersPane::applyFullName()
{
    if (selected_index != 0 || accounts.isEmpty())
    {
        return;
    }
    const QString next = full_name_edit->text().trimmed();
    const QString uname = accounts[0].username;
    static const QRegularExpression kUserRe(QStringLiteral("^[a-z_][a-z0-9_-]*\\$?$"));
    const bool validName = next.size() <= 128 &&
                           !next.contains(QLatin1Char(':')) &&
                           !next.contains(QLatin1Char(',')) &&
                           !next.contains(QLatin1Char('\n')) &&
                           !next.contains(QLatin1Char('\r'));
    if (!validName || next == accounts[0].full_name || !kUserRe.match(uname).hasMatch())
    {
        return;
    }
    if (getpwuid(getuid()) == nullptr)
    {
        problem_label->setText(QStringLiteral("Could not verify current user identity."));
        return;
    }
    problem_label->clear();
    apply_name_btn->setEnabled(false);

    auto* proc = new QProcess(this);
    connect(proc, &QProcess::finished, this, [this, proc, next](int exitCode, QProcess::ExitStatus status) {
        proc->deleteLater();
        if (status == QProcess::NormalExit && exitCode == 0)
        {
            accounts[0].full_name = next;
            const QString title = next.isEmpty() ? accounts[0].username : next;
            if (QListWidgetItem* item = user_list->item(0))
            {
                item->setText(title + QLatin1Char('\n') + accounts[0].account_type);
            }
            if (selected_index == 0)
            {
                display_name_label->setText(title);
            }
            avatar_note->setText(QStringLiteral("Full name updated. Menu bar updates on next reload or login."));
        }
        else
        {
            const QString err = QString::fromUtf8(proc->readAllStandardError()).trimmed();
            problem_label->setText(err.isEmpty() ? QStringLiteral("Could not update full name.") : err);
        }
        updateNameButton();
    });
    const QString absUsermod = QStringLiteral("/usr/sbin/usermod");
    const QString usermodBin = QFile::exists(absUsermod) ? absUsermod : QStringLiteral("usermod");
    proc->start(QStringLiteral("pkexec"), {usermodBin, QStringLiteral("-c"), next, QStringLiteral("--"), uname});
}
