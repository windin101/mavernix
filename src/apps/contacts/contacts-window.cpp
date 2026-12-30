#include "contacts-window.hpp"
#include "google-token.hpp"

#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QProcess>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSplitter>
#include <QUrl>
#include <QVBoxLayout>

namespace
{

QString segmentStyle(bool active, const QString& accentHex)
{
    if (active)
    {
        return QStringLiteral(
                   "QPushButton { background-color: %1; color: white; border: none; border-radius: 6px; "
                   "padding: 5px 10px; font-weight: 600; }")
            .arg(accentHex);
    }
    return QStringLiteral(
        "QPushButton { background-color: palette(base); border: 1px solid palette(midlight); border-radius: 6px; "
        "padding: 5px 10px; }");
}

QFrame* makeSectionCard(QWidget* parent)
{
    auto* frame = new QFrame(parent);
    frame->setFrameShape(QFrame::StyledPanel);
    frame->setStyleSheet(QStringLiteral(
        "QFrame { background-color: palette(base); border: 1px solid rgba(128, 128, 128, 0.22); "
        "border-radius: 10px; }"));
    return frame;
}

} // namespace

ContactsWindow::ContactsWindow(QWidget* parent)
    : QMainWindow(parent), m_client(this), m_accentHex(resolveMavernixAccentHex())
{
    setWindowTitle(QStringLiteral("Contacts"));
    resize(880, 580);
    setMinimumSize(720, 460);

    setupUi();

    connect(&m_client, &ContactsClient::dataChanged, this, [this]() {
        rebuildList();
        if (!m_client.isEnabled() && m_client.contacts().isEmpty())
        {
            showEmptyState(QStringLiteral("Google Contacts Not Connected"),
                           QStringLiteral("Sign in with Google in Internet Accounts to view your contacts."), true);
        }
    });
    connect(&m_client, &ContactsClient::statusChanged, this, [this](const QString& msg) {
        m_statusLabel->setStyleSheet(QStringLiteral("color: palette(mid); font-size: 12px;"));
        m_statusLabel->setText(msg);
    });
    connect(&m_client, &ContactsClient::errorOccurred, this, [this](const QString& msg) {
        m_statusLabel->setStyleSheet(QStringLiteral("color: #ff3b30; font-size: 12px;"));
        m_statusLabel->setText(msg);
        if (!m_client.isEnabled())
        {
            showEmptyState(QStringLiteral("Google Contacts Unavailable"), msg, true);
        }
    });
    connect(&m_client, &ContactsClient::loadingChanged, this, [this](bool loading) {
        m_refreshBtn->setEnabled(!loading);
        m_refreshBtn->setText(loading ? QStringLiteral("Syncing…") : QStringLiteral("Refresh"));
    });

    m_client.refresh();
}

