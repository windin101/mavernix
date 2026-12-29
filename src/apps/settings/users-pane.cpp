#include "users-pane.hpp"

#include <grp.h>
#include <pwd.h>
#include <unistd.h>

#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QProcess>
#include <QPushButton>
#include <QVBoxLayout>
#include <vector>

#include "choices.hpp"
#include "pane-parts.hpp"

static QPixmap roundAvatar(const QPixmap& source, int size)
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
    painter.end();
    return out;
}

UsersPane::UsersPane(Choices& choices, QWidget* parent) : QWidget(parent), choices(choices)
{
    const QVariantMap words = choices.configTable(QStringLiteral("settings")).value(QStringLiteral("words")).toMap();
    const auto word = [&words](const char* key, const char* fallback) {
        return words.value(QLatin1String(key), QString::fromUtf8(fallback)).toString();
    };

    loadUserInfo();

    auto* form = new QFormLayout(this);
    form->setLabelAlignment(Qt::AlignRight | Qt::AlignTop);
    form->setFormAlignment(Qt::AlignHCenter | Qt::AlignTop);
    form->setVerticalSpacing(14);

    // Avatar row.
    avatar_label = new QLabel;
    avatar_label->setFixedSize(72, 72);

    auto* choose_btn = new QPushButton(word("users_choose_picture", "Choose Picture…"));
    remove_picture_btn = new QPushButton(word("users_remove_picture", "Remove Picture"));
    connect(choose_btn, &QPushButton::clicked, this, &UsersPane::choosePicture);
    connect(remove_picture_btn, &QPushButton::clicked, this, &UsersPane::removePicture);

    auto* avatar_buttons = new QHBoxLayout;
    avatar_buttons->addWidget(choose_btn);
    avatar_buttons->addWidget(remove_picture_btn);
    avatar_buttons->addStretch();

    avatar_note = new QLabel;
    avatar_note->setFont(scaled_font(avatar_note->font(), 0.85));
    avatar_note->setEnabled(false);

    auto* avatar_meta = new QVBoxLayout;
    avatar_meta->setSpacing(6);
    avatar_meta->addLayout(avatar_buttons);
    avatar_meta->addWidget(avatar_note);
    avatar_meta->addStretch();

    auto* avatar_row = new QHBoxLayout;
    avatar_row->setSpacing(14);
    avatar_row->addWidget(avatar_label);
    avatar_row->addLayout(avatar_meta);
    auto* avatar_box = new QWidget;
    avatar_box->setLayout(avatar_row);
    form->addRow(word("users_picture", "Picture:"), avatar_box);

    // Full Name row.
    full_name_edit = new QLineEdit(full_name);
    full_name_edit->setMinimumWidth(220);
    apply_name_btn = new QPushButton(word("users_apply", "Apply"));
    apply_name_btn->setEnabled(false);
    connect(full_name_edit, &QLineEdit::textChanged, this, &UsersPane::updateNameButton);
    connect(apply_name_btn, &QPushButton::clicked, this, &UsersPane::applyFullName);

    auto* name_row = new QHBoxLayout;
    name_row->addWidget(full_name_edit);
    name_row->addWidget(apply_name_btn);
    name_row->addStretch();
    auto* name_box = new QWidget;
    name_box->setLayout(name_row);
    form->addRow(word("users_full_name", "Full name:"), name_box);

    // Read-only account info.
    form->addRow(word("users_username", "User name:"), new QLabel(username));
    form->addRow(word("users_account_type", "Account type:"), new QLabel(account_type));
    form->addRow(word("users_home", "Home folder:"), new QLabel(home_dir));
    form->addRow(word("users_shell", "Login shell:"), new QLabel(login_shell));

    problem_label = new QLabel;
    problem_label->setWordWrap(true);
    form->addRow(QString(), problem_label);

    auto* login_items_btn = new QPushButton(word("users_login_items", "Login Items…"));
    connect(login_items_btn, &QPushButton::clicked, this, [this]() { emit openPaneRequested(QStringLiteral("startup")); });
    form->addRow(QString(), login_items_btn);

    refreshAvatar();
}

