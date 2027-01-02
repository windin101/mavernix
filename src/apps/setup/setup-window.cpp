#include "setup-window.hpp"

#include "google-account.hpp"
#include "google-token.hpp"

#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QLocale>
#include <QTextStream>
#include <QFrame>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QLabel>
#include <QLinearGradient>
#include <QMessageBox>
#include <QPainter>
#include <QPixmap>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QScreen>
#include <QStackedWidget>
#include <QVBoxLayout>

namespace
{

struct AccentDef
{
    const char* name;
    const char* label;
    const char* hex;
};

constexpr AccentDef kAccents[] = {
    {"blue", "Blue", "#007aff"},       {"purple", "Purple", "#953d96"},
    {"pink", "Pink", "#f74f9e"},       {"red", "Red", "#e0383e"},
    {"orange", "Orange", "#f7821b"},   {"yellow", "Yellow", "#d69800"},
    {"green", "Green", "#62ba46"},     {"graphite", "Graphite", "#8e8e93"},
};

QString hexForAccentName(const QString& name)
{
    for (const auto& def : kAccents)
    {
        if (name.compare(QLatin1String(def.name), Qt::CaseInsensitive) == 0)
        {
            return QLatin1String(def.hex);
        }
    }
    return QStringLiteral("#007aff");
}

QString prettyThemeName(const QString& base)
{
    const QStringList parts = base.split(QLatin1Char('-'), Qt::SkipEmptyParts);
    QStringList out;
    for (QString p : parts)
    {
        if (!p.isEmpty())
        {
            p[0] = p[0].toUpper();
            out.append(p);
        }
    }
    return out.join(QLatin1Char(' '));
}

QFrame* makeCard(QWidget* parent)
{
    auto* frame = new QFrame(parent);
    frame->setFrameShape(QFrame::StyledPanel);
    frame->setStyleSheet(QStringLiteral(
        "QFrame { background-color: palette(base); border: 1px solid rgba(128, 128, 128, 0.22); "
        "border-radius: 12px; }"
        "QFrame QLabel { border: none; background: transparent; }"
        "QFrame QCheckBox { border: none; background: transparent; }"
        "QFrame QRadioButton { border: none; background: transparent; }"));
    return frame;
}

QPixmap makeLogoBadge(int size, const QString& accentHex)
{
    const int dpr = 2;
    QPixmap pm(size * dpr, size * dpr);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);

    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    QLinearGradient grad(0, 0, size, size);
    const QColor base(accentHex);
    grad.setColorAt(0.0, base.lighter(120));
    grad.setColorAt(1.0, base.darker(115));
    p.setPen(Qt::NoPen);
    p.setBrush(grad);
    p.drawRoundedRect(QRectF(0, 0, size, size), size * 0.24, size * 0.24);

    QFont f = p.font();
    f.setPixelSize(size * 52 / 100);
    f.setWeight(QFont::Bold);
    p.setFont(f);
    p.setPen(Qt::white);
    p.drawText(QRect(0, 0, size, size), Qt::AlignCenter, QStringLiteral("M"));
    return pm;
}

QString accentButtonCss(const QString& accentHex)
{
    return QStringLiteral(
               "QPushButton { background-color: %1; color: white; border: none; border-radius: 8px; "
               "padding: 7px 18px; font-weight: 600; }"
               "QPushButton:disabled { opacity: 0.55; }")
        .arg(accentHex);
}

} // namespace

SetupWindow::SetupWindow(QWidget* parent)
    : QMainWindow(parent), m_google(new GoogleAccountManager(this)),
      m_mailInstaller(new MailcraftInstaller(this)),
      m_availableThemes(SetupStateUtil::availableDesktopThemes()),
      m_accentHex(resolveMavernixAccentHex())
{
    setWindowTitle(QStringLiteral("Setup Assistant"));
    resize(780, 590);
    setMinimumSize(700, 540);

    // Pre-populate current desktop theme, light/dark, and accent.
    const QString current = SetupStateUtil::currentDesktopName();
    if (current.endsWith(QStringLiteral("-dark")))
    {
        m_darkMode = true;
        m_selectedThemeBase = current.left(current.size() - 5);
    }
    else
    {
        m_darkMode = false;
        m_selectedThemeBase = current;
    }

    const QJsonObject plain = SetupStateUtil::loadJsonObject(SetupStateUtil::plainJsonPath());
    const QString existingAccent =
        plain.value(QStringLiteral("appearance")).toObject().value(QStringLiteral("accent")).toString().trimmed();
    m_accentName = existingAccent.isEmpty() ? QStringLiteral("blue") : existingAccent.toLower();
    m_accentHex = hexForAccentName(m_accentName);
    m_hasExistingWidgets = !plain.value(QStringLiteral("desktop_widgets"))
                                .toObject()
                                .value(QStringLiteral("items"))
                                .toArray()
                                .isEmpty();

    setupUi();
    applyAccentThemeStyles();
    goToPage(0);

    m_themeEngine = new AppThemeEngine(this);
    connect(m_themeEngine, &AppThemeEngine::themeChanged, this, [this](const AppThemeSpec& spec) {
        if (auto* app = qobject_cast<QApplication*>(QCoreApplication::instance()))
        {
            applyFinderIconTheme(spec.iconTheme);
            applyAppInterfaceFont(*app, spec);
            applyAppPalette(*app, spec);
        }
        if (spec.accent.isValid())
        {
            m_accentHex = spec.accent.name(QColor::HexRgb);
        }
        m_darkMode = spec.dark;
        applyAccentThemeStyles();
        update();
    });

    if (const QScreen* screen = QGuiApplication::primaryScreen())
    {
        const QRect avail = screen->availableGeometry();
        move(avail.center() - rect().center());
    }
}