void ContactsWindow::setupUi()
{
    auto* splitter = new QSplitter(Qt::Horizontal, this);
    splitter->setChildrenCollapsible(false);

    // --- Left sidebar ---
    auto* sidebar = new QWidget(splitter);
    sidebar->setMinimumWidth(240);
    sidebar->setMaximumWidth(340);
    auto* sideLayout = new QVBoxLayout(sidebar);
    sideLayout->setContentsMargins(12, 12, 12, 12);
    sideLayout->setSpacing(10);

    auto* segRow = new QHBoxLayout();
    segRow->setSpacing(6);
    m_allBtn = new QPushButton(QStringLiteral("All Contacts"), sidebar);
    m_starredBtn = new QPushButton(QStringLiteral("Starred ★"), sidebar);
    m_allBtn->setStyleSheet(segmentStyle(true, m_accentHex));
    m_starredBtn->setStyleSheet(segmentStyle(false, m_accentHex));
    connect(m_allBtn, &QPushButton::clicked, this, [this]() { setStarredFilter(false); });
    connect(m_starredBtn, &QPushButton::clicked, this, [this]() { setStarredFilter(true); });
    segRow->addWidget(m_allBtn, 1);
    segRow->addWidget(m_starredBtn, 1);
    sideLayout->addLayout(segRow);

    m_searchEdit = new QLineEdit(sidebar);
    m_searchEdit->setPlaceholderText(QStringLiteral("Search contacts"));
    m_searchEdit->setClearButtonEnabled(true);
    connect(m_searchEdit, &QLineEdit::textChanged, this, &ContactsWindow::rebuildList);
    sideLayout->addWidget(m_searchEdit);

    m_listWidget = new QListWidget(sidebar);
    m_listWidget->setFrameShape(QFrame::NoFrame);
    m_listWidget->setStyleSheet(
        QStringLiteral("QListWidget { outline: 0; background-color: palette(base); border-radius: 8px; padding: 4px; }"
                       "QListWidget::item { padding: 7px 10px; border-radius: 6px; color: palette(text); }"
                       "QListWidget::item:hover:!selected { background-color: rgba(128, 128, 128, 0.12); }"
                       "QListWidget::item:selected { background-color: %1; color: white; }")
            .arg(m_accentHex));
    connect(m_listWidget, &QListWidget::currentItemChanged, this,
            [this](QListWidgetItem* current, QListWidgetItem*) {
                if (!current)
                {
                    return;
                }
                const QString resId = current->data(Qt::UserRole).toString();
                for (const auto& contact : m_client.contacts())
                {
                    if (contact.resourceId == resId)
                    {
                        showContactDetail(contact);
                        break;
                    }
                }
            });
    sideLayout->addWidget(m_listWidget, 1);

    auto* bottomRow = new QHBoxLayout();
    bottomRow->setSpacing(6);
    m_refreshBtn = new QPushButton(QStringLiteral("Refresh"), sidebar);
    connect(m_refreshBtn, &QPushButton::clicked, &m_client, &ContactsClient::refresh);
    auto* webBtn = new QPushButton(QStringLiteral("Google Contacts"), sidebar);
    connect(webBtn, &QPushButton::clicked, this, []() {
        QDesktopServices::openUrl(QUrl(QStringLiteral("https://contacts.google.com")));
    });
    bottomRow->addWidget(m_refreshBtn);
    bottomRow->addWidget(webBtn);
    sideLayout->addLayout(bottomRow);

    // --- Right detail card ---
    auto* rightPane = new QWidget(splitter);
    auto* rightOuter = new QVBoxLayout(rightPane);
    rightOuter->setContentsMargins(0, 0, 0, 8);
    rightOuter->setSpacing(4);

    m_scrollArea = new QScrollArea(rightPane);
    m_scrollArea->setWidgetResizable(true);
    m_scrollArea->setFrameShape(QFrame::NoFrame);
    rightOuter->addWidget(m_scrollArea, 1);

    m_statusLabel = new QLabel(QStringLiteral("Loading contacts…"), rightPane);
    m_statusLabel->setContentsMargins(24, 0, 24, 2);
    m_statusLabel->setStyleSheet(QStringLiteral("color: palette(mid); font-size: 12px;"));
    rightOuter->addWidget(m_statusLabel);

    splitter->addWidget(sidebar);
    splitter->addWidget(rightPane);
    splitter->setStretchFactor(0, 0);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({270, 610});

    setCentralWidget(splitter);
    showEmptyState(QStringLiteral("No Contact Selected"),
                   QStringLiteral("Select a contact from the list to view details."), false);
}

void ContactsWindow::setStarredFilter(bool starredOnly)
{
    m_starredOnly = starredOnly;
    m_allBtn->setStyleSheet(segmentStyle(!starredOnly, m_accentHex));
    m_starredBtn->setStyleSheet(segmentStyle(starredOnly, m_accentHex));
    rebuildList();
}