void UsersPane::loadUserInfo()
{
    struct passwd* pw = getpwuid(getuid());
    if (pw != nullptr)
    {
        username = QString::fromLocal8Bit(pw->pw_name);
        const QString gecos = QString::fromLocal8Bit(pw->pw_gecos);
        full_name = gecos.section(QLatin1Char(','), 0, 0);
        home_dir = QString::fromLocal8Bit(pw->pw_dir);
        login_shell = QString::fromLocal8Bit(pw->pw_shell);

        bool is_admin = false;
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
                    is_admin = true;
                    break;
                }
            }
        }
        account_type = is_admin ? QStringLiteral("Administrator") : QStringLiteral("Standard");
    }
    else
    {
        username = qEnvironmentVariable("USER");
        home_dir = QDir::homePath();
        account_type = QStringLiteral("Standard");
    }
}

void UsersPane::refreshAvatar()
{
    const QString face = home_dir + QStringLiteral("/.face");
    const QStringList candidates = {
        face,
        home_dir + QStringLiteral("/.face.icon"),
        QStringLiteral("/var/lib/AccountsService/icons/") + username,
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
        raw = fallback.pixmap(144, 144);
    }
    avatar_label->setPixmap(roundAvatar(raw, 72));
    remove_picture_btn->setEnabled(QFile::exists(face));
}

void UsersPane::choosePicture()
{
    problem_label->clear();
    const QString picked = QFileDialog::getOpenFileName(
        this, QStringLiteral("Choose User Picture"), home_dir,
        QStringLiteral("Images (*.png *.jpg *.jpeg *.webp *.bmp *.gif)"));
    if (picked.isEmpty())
    {
        return;
    }

    QImage img(picked);
    if (img.isNull())
    {
        problem_label->setText(QStringLiteral("Could not load the selected image."));
        return;
    }

    const int side = qMin(img.width(), img.height());
    const QImage cropped = img.copy((img.width() - side) / 2, (img.height() - side) / 2, side, side);
    const QImage scaled = cropped.scaled(256, 256, Qt::KeepAspectRatio, Qt::SmoothTransformation);

    const QString face = home_dir + QStringLiteral("/.face");
    if (!scaled.save(face, "PNG"))
    {
        problem_label->setText(QStringLiteral("Could not save %1.").arg(face));
        return;
    }

    avatar_note->setText(QStringLiteral("Saved to ~/.face. Lock Screen updates on next reload or login."));
    refreshAvatar();
}

void UsersPane::removePicture()
{
    problem_label->clear();
    const QString face = home_dir + QStringLiteral("/.face");
    if (QFile::exists(face) && !QFile::remove(face))
    {
        problem_label->setText(QStringLiteral("Could not remove %1.").arg(face));
        return;
    }
    avatar_note->setText(QStringLiteral("Removed ~/.face. Lock Screen updates on next reload or login."));
    refreshAvatar();
}

void UsersPane::updateNameButton()
{
    const QString text = full_name_edit->text().trimmed();
    const bool valid = !text.contains(QLatin1Char(':')) && !text.contains(QLatin1Char(',')) &&
                       !text.contains(QLatin1Char('\n')) && !text.contains(QLatin1Char('\r'));
    apply_name_btn->setEnabled(valid && text != full_name);
}

void UsersPane::applyFullName()
{
    const QString next = full_name_edit->text().trimmed();
    if (next == full_name || username.isEmpty())
    {
        return;
    }
    problem_label->clear();
    apply_name_btn->setEnabled(false);

    auto* proc = new QProcess(this);
    connect(proc, &QProcess::finished, this, [this, proc, next](int exitCode, QProcess::ExitStatus status) {
        proc->deleteLater();
        if (status == QProcess::NormalExit && exitCode == 0)
        {
            full_name = next;
            avatar_note->setText(QStringLiteral("Full name updated. Menu bar updates on next reload or login."));
        }
        else
        {
            const QString err = QString::fromUtf8(proc->readAllStandardError()).trimmed();
            problem_label->setText(err.isEmpty() ? QStringLiteral("Could not update full name.") : err);
        }
        updateNameButton();
    });
    proc->start(QStringLiteral("pkexec"), {QStringLiteral("usermod"), QStringLiteral("-c"), next, username});
}