void SetupWindow::setupUi()
{
    auto* central = new QWidget(this);
    auto* root = new QVBoxLayout(central);
    root->setContentsMargins(28, 18, 28, 18);
    root->setSpacing(14);

    // --- Step indicator bar ---
    auto* stepsRow = new QHBoxLayout();
    stepsRow->setSpacing(6);
    const QStringList stepNames = {
        QStringLiteral("Welcome"),  QStringLiteral("Appearance"),  QStringLiteral("Apps & Mail"),
        QStringLiteral("Google"),   QStringLiteral("Dock & Widgets"), QStringLiteral("Finish"),
    };
    for (int i = 0; i < stepNames.size(); ++i)
    {
        auto* lbl = new QLabel(QStringLiteral("%1. %2").arg(i + 1).arg(stepNames.at(i)), central);
        lbl->setAlignment(Qt::AlignCenter);
        lbl->setContentsMargins(6, 4, 6, 4);
        m_stepLabels.append(lbl);
        stepsRow->addWidget(lbl, 1);
    }
    root->addLayout(stepsRow);

    // --- Stacked pages ---
    m_stack = new QStackedWidget(central);
    m_stack->addWidget(buildWelcomePage());
    m_stack->addWidget(buildAppearancePage());
    m_stack->addWidget(buildAppsPage());
    m_stack->addWidget(buildGooglePage());
    m_stack->addWidget(buildDockWidgetsPage());
    m_stack->addWidget(buildSummaryPage());
    root->addWidget(m_stack, 1);

    // --- Bottom nav bar ---
    auto* navRow = new QHBoxLayout();
    m_skipBtn = new QPushButton(QStringLiteral("Skip Setup"), central);
    connect(m_skipBtn, &QPushButton::clicked, this, [this]() {
        if (m_stack->currentIndex() == 3)
        {
            goToPage(4);
            return;
        }
        const auto res = QMessageBox::question(
            this, QStringLiteral("Skip Setup Assistant"),
            QStringLiteral("Skip setup for now? You can run Setup Assistant anytime from Launchpad or Spotlight."),
            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
        if (res == QMessageBox::Yes)
        {
            if (m_browserCombo)
    {
        const QString pickedBrowser = m_browserCombo->currentData().toString();
        if (!pickedBrowser.isEmpty() && pickedBrowser != m_initialBrowserId)
        {
            QProcess::startDetached(QStringLiteral("xdg-settings"),
                                    {QStringLiteral("set"), QStringLiteral("default-web-browser"), pickedBrowser});
        }
    }

    SetupStateUtil::markSetupComplete();
            close();
        }
    });
    navRow->addWidget(m_skipBtn);
    navRow->addStretch();

    m_backBtn = new QPushButton(QStringLiteral("Back"), central);
    connect(m_backBtn, &QPushButton::clicked, this, [this]() {
        if (m_stack->currentIndex() > 0 && !m_applying)
        {
            goToPage(m_stack->currentIndex() - 1);
        }
    });
    navRow->addWidget(m_backBtn);

    m_nextBtn = new QPushButton(QStringLiteral("Continue"), central);
    connect(m_nextBtn, &QPushButton::clicked, this, [this]() {
        if (m_applying)
        {
            return;
        }
        if (m_stack->currentIndex() < m_stack->count() - 1)
        {
            goToPage(m_stack->currentIndex() + 1);
        }
        else
        {
            beginApply();
        }
    });
    navRow->addWidget(m_nextBtn);
    root->addLayout(navRow);

    setCentralWidget(central);
}

QWidget* SetupWindow::buildWelcomePage()
{
    auto* page = new QWidget;
    auto* layout = new QVBoxLayout(page);
    layout->setSpacing(14);
    layout->addStretch();

    auto* logo = new QLabel(page);
    logo->setAlignment(Qt::AlignCenter);
    logo->setPixmap(makeLogoBadge(76, m_accentHex));
    layout->addWidget(logo);

    auto* title = new QLabel(QStringLiteral("Welcome to Mavernix"), page);
    title->setAlignment(Qt::AlignCenter);
    title->setStyleSheet(QStringLiteral("font-size: 28px; font-weight: 700;"));
    layout->addWidget(title);

    auto* sub = new QLabel(
        QStringLiteral("This Setup Assistant helps you choose your look, pin companion apps, optionally install "
                       "MailCraft, connect your Google account, and configure your Dock and widgets."),
        page);
    sub->setAlignment(Qt::AlignCenter);
    sub->setWordWrap(true);
    sub->setMaximumWidth(520);
    sub->setStyleSheet(QStringLiteral("font-size: 14px; color: palette(mid);"));
    layout->addWidget(sub, 0, Qt::AlignHCenter);

    auto* note = new QLabel(QStringLiteral("Everything here can be changed later in System Settings."), page);
    note->setAlignment(Qt::AlignCenter);
    note->setStyleSheet(QStringLiteral("font-size: 12px; color: palette(mid);"));
    layout->addWidget(note);

    layout->addStretch();
    return page;
}

QWidget* SetupWindow::buildAppearancePage()
{
    auto* page = new QWidget;
    auto* layout = new QVBoxLayout(page);
    layout->setSpacing(14);

    auto* title = new QLabel(QStringLiteral("Choose Your Appearance"), page);
    title->setStyleSheet(QStringLiteral("font-size: 22px; font-weight: 700;"));
    layout->addWidget(title);

    auto* modeRow = new QHBoxLayout();
    auto* modeLabel = new QLabel(QStringLiteral("Mode:"), page);
    modeLabel->setStyleSheet(QStringLiteral("font-weight: 600;"));
    modeRow->addWidget(modeLabel);
    m_lightBtn = new QPushButton(QStringLiteral("Light"), page);
    m_darkBtn = new QPushButton(QStringLiteral("Dark"), page);
    connect(m_lightBtn, &QPushButton::clicked, this, [this]() {
        m_darkMode = false;
        applyAccentThemeStyles();
    });
    connect(m_darkBtn, &QPushButton::clicked, this, [this]() {
        m_darkMode = true;
        applyAccentThemeStyles();
    });
    modeRow->addWidget(m_lightBtn);
    modeRow->addWidget(m_darkBtn);
    modeRow->addStretch();
    layout->addLayout(modeRow);

    auto* themeCard = makeCard(page);
    auto* themeLayout = new QVBoxLayout(themeCard);
    themeLayout->setContentsMargins(16, 14, 16, 14);
    themeLayout->setSpacing(10);

    auto* themeLabel = new QLabel(QStringLiteral("Desktop Theme"), themeCard);
    themeLabel->setStyleSheet(QStringLiteral("font-weight: 600;"));
    themeLayout->addWidget(themeLabel);

    auto* grid = new QGridLayout();
    grid->setSpacing(8);
    QStringList bases;
    for (const QString& name : m_availableThemes)
    {
        const QString base = name.endsWith(QStringLiteral("-dark")) ? name.left(name.size() - 5) : name;
        if (!bases.contains(base))
        {
            bases.append(base);
        }
    }
    if (bases.isEmpty())
    {
        bases.append(QStringLiteral("big-sur"));
    }
    for (int i = 0; i < bases.size(); ++i)
    {
        const QString base = bases.at(i);
        auto* btn = new QPushButton(prettyThemeName(base), themeCard);
        btn->setProperty("themeBase", base);
        btn->setMinimumHeight(40);
        btn->setCursor(Qt::PointingHandCursor);
        connect(btn, &QPushButton::clicked, this, [this, base]() {
            m_selectedThemeBase = base;
            rebuildThemeButtons();
        });
        m_themeButtons.append(btn);
        grid->addWidget(btn, i / 3, i % 3);
    }
    themeLayout->addLayout(grid);
    layout->addWidget(themeCard);

    auto* accentCard = makeCard(page);
    auto* accentLayout = new QVBoxLayout(accentCard);
    accentLayout->setContentsMargins(16, 12, 16, 12);
    accentLayout->setSpacing(10);

    auto* accentLabel = new QLabel(QStringLiteral("Accent Color"), accentCard);
    accentLabel->setStyleSheet(QStringLiteral("font-weight: 600;"));
    accentLayout->addWidget(accentLabel);

    auto* dotsRow = new QHBoxLayout();
    dotsRow->setSpacing(12);
    for (const auto& def : kAccents)
    {
        auto* dot = new QPushButton(accentCard);
        dot->setFixedSize(28, 28);
        dot->setCursor(Qt::PointingHandCursor);
        dot->setToolTip(QLatin1String(def.label));
        dot->setProperty("accentName", QLatin1String(def.name));
        dot->setProperty("accentHex", QLatin1String(def.hex));
        const QString name = QLatin1String(def.name);
        const QString hex = QLatin1String(def.hex);
        connect(dot, &QPushButton::clicked, this, [this, name, hex]() {
            m_accentName = name;
            m_accentHex = hex;
            applyAccentThemeStyles();
        });
        m_accentButtons.append(dot);
        dotsRow->addWidget(dot);
    }
    dotsRow->addStretch();
    accentLayout->addLayout(dotsRow);
    layout->addWidget(accentCard);

    auto* importBtn = new QPushButton(QStringLiteral("Import real macOS assets (.dmg/.iso) with Theme Installer…"), page);
    connect(importBtn, &QPushButton::clicked, this,
            []() { QProcess::startDetached(QStringLiteral("mavernix-theme-installer"), {}); });
    layout->addWidget(importBtn, 0, Qt::AlignLeft);

    layout->addStretch();
    return page;
}

QWidget* SetupWindow::buildAppsPage()
{
    auto* page = new QWidget;
    auto* layout = new QVBoxLayout(page);
    layout->setSpacing(14);

    auto* title = new QLabel(QStringLiteral("Apps & Mail"), page);
    title->setStyleSheet(QStringLiteral("font-size: 22px; font-weight: 700;"));
    layout->addWidget(title);

    auto* sub = new QLabel(
        QStringLiteral("Choose which companion apps to pin to your Dock. Native apps work offline out of the box "
                       "and share your theme, accent color, and optional Google or Microsoft accounts."),
        page);
    sub->setWordWrap(true);
    sub->setStyleSheet(QStringLiteral("color: palette(mid);"));
    layout->addWidget(sub);

    auto* card = makeCard(page);
    auto* col = new QVBoxLayout(card);
    col->setContentsMargins(16, 14, 16, 14);
    col->setSpacing(10);

    m_calCheck = new QCheckBox(
        QStringLiteral("Calendar — Local \"On My Mac\" calendars plus optional Google & Microsoft sync"), card);
    m_remCheck = new QCheckBox(
        QStringLiteral("Reminders — Local lists plus optional Google Tasks & Microsoft To Do sync"), card);
    m_conCheck = new QCheckBox(
        QStringLiteral("Contacts — Local address book & vCard support plus optional Google & Microsoft sync"), card);
    m_notesCheck = new QCheckBox(
        QStringLiteral("Notes — Markdown notes stored locally or synced via Google Drive / OneDrive"), card);
    for (QCheckBox* box : {m_calCheck, m_remCheck, m_conCheck, m_notesCheck})
    {
        box->setChecked(true);
        col->addWidget(box);
    }

    auto* div = new QFrame(card);
    div->setFrameShape(QFrame::HLine);
    div->setStyleSheet(QStringLiteral("background-color: rgba(128, 128, 128, 0.25); border: none; max-height: 1px;"));
    col->addWidget(div);

    const bool mailInstalled = MailcraftInstaller::isInstalled();
    m_mailCheck = new QCheckBox(
        mailInstalled ? QStringLiteral("Mail (MailCraft) — Pin MailCraft to the Dock")
                      : QStringLiteral("Mail (MailCraft v0.46.0) — Install (verified HTTPS) & pin to the Dock"),
        card);
    m_mailCheck->setChecked(mailInstalled);
    col->addWidget(m_mailCheck);

    m_mailBadge = new QLabel(
        mailInstalled ? QStringLiteral("Already installed at ~/.local/bin/mailcraft (isolated keychain auth).")
                      : QStringLiteral("Downloads from GitHub Releases, verifies SHA-256 checksum and archive paths "
                                       "before extracting to ~/.local/."),
        card);
    m_mailBadge->setWordWrap(true);
    m_mailBadge->setContentsMargins(24, 0, 0, 0);
    m_mailBadge->setStyleSheet(mailInstalled ? QStringLiteral("color: #30d158; font-size: 12px;")
                                             : QStringLiteral("color: palette(mid); font-size: 12px;"));
    col->addWidget(m_mailBadge);

    layout->addWidget(card);

    // Language & Default Browser card
    auto* sysCard = makeCard(page);
    auto* sysLay = new QVBoxLayout(sysCard);
    sysLay->setContentsMargins(16, 12, 16, 12);
    sysLay->setSpacing(8);
    const QLocale sysLoc = QLocale::system();
    const QString langDesc = sysLoc.nativeLanguageName().isEmpty()
                                 ? sysLoc.name()
                                 : QStringLiteral("%1 (%2)").arg(sysLoc.nativeLanguageName(), sysLoc.name());
    auto* langLbl = new QLabel(QStringLiteral("<b>Language &amp; Region:</b> %1").arg(langDesc.toHtmlEscaped()), sysCard);
    sysLay->addWidget(langLbl);

    auto* brRow = new QHBoxLayout();
    auto* brLbl = new QLabel(QStringLiteral("Default Browser:"), sysCard);
    m_browserCombo = new QComboBox(sysCard);
    m_browserCombo->addItem(QStringLiteral("Keep current"), QString());
    {
        QProcess getBr;
        getBr.start(QStringLiteral("xdg-settings"), {QStringLiteral("get"), QStringLiteral("default-web-browser")});
        if (getBr.waitForFinished(1500) && getBr.exitCode() == 0)
        {
            m_initialBrowserId = QString::fromUtf8(getBr.readAllStandardOutput()).trimmed();
        }
        const QStringList appRoots = {
            QDir::homePath() + QStringLiteral("/.local/share/applications"),
            QStringLiteral("/usr/local/share/applications"),
            QStringLiteral("/usr/share/applications"),
        };
        QStringList seenIds;
        for (const QString& root : appRoots)
        {
            QDir d(root);
            if (!d.exists()) continue;
            for (const QFileInfo& fi : d.entryInfoList({QStringLiteral("*.desktop")}, QDir::Files | QDir::Readable))
            {
                if (seenIds.contains(fi.fileName())) continue;
                QFile f(fi.absoluteFilePath());
                if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) continue;
                const QString raw = QString::fromUtf8(f.read(64 * 1024));
                if (!raw.contains(QLatin1String("x-scheme-handler/http"))) continue;
                QString name;
                bool inEntry = false;
                bool noDisplay = false;
                for (const QString& ln : raw.split(QLatin1Char('\n')))
                {
                    const QString t = ln.trimmed();
                    if (t.startsWith(QLatin1Char('['))) { inEntry = (t == QLatin1String("[Desktop Entry]")); continue; }
                    if (!inEntry) continue;
                    if (t.startsWith(QLatin1String("Name=")) && name.isEmpty()) name = t.mid(5).trimmed();
                    else if (t.startsWith(QLatin1String("NoDisplay="))) noDisplay = t.mid(10).trimmed().compare(QLatin1String("true"), Qt::CaseInsensitive) == 0;
                }
                if (noDisplay || name.isEmpty()) continue;
                seenIds.append(fi.fileName());
                m_browserCombo->addItem(name, fi.fileName());
            }
        }
        if (!m_initialBrowserId.isEmpty())
        {
            const int idx = m_browserCombo->findData(m_initialBrowserId);
            if (idx >= 0) m_browserCombo->setCurrentIndex(idx);
        }
    }
    brRow->addWidget(brLbl);
    brRow->addWidget(m_browserCombo, 1);
    sysLay->addLayout(brRow);
    layout->addWidget(sysCard);

    layout->addStretch();
    return page;
}