void ContactsWindow::rebuildList()
{
    const auto filtered = ContactsApiUtil::filterContacts(m_client.contacts(), m_searchEdit->text(), m_starredOnly);

    const QSignalBlocker blocker(m_listWidget);
    m_listWidget->clear();
    int restoreRow = -1;

    for (int i = 0; i < filtered.size(); ++i)
    {
        const auto& c = filtered.at(i);
        const QString secondary = !c.emails.isEmpty() ? c.emails.first()
                                                      : (!c.phones.isEmpty() ? c.phones.first() : c.organization);
        QString label = c.starred ? (c.name + QStringLiteral("  \u2605")) : c.name;
        if (!secondary.isEmpty() && secondary != c.name)
        {
            label += QLatin1Char('\n') + secondary;
        }
        auto* item = new QListWidgetItem(label, m_listWidget);
        item->setData(Qt::UserRole, c.resourceId);
        if (!m_activeResourceId.isEmpty() && c.resourceId == m_activeResourceId)
        {
            restoreRow = i;
        }
    }

    if (filtered.isEmpty())
    {
        m_activeResourceId.clear();
        if (m_client.isEnabled())
        {
            showEmptyState(QStringLiteral("No Matches"),
                           QStringLiteral("No contacts match the current filter."), false);
        }
        return;
    }

    const int targetRow = (restoreRow >= 0) ? restoreRow : 0;
    m_listWidget->setCurrentRow(targetRow);
    showContactDetail(filtered.at(targetRow));
}

void ContactsWindow::resetDetailContainer()
{
    if (QWidget* old = m_scrollArea->takeWidget())
    {
        old->deleteLater();
    }
    m_detailContainer = new QWidget(m_scrollArea);
    m_detailLayout = new QVBoxLayout(m_detailContainer);
    m_detailLayout->setContentsMargins(24, 22, 24, 22);
    m_detailLayout->setSpacing(14);
    m_scrollArea->setWidget(m_detailContainer);
}

void ContactsWindow::showEmptyState(const QString& title, const QString& subtitle, bool showAccountsButton)
{
    resetDetailContainer();
    m_detailLayout->addStretch();

    auto* titleLabel = new QLabel(title, m_detailContainer);
    titleLabel->setAlignment(Qt::AlignCenter);
    titleLabel->setStyleSheet(QStringLiteral("font-size: 18px; font-weight: 600;"));
    m_detailLayout->addWidget(titleLabel);

    auto* subLabel = new QLabel(subtitle, m_detailContainer);
    subLabel->setAlignment(Qt::AlignCenter);
    subLabel->setWordWrap(true);
    subLabel->setStyleSheet(QStringLiteral("color: palette(mid); font-size: 13px;"));
    m_detailLayout->addWidget(subLabel);

    if (showAccountsButton)
    {
        auto* btn = new QPushButton(QStringLiteral("Open Internet Accounts…"), m_detailContainer);
        connect(btn, &QPushButton::clicked, this, []() {
            QProcess::startDetached(QStringLiteral("mavernix-settings"), {QStringLiteral("accounts")});
        });
        m_detailLayout->addWidget(btn, 0, Qt::AlignCenter);
    }

    m_detailLayout->addStretch();
}

QPixmap ContactsWindow::renderCircularAvatar(const QPixmap& photo, const QString& initials, const QString& colorHex,
                                             int size)
{
    QPixmap out(size, size);
    out.fill(Qt::transparent);

    QPainter painter(&out);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);

    QPainterPath clip;
    clip.addEllipse(0, 0, size, size);
    painter.setClipPath(clip);

    if (!photo.isNull())
    {
        const QPixmap scaled = photo.scaled(size, size, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
        const int sx = (scaled.width() - size) / 2;
        const int sy = (scaled.height() - size) / 2;
        painter.drawPixmap(0, 0, scaled, sx, sy, size, size);
    }
    else
    {
        painter.fillRect(0, 0, size, size, QColor(colorHex));
        QFont f = painter.font();
        f.setPixelSize(size * 38 / 100);
        f.setWeight(QFont::Bold);
        painter.setFont(f);
        painter.setPen(Qt::white);
        painter.drawText(QRect(0, 0, size, size), Qt::AlignCenter, initials);
    }
    return out;
}