QWidget* SetupWindow::buildGooglePage()
{
    auto* page = new QWidget;
    auto* layout = new QVBoxLayout(page);
    layout->setSpacing(14);

    auto* title = new QLabel(QStringLiteral("Internet Accounts (Optional)"), page);
    title->setStyleSheet(QStringLiteral("font-size: 22px; font-weight: 700;"));
    layout->addWidget(title);

    auto* sub = new QLabel(
        QStringLiteral("Calendar, Reminders, Contacts, and Notes work offline out of the box. "
                       "You can connect a Google or Microsoft account now or anytime later in "
                       "System Settings → Internet Accounts."),
        page);
    sub->setWordWrap(true);
    sub->setStyleSheet(QStringLiteral("color: palette(mid);"));
    layout->addWidget(sub);

    auto* card = makeCard(page);
    auto* col = new QVBoxLayout(card);
    col->setContentsMargins(18, 16, 18, 16);
    col->setSpacing(10);

    m_googleTitle = new QLabel(card);
    m_googleTitle->setStyleSheet(QStringLiteral("font-size: 16px; font-weight: 700;"));
    col->addWidget(m_googleTitle);

    m_googleSub = new QLabel(card);
    m_googleSub->setWordWrap(true);
    m_googleSub->setStyleSheet(QStringLiteral("color: palette(mid); font-size: 13px;"));
    col->addWidget(m_googleSub);

    auto* btnRow = new QHBoxLayout();
    auto* openAcctsBtn = new QPushButton(QStringLiteral("Open Internet Accounts…"), card);
    connect(openAcctsBtn, &QPushButton::clicked, this, []() {
        QProcess::startDetached(QStringLiteral("mavernix-settings"), {QStringLiteral("accounts")});
    });
    btnRow->addWidget(openAcctsBtn);

    m_googleAuthBtn = new QPushButton(QStringLiteral("Sign In with Google…"), card);
    connect(m_googleAuthBtn, &QPushButton::clicked, this, [this]() {
        if (m_google->isSignInInProgress())
        {
            m_google->cancelSignIn();
            return;
        }
        m_googleStatus->clear();
        m_google->startSignIn();
    });
    btnRow->addWidget(m_googleAuthBtn);
    btnRow->addStretch();
    col->addLayout(btnRow);

    m_googleStatus = new QLabel(card);
    m_googleStatus->setWordWrap(true);
    col->addWidget(m_googleStatus);

    m_googleAdvancedToggle = new QPushButton(QStringLiteral("▸ Advanced: Custom Google OAuth Client"), card);
    m_googleAdvancedToggle->setFlat(true);
    m_googleAdvancedToggle->setCheckable(true);
    m_googleAdvancedToggle->setStyleSheet(QStringLiteral("text-align: left; font-size: 12px; color: palette(mid);"));
    col->addWidget(m_googleAdvancedToggle);

    m_googleAdvancedBox = new QWidget(card);
    m_googleAdvancedBox->setVisible(false);
    auto* advLay = new QVBoxLayout(m_googleAdvancedBox);
    advLay->setContentsMargins(12, 4, 0, 0);
    advLay->setSpacing(6);

    m_googleImportBtn = new QPushButton(QStringLiteral("Import Client JSON…"), m_googleAdvancedBox);
    connect(m_googleImportBtn, &QPushButton::clicked, this, [this]() {
        const QString startDir = QDir::homePath() + QStringLiteral("/Downloads");
        const QString path = QFileDialog::getOpenFileName(
            this, QStringLiteral("Select Google Desktop OAuth Client JSON"),
            QDir(startDir).exists() ? startDir : QDir::homePath(), QStringLiteral("JSON files (*.json)"));
        if (path.isEmpty())
        {
            return;
        }
        QString err;
        if (!m_google->importClientJsonFile(path, err))
        {
            m_googleStatus->setStyleSheet(QStringLiteral("color: #ff3b30; font-size: 12px;"));
            m_googleStatus->setText(err);
            return;
        }
        m_googleStatus->setStyleSheet(QStringLiteral("color: #30d158; font-size: 12px;"));
        m_googleStatus->setText(QStringLiteral("Client JSON imported (mode 600). Click Sign In with Google…"));
        refreshGoogleCard();
    });
    advLay->addWidget(m_googleImportBtn, 0, Qt::AlignLeft);

    auto* tip = new QLabel(
        QStringLiteral("Tip: In Google Cloud Console, create a Desktop OAuth client with Drive, Calendar, Tasks, "
                       "and People APIs enabled and publish the consent screen to Production."),
        m_googleAdvancedBox);
    tip->setWordWrap(true);
    tip->setStyleSheet(QStringLiteral("font-size: 12px; color: palette(mid);"));
    advLay->addWidget(tip);
    col->addWidget(m_googleAdvancedBox);

    connect(m_googleAdvancedToggle, &QPushButton::toggled, this, [this](bool on) {
        m_googleAdvancedToggle->setText(on ? QStringLiteral("▾ Advanced: Custom Google OAuth Client")
                                           : QStringLiteral("▸ Advanced: Custom Google OAuth Client"));
        m_googleAdvancedBox->setVisible(on);
    });

    layout->addWidget(card);

    connect(m_google, &GoogleAccountManager::stateChanged, this, &SetupWindow::refreshGoogleCard);
    connect(m_google, &GoogleAccountManager::signInProgressChanged, this,
            [this](bool busy, const QString& status) {
                if (!status.isEmpty())
                {
                    m_googleStatus->setStyleSheet(QStringLiteral("color: %1; font-size: 12px;").arg(m_accentHex));
                    m_googleStatus->setText(status);
                }
                if (!busy && m_google->isSignedIn())
                {
                    m_googleStatus->setStyleSheet(QStringLiteral("color: #30d158; font-size: 12px;"));
                    m_googleStatus->setText(QStringLiteral("Signed in successfully."));
                }
                refreshGoogleCard();
            });
    connect(m_google, &GoogleAccountManager::errorOccurred, this, [this](const QString& msg) {
        m_googleStatus->setStyleSheet(QStringLiteral("color: #ff3b30; font-size: 12px;"));
        m_googleStatus->setText(msg);
        refreshGoogleCard();
    });

    layout->addStretch();
    refreshGoogleCard();
    return page;
}

QWidget* SetupWindow::buildDockWidgetsPage()
{
    auto* page = new QWidget;
    auto* layout = new QVBoxLayout(page);
    layout->setSpacing(14);

    auto* title = new QLabel(QStringLiteral("Dock & Desktop Widgets"), page);
    title->setStyleSheet(QStringLiteral("font-size: 22px; font-weight: 700;"));
    layout->addWidget(title);

    auto* dockCard = makeCard(page);
    auto* dockCol = new QVBoxLayout(dockCard);
    dockCol->setContentsMargins(16, 14, 16, 14);
    dockCol->setSpacing(8);
    auto* dockHead = new QLabel(QStringLiteral("Dock Behavior"), dockCard);
    dockHead->setStyleSheet(QStringLiteral("font-weight: 600;"));
    dockCol->addWidget(dockHead);

    m_magCheck = new QCheckBox(QStringLiteral("Enlarge Dock icons under the pointer (Magnification)"), dockCard);
    m_magCheck->setChecked(true);
    dockCol->addWidget(m_magCheck);

    m_badgeCheck = new QCheckBox(QStringLiteral("Show notification badges on Dock icons"), dockCard);
    m_badgeCheck->setChecked(true);
    dockCol->addWidget(m_badgeCheck);
    layout->addWidget(dockCard);

    auto* widgetCard = makeCard(page);
    auto* widgetCol = new QVBoxLayout(widgetCard);
    widgetCol->setContentsMargins(16, 14, 16, 14);
    widgetCol->setSpacing(8);
    auto* widgetHead = new QLabel(QStringLiteral("Desktop Widget Preset"), widgetCard);
    widgetHead->setStyleSheet(QStringLiteral("font-weight: 600;"));
    widgetCol->addWidget(widgetHead);

    m_widgetGroup = new QButtonGroup(this);
    m_widgetKeep = new QRadioButton(QStringLiteral("Keep current widgets unchanged"), widgetCard);
    m_widgetNone = new QRadioButton(QStringLiteral("Clean Desktop — No widgets"), widgetCard);
    m_widgetEssentials = new QRadioButton(QStringLiteral("Essentials — Clock, Calendar & Weather"), widgetCard);
    m_widgetProductivity =
        new QRadioButton(QStringLiteral("Productivity — Clock, Calendar, Reminders & System Monitor"), widgetCard);

    m_widgetGroup->addButton(m_widgetKeep, 0);
    m_widgetGroup->addButton(m_widgetNone, 1);
    m_widgetGroup->addButton(m_widgetEssentials, 2);
    m_widgetGroup->addButton(m_widgetProductivity, 3);

    if (m_hasExistingWidgets)
    {
        widgetCol->addWidget(m_widgetKeep);
        m_widgetKeep->setChecked(true);
    }
    else
    {
        m_widgetKeep->setVisible(false);
        m_widgetEssentials->setChecked(true);
    }
    widgetCol->addWidget(m_widgetNone);
    widgetCol->addWidget(m_widgetEssentials);
    widgetCol->addWidget(m_widgetProductivity);
    layout->addWidget(widgetCard);

    layout->addStretch();
    return page;
}