void ContactsWindow::copyToClipboard(const QString& text, const QString& label)
{
    if (QClipboard* cb = QApplication::clipboard())
    {
        cb->setText(text);
    }
    m_statusLabel->setStyleSheet(QStringLiteral("color: palette(mid); font-size: 12px;"));
    m_statusLabel->setText(QStringLiteral("Copied %1 to clipboard.").arg(label));
}

void ContactsWindow::showContactDetail(const ContactsApiUtil::ContactDetail& contact)
{
    m_activeResourceId = contact.resourceId;
    resetDetailContainer();

    // --- Header ---
    auto* headerRow = new QHBoxLayout();
    headerRow->setSpacing(16);

    auto* avatarLabel = new QLabel(m_detailContainer);
    avatarLabel->setFixedSize(64, 64);
    avatarLabel->setPixmap(renderCircularAvatar(QPixmap(), contact.initials, contact.color, 64));
    headerRow->addWidget(avatarLabel);

    if (!contact.photoUrl.isEmpty())
    {
        const QString expectedId = contact.resourceId;
        const QString initials = contact.initials;
        const QString colorHex = contact.color;
        QPointer<QLabel> safeAvatar(avatarLabel);
        m_client.fetchPhoto(contact.photoUrl, [this, safeAvatar, expectedId, initials, colorHex](const QPixmap& pix) {
            if (!safeAvatar || pix.isNull() || m_activeResourceId != expectedId)
            {
                return;
            }
            safeAvatar->setPixmap(renderCircularAvatar(pix, initials, colorHex, 64));
        });
    }

    auto* nameCol = new QVBoxLayout();
    nameCol->setSpacing(3);
    nameCol->addStretch();
    const QString displayTitle = contact.starred ? (contact.name + QStringLiteral("  \u2605")) : contact.name;
    auto* nameLabel = new QLabel(displayTitle, m_detailContainer);
    nameLabel->setWordWrap(true);
    nameLabel->setStyleSheet(QStringLiteral("font-size: 24px; font-weight: 700;"));
    nameCol->addWidget(nameLabel);

    QStringList orgParts;
    if (!contact.jobTitle.isEmpty())
    {
        orgParts.append(contact.jobTitle);
    }
    if (!contact.organization.isEmpty())
    {
        orgParts.append(contact.organization);
    }
    if (!orgParts.isEmpty())
    {
        auto* orgLabel = new QLabel(orgParts.join(QStringLiteral(" \u00B7 ")), m_detailContainer);
        orgLabel->setStyleSheet(QStringLiteral("color: palette(mid); font-size: 13px;"));
        nameCol->addWidget(orgLabel);
    }
    nameCol->addStretch();
    headerRow->addLayout(nameCol, 1);
    m_detailLayout->addLayout(headerRow);

    // --- Quick actions ---
    auto* actionsRow = new QHBoxLayout();
    actionsRow->setSpacing(8);

    const QString primaryEmail = contact.emails.isEmpty() ? QString() : contact.emails.first();
    const QString primaryPhone = contact.phones.isEmpty() ? QString() : contact.phones.first();

    auto* mailBtn = new QPushButton(QStringLiteral("Mail"), m_detailContainer);
    mailBtn->setEnabled(!primaryEmail.isEmpty());
    connect(mailBtn, &QPushButton::clicked, this, [primaryEmail]() {
        const QUrl mailUrl = buildSafeMailtoUrl(primaryEmail);
        if (mailUrl.isValid())
        {
            QDesktopServices::openUrl(mailUrl);
        }
    });
    actionsRow->addWidget(mailBtn);

    auto* copyEmailBtn = new QPushButton(QStringLiteral("Copy Email"), m_detailContainer);
    copyEmailBtn->setEnabled(!primaryEmail.isEmpty());
    connect(copyEmailBtn, &QPushButton::clicked, this, [this, primaryEmail]() {
        copyToClipboard(primaryEmail, QStringLiteral("email"));
    });
    actionsRow->addWidget(copyEmailBtn);

    auto* copyPhoneBtn = new QPushButton(QStringLiteral("Copy Phone"), m_detailContainer);
    copyPhoneBtn->setEnabled(!primaryPhone.isEmpty());
    connect(copyPhoneBtn, &QPushButton::clicked, this, [this, primaryPhone]() {
        copyToClipboard(primaryPhone, QStringLiteral("phone number"));
    });
    actionsRow->addWidget(copyPhoneBtn);

    auto* editBtn = new QPushButton(QStringLiteral("Edit in Google"), m_detailContainer);
    editBtn->setEnabled(!contact.webUrl.isEmpty());
    const QString webUrl = contact.webUrl;
    connect(editBtn, &QPushButton::clicked, this, [webUrl]() {
        const QUrl u(webUrl);
        if (isSafeHttpUrl(u))
        {
            QDesktopServices::openUrl(u);
        }
    });
    actionsRow->addWidget(editBtn);
    actionsRow->addStretch();
    m_detailLayout->addLayout(actionsRow);

    auto addFieldSection = [this](const QString& heading, const QStringList& values, bool isEmail, bool copyable) {
        if (values.isEmpty())
        {
            return;
        }
        auto* card = makeSectionCard(m_detailContainer);
        auto* cardLayout = new QVBoxLayout(card);
        cardLayout->setContentsMargins(14, 10, 14, 10);
        cardLayout->setSpacing(6);

        auto* headLabel = new QLabel(heading.toUpper(), card);
        headLabel->setStyleSheet(QStringLiteral(
            "font-size: 11px; font-weight: 600; color: palette(mid); border: none; background: transparent;"));
        cardLayout->addWidget(headLabel);

        for (const QString& val : values)
        {
            auto* row = new QHBoxLayout();
            row->setSpacing(8);
            auto* text = new QLabel(val, card);
            text->setTextInteractionFlags(Qt::TextSelectableByMouse);
            text->setWordWrap(true);
            text->setStyleSheet(QStringLiteral("border: none; background: transparent; font-size: 13px;"));
            row->addWidget(text, 1);

            if (isEmail)
            {
                auto* sendBtn = new QPushButton(QStringLiteral("Mail"), card);
                connect(sendBtn, &QPushButton::clicked, this, [val]() {
                    const QUrl mailUrl = buildSafeMailtoUrl(val);
                    if (mailUrl.isValid())
                    {
                        QDesktopServices::openUrl(mailUrl);
                    }
                });
                row->addWidget(sendBtn);
            }
            if (copyable)
            {
                auto* copyBtn = new QPushButton(QStringLiteral("Copy"), card);
                connect(copyBtn, &QPushButton::clicked, this, [this, val, heading]() {
                    copyToClipboard(val, heading.toLower());
                });
                row->addWidget(copyBtn);
            }
            cardLayout->addLayout(row);
        }
        m_detailLayout->addWidget(card);
    };

    addFieldSection(QStringLiteral("Phone"), contact.phones, false, true);
    addFieldSection(QStringLiteral("Email"), contact.emails, true, true);
    if (!contact.birthday.isEmpty())
    {
        addFieldSection(QStringLiteral("Birthday"), {contact.birthday}, false, false);
    }
    addFieldSection(QStringLiteral("Address"), contact.addresses, false, true);
    if (!contact.notes.isEmpty())
    {
        addFieldSection(QStringLiteral("Notes"), {contact.notes}, false, false);
    }

    m_detailLayout->addStretch();
}