QWidget* SetupWindow::buildSummaryPage()
{
    auto* page = new QWidget;
    auto* layout = new QVBoxLayout(page);
    layout->setSpacing(14);

    auto* title = new QLabel(QStringLiteral("Ready to Finish"), page);
    title->setStyleSheet(QStringLiteral("font-size: 22px; font-weight: 700;"));
    layout->addWidget(title);

    auto* card = makeCard(page);
    auto* col = new QVBoxLayout(card);
    col->setContentsMargins(18, 16, 18, 16);
    m_summaryLabel = new QLabel(card);
    m_summaryLabel->setWordWrap(true);
    m_summaryLabel->setStyleSheet(QStringLiteral("font-size: 13px; line-height: 1.5;"));
    col->addWidget(m_summaryLabel);
    layout->addWidget(card);

    m_applyProgress = new QProgressBar(page);
    m_applyProgress->setRange(0, 100);
    m_applyProgress->setVisible(false);
    layout->addWidget(m_applyProgress);

    m_applyStatus = new QLabel(page);
    m_applyStatus->setWordWrap(true);
    m_applyStatus->setVisible(false);
    layout->addWidget(m_applyStatus);

    layout->addStretch();
    return page;
}

void SetupWindow::goToPage(int index)
{
    m_stack->setCurrentIndex(index);
    updateStepIndicators();
    m_backBtn->setEnabled(index > 0);
    m_skipBtn->setText(index == 3 ? QStringLiteral("Skip") : QStringLiteral("Skip Setup"));
    m_skipBtn->setVisible(index < m_stack->count() - 1);
    m_nextBtn->setText(index == m_stack->count() - 1 ? QStringLiteral("Apply & Finish")
                                                     : QStringLiteral("Continue"));
    if (index == m_stack->count() - 1)
    {
        refreshSummary();
    }
}

void SetupWindow::updateStepIndicators()
{
    const int current = m_stack->currentIndex();
    for (int i = 0; i < m_stepLabels.size(); ++i)
    {
        if (i == current)
        {
            m_stepLabels[i]->setStyleSheet(
                QStringLiteral("background-color: %1; color: white; border-radius: 6px; font-size: 11px; "
                               "font-weight: 700; padding: 4px 6px;")
                    .arg(m_accentHex));
        }
        else if (i < current)
        {
            m_stepLabels[i]->setStyleSheet(
                QStringLiteral("background-color: rgba(128, 128, 128, 0.14); color: palette(text); "
                               "border-radius: 6px; font-size: 11px; padding: 4px 6px;"));
        }
        else
        {
            m_stepLabels[i]->setStyleSheet(
                QStringLiteral("background-color: transparent; color: palette(mid); "
                               "border-radius: 6px; font-size: 11px; padding: 4px 6px;"));
        }
    }
}

void SetupWindow::rebuildThemeButtons()
{
    for (QPushButton* btn : m_themeButtons)
    {
        const bool selected = (btn->property("themeBase").toString() == m_selectedThemeBase);
        if (selected)
        {
            btn->setStyleSheet(
                QStringLiteral("QPushButton { background-color: %1; color: white; border: none; "
                               "border-radius: 8px; font-weight: 600; }")
                    .arg(m_accentHex));
        }
        else
        {
            btn->setStyleSheet(
                QStringLiteral("QPushButton { background-color: transparent; color: palette(text); "
                               "border: 1px solid rgba(128, 128, 128, 0.28); border-radius: 8px; }"));
        }
    }
}

void SetupWindow::applyAccentThemeStyles()
{
    m_nextBtn->setStyleSheet(accentButtonCss(m_accentHex));
    if (m_lightBtn && m_darkBtn)
    {
        m_lightBtn->setStyleSheet(!m_darkMode ? accentButtonCss(m_accentHex)
                                              : QStringLiteral("QPushButton { padding: 7px 18px; }"));
        m_darkBtn->setStyleSheet(m_darkMode ? accentButtonCss(m_accentHex)
                                            : QStringLiteral("QPushButton { padding: 7px 18px; }"));
    }
    for (QPushButton* dot : m_accentButtons)
    {
        const QString name = dot->property("accentName").toString();
        const QString hex = dot->property("accentHex").toString();
        const bool selected = (name == m_accentName);
        dot->setStyleSheet(
            QStringLiteral("QPushButton { background-color: %1; border: %2; border-radius: 14px; }")
                .arg(hex, selected ? QStringLiteral("3px solid palette(text)")
                                   : QStringLiteral("1px solid rgba(0, 0, 0, 0.20)")));
    }
    rebuildThemeButtons();
    updateStepIndicators();
}

QString SetupWindow::selectedDesktopTheme() const
{
    if (m_darkMode)
    {
        const QString darkCandidate = m_selectedThemeBase + QStringLiteral("-dark");
        if (m_availableThemes.contains(darkCandidate))
        {
            return darkCandidate;
        }
    }
    if (m_availableThemes.contains(m_selectedThemeBase))
    {
        return m_selectedThemeBase;
    }
    return SetupStateUtil::currentDesktopName();
}

void SetupWindow::refreshGoogleCard()
{
    const bool signedIn = m_google->isSignedIn();
    const bool hasCreds = m_google->hasClientCredentials();
    const bool busy = m_google->isSignInInProgress();

    if (signedIn)
    {
        const auto& st = m_google->state();
        m_googleTitle->setText(
            QStringLiteral("Signed in as %1").arg(st.name.isEmpty() ? QStringLiteral("Google User") : st.name));
        m_googleSub->setText(
            QStringLiteral("%1 — Drive, Notes, Calendar, Reminders, and Contacts are ready.")
                .arg(st.email.isEmpty() ? QStringLiteral("Connected") : st.email));
        if (m_googleAdvancedToggle) m_googleAdvancedToggle->setVisible(false);
        if (m_googleAdvancedBox) m_googleAdvancedBox->setVisible(false);
        m_googleAuthBtn->setVisible(false);
    }
    else
    {
        m_googleTitle->setText(hasCreds ? QStringLiteral("Google OAuth Client Ready")
                                        : QStringLiteral("Offline Mode Active"));
        m_googleSub->setText(hasCreds ? QStringLiteral("Click Sign In with Google… to connect your Google account, or open Internet Accounts for Microsoft.")
                                      : QStringLiteral("All companion apps work locally without signing in. Use Open Internet Accounts… to connect Google or Microsoft later."));
        if (m_googleAdvancedToggle) m_googleAdvancedToggle->setVisible(true);
        if (m_googleAdvancedBox) m_googleAdvancedBox->setVisible(m_googleAdvancedToggle && m_googleAdvancedToggle->isChecked());
        m_googleImportBtn->setEnabled(!busy);
        m_googleAuthBtn->setVisible(hasCreds || busy);
        m_googleAuthBtn->setText(busy ? QStringLiteral("Cancel") : QStringLiteral("Sign In with Google…"));
        m_googleAuthBtn->setEnabled(hasCreds || busy);
    }
}

SetupStateUtil::SetupChoices SetupWindow::collectChoices() const
{
    SetupStateUtil::SetupChoices c;
    c.desktopTheme = selectedDesktopTheme();
    c.accentName = m_accentName;
    if (m_calCheck->isChecked())
    {
        c.dockApps.append(QStringLiteral("mavernix-calendar"));
    }
    if (m_remCheck->isChecked())
    {
        c.dockApps.append(QStringLiteral("mavernix-reminders"));
    }
    if (m_conCheck->isChecked())
    {
        c.dockApps.append(QStringLiteral("mavernix-contacts"));
    }
    if (m_notesCheck->isChecked())
    {
        c.dockApps.append(QStringLiteral("mavernix-notes"));
    }
    if (m_mailCheck->isChecked())
    {
        c.dockApps.append(QStringLiteral("io.github.zidan44.MailCraft"));
        c.installMailcraft = !MailcraftInstaller::isInstalled();
    }
    c.dockMagnification = m_magCheck->isChecked();
    c.dockBadges = m_badgeCheck->isChecked();

    switch (m_widgetGroup->checkedId())
    {
    case 0:
        c.widgetPreset = QStringLiteral("keep");
        break;
    case 1:
        c.widgetPreset = QStringLiteral("none");
        break;
    case 2:
        c.widgetPreset = QStringLiteral("essentials");
        break;
    case 3:
        c.widgetPreset = QStringLiteral("productivity");
        break;
    default:
        c.widgetPreset = QStringLiteral("keep");
        break;
    }
    return c;
}

void SetupWindow::refreshSummary()
{
    const auto c = collectChoices();
    const QString googleLine = m_google->isSignedIn()
                                   ? QStringLiteral("Connected (%1)").arg(m_google->state().email)
                                   : QStringLiteral("Skipped (configure later in Internet Accounts)");
    const QString mailLine = MailcraftInstaller::isInstalled()
                                 ? (m_mailCheck->isChecked() ? QStringLiteral("Already installed · pin to Dock")
                                                             : QStringLiteral("Already installed"))
                                 : (c.installMailcraft ? QStringLiteral("Download & verify v0.46.0 + pin to Dock")
                                                       : QStringLiteral("Not installed"));

    const QString html =
        QStringLiteral(
            "<b>Theme:</b> %1<br>"
            "<b>Accent color:</b> %2<br>"
            "<b>Pinned companion apps:</b> %3<br>"
            "<b>Mail (MailCraft):</b> %4<br>"
            "<b>Google account:</b> %5<br>"
            "<b>Dock magnification:</b> %6<br>"
            "<b>Dock notification badges:</b> %7<br>"
            "<b>Desktop widgets:</b> %8")
            .arg(prettyThemeName(c.desktopTheme).toHtmlEscaped(),
                 prettyThemeName(c.accentName).toHtmlEscaped(),
                 (c.dockApps.isEmpty() ? QStringLiteral("None added") : c.dockApps.join(QStringLiteral(", "))).toHtmlEscaped(),
                 mailLine.toHtmlEscaped(),
                 googleLine.toHtmlEscaped(),
                 c.dockMagnification ? QStringLiteral("On") : QStringLiteral("Off"),
                 c.dockBadges ? QStringLiteral("On") : QStringLiteral("Off"),
                 prettyThemeName(c.widgetPreset).toHtmlEscaped());
    m_summaryLabel->setText(html);
}

void SetupWindow::beginApply()
{
    m_applying = true;
    m_backBtn->setEnabled(false);
    m_nextBtn->setEnabled(false);
    m_skipBtn->setEnabled(false);
    m_applyProgress->setVisible(true);
    m_applyStatus->setVisible(true);
    m_applyStatus->setStyleSheet(QStringLiteral("color: palette(text); font-size: 12px;"));

    const auto c = collectChoices();
    if (c.installMailcraft && !MailcraftInstaller::isInstalled())
    {
        connect(m_mailInstaller, &MailcraftInstaller::progressChanged, this,
                [this](int pct, const QString& status) {
                    m_applyProgress->setValue(pct);
                    m_applyStatus->setText(status);
                });
        connect(m_mailInstaller, &MailcraftInstaller::finished, this,
                [this](bool ok, const QString& message) {
                    if (!ok)
                    {
                        m_applying = false;
                        m_backBtn->setEnabled(true);
                        m_nextBtn->setEnabled(true);
                        m_skipBtn->setEnabled(true);
                        m_applyStatus->setStyleSheet(QStringLiteral("color: #ff3b30; font-size: 12px;"));
                        m_applyStatus->setText(message);
                        return;
                    }
                    finishApplyAndExit();
                });
        m_mailInstaller->install();
        return;
    }

    finishApplyAndExit();
}

void SetupWindow::finishApplyAndExit()
{
    m_applyProgress->setValue(95);
    m_applyStatus->setText(QStringLiteral("Saving Mavernix preferences…"));

    const auto c = collectChoices();
    const QScreen* screen = QGuiApplication::primaryScreen();
    const QString screenName = screen ? screen->name() : QStringLiteral("DP-1");
    const int screenWidth = screen ? screen->geometry().width() : 1920;

    const QString plainPath = SetupStateUtil::plainJsonPath();
    const QJsonObject existing = SetupStateUtil::loadJsonObject(plainPath);
    const QJsonObject merged = SetupStateUtil::mergeSetupIntoPlainJson(existing, c, screenName, screenWidth);

    if (!SetupStateUtil::writeJsonAtomic(plainPath, merged))
    {
        m_applying = false;
        m_backBtn->setEnabled(true);
        m_nextBtn->setEnabled(true);
        m_skipBtn->setEnabled(true);
        m_applyStatus->setStyleSheet(QStringLiteral("color: #ff3b30; font-size: 12px;"));
        m_applyStatus->setText(QStringLiteral("Failed to write ~/.config/mavernix/plain.json."));
        return;
    }

    if (m_browserCombo)
    {
        const QString pickedBrowser = m_browserCombo->currentData().toString();
        if (!pickedBrowser.isEmpty() && pickedBrowser != m_initialBrowserId)
        {
            QProcess::startDetached(QStringLiteral("xdg-settings"),
                                    {QStringLiteral("set"), QStringLiteral("default-web-browser"), pickedBrowser});
        }
    }

    SetupStateUtil::markSetupComplete();
    m_applyProgress->setValue(100);

    const QString currentDesktop = SetupStateUtil::currentDesktopName();
    if (!c.desktopTheme.isEmpty() && c.desktopTheme != currentDesktop)
    {
        QProcess::startDetached(QStringLiteral("mavernix-switch"), {c.desktopTheme});
    }
    else
    {
        QProcess::startDetached(QStringLiteral("mavernix-reconfigure"), {QStringLiteral("--restart-shell")});
    }
    close();
}
