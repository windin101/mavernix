#include "finder-info.hpp"
#include "finder-model.hpp"
#include "finder-ops.hpp"
#include "finder-sidebar.hpp"
#include "finder-tags.hpp"
#include "finder-thumbs.hpp"

#include <QAbstractItemView>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QMetaObject>
#include <QMimeDatabase>
#include <QPointer>
#include <QPushButton>
#include <QRunnable>
#include <QScrollArea>
#include <QSet>
#include <QStorageInfo>
#include <QTextStream>
#include <QThreadPool>
#include <QVBoxLayout>
#include <algorithm>
#include <cstring>
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>

namespace
{

void populatePermCombo(QComboBox* combo)
{
    combo->addItem(QStringLiteral("Read & Write"), 6);
    combo->addItem(QStringLiteral("Read only"), 4);
    combo->addItem(QStringLiteral("Write only"), 2);
    combo->addItem(QStringLiteral("No Access"), 0);
}

int rwxToComboIndex(mode_t triple)
{
    const bool r = (triple & 4) != 0;
    const bool w = (triple & 2) != 0;
    if (r && w) return 0;
    if (r) return 1;
    if (w) return 2;
    return 3;
}

mode_t comboIndexToRwx(int idx, bool isDir)
{
    if (isDir)
    {
        switch (idx)
        {
          case 0: return 7; // rwx
          case 1: return 5; // r-x
          case 2: return 3; // -wx
          default: return 0;
        }
    }
    switch (idx)
    {
      case 0: return 6; // rw-
      case 1: return 4; // r--
      case 2: return 2; // -w-
      default: return 0;
    }
}

QString resolveUserName(uid_t uid)
{
    if (const struct passwd* pw = ::getpwuid(uid))
    {
        return QString::fromLocal8Bit(pw->pw_name);
    }
    return QString::number(uid);
}

QString resolveGroupName(gid_t gid)
{
    if (const struct group* gr = ::getgrgid(gid))
    {
        return QString::fromLocal8Bit(gr->gr_name);
    }
    return QString::number(gid);
}

} // namespace

QVector<AppHandler> findDesktopHandlersForMime(const QString& mimeType)
{
    QVector<AppHandler> out;
    if (mimeType.isEmpty())
    {
        return out;
    }

    const QStringList roots = {
        QDir::homePath() + QStringLiteral("/.local/share/applications"),
        QStringLiteral("/usr/local/share/applications"),
        QStringLiteral("/usr/share/applications"),
    };
    QSet<QString> seen;

    for (const QString& root : roots)
    {
        QDir d(root);
        if (!d.exists())
        {
            continue;
        }
        const QFileInfoList files = d.entryInfoList({QStringLiteral("*.desktop")}, QDir::Files | QDir::Readable);
        for (const QFileInfo& fi : files)
        {
            const QString id = fi.fileName();
            if (seen.contains(id))
            {
                continue;
            }
            QFile f(fi.absoluteFilePath());
            if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
            {
                continue;
            }
            const QByteArray rawDesktop = f.read(256 * 1024);
            QTextStream in(rawDesktop, QIODevice::ReadOnly);
            bool inDesktopEntry = false;
            bool matches = false;
            bool noDisplay = false;
            QString name;
            while (!in.atEnd())
            {
                const QString line = in.readLine().trimmed();
                if (line.startsWith(QLatin1Char('[')))
                {
                    inDesktopEntry = (line == QLatin1String("[Desktop Entry]"));
                    continue;
                }
                if (!inDesktopEntry)
                {
                    continue;
                }
                if (line.startsWith(QLatin1String("Name=")) && name.isEmpty())
                {
                    name = line.mid(5).trimmed();
                }
                else if (line.startsWith(QLatin1String("NoDisplay=")))
                {
                    noDisplay = (line.mid(10).trimmed().compare(QLatin1String("true"), Qt::CaseInsensitive) == 0);
                }
                else if (line.startsWith(QLatin1String("MimeType=")))
                {
                    const QStringList mimes = line.mid(9).split(QLatin1Char(';'), Qt::SkipEmptyParts);
                    if (mimes.contains(mimeType))
                    {
                        matches = true;
                    }
                }
            }
            if (matches && !noDisplay && !name.isEmpty())
            {
                seen.insert(id);
                out.push_back({sanitizeDisplayName(name), id, fi.absoluteFilePath()});
            }
        }
    }

    std::sort(out.begin(), out.end(), [](const AppHandler& a, const AppHandler& b) {
        return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });
    return out;
}

bool applyPermissionsSafe(const QString& path, mode_t modeBits, QString* errorOut)
{
    const QByteArray enc = QFile::encodeName(path);
    const int fd = ::open(enc.constData(), O_PATH | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0)
    {
        if (errorOut) *errorOut = QString::fromLocal8Bit(std::strerror(errno));
        return false;
    }
    struct stat st{};
    if (::fstat(fd, &st) != 0)
    {
        const int err = errno;
        ::close(fd);
        if (errorOut) *errorOut = QString::fromLocal8Bit(std::strerror(err));
        return false;
    }
    if (S_ISLNK(st.st_mode))
    {
        ::close(fd);
        if (errorOut) *errorOut = QStringLiteral("Permissions cannot be changed on a symbolic link.");
        return false;
    }
    if (!S_ISREG(st.st_mode) && !S_ISDIR(st.st_mode))
    {
        ::close(fd);
        if (errorOut) *errorOut = QStringLiteral("Permissions can only be changed on regular files and folders.");
        return false;
    }
    const mode_t safeMode = modeBits & 0777;
    const QByteArray procFd = QByteArray("/proc/self/fd/") + QByteArray::number(fd);
    const int rc = ::chmod(procFd.constData(), safeMode);
    const int err = errno;
    ::close(fd);
    if (rc != 0)
    {
        if (errorOut) *errorOut = QString::fromLocal8Bit(std::strerror(err));
        return false;
    }
    return true;
}

bool isFinderDisplayAliasTarget(const QString& path)
{
    const QString cleaned = QDir::cleanPath(path);
    if (cleaned.isEmpty())
    {
        return false;
    }
    if (cleaned == QLatin1String("/"))
    {
        return true;
    }
    if (cleaned == QDir::cleanPath(QDir::homePath()) || cleaned == trashFilesDir())
    {
        return true;
    }
    if (cleaned.startsWith(QLatin1String("/mnt/")))
    {
        const QString rest = cleaned.mid(5);
        return !rest.isEmpty() && !rest.contains(QLatin1Char('/'));
    }
    if (cleaned.startsWith(QLatin1String("/run/media/")))
    {
        const QStringList parts = cleaned.mid(11).split(QLatin1Char('/'), Qt::SkipEmptyParts);
        return parts.size() == 2;
    }
    return false;
}

FinderInfoDialog::FinderInfoDialog(const QString& path, QWidget* parent)
    : QDialog(parent, Qt::Dialog),
      m_path(QDir::cleanPath(path))
{
    setAttribute(Qt::WA_DeleteOnClose, true);
    resize(340, 520);
    setMinimumWidth(300);

    const QString baseName = QFileInfo(m_path).fileName();
    setWindowTitle(QStringLiteral("%1 Info").arg(baseName.isEmpty() ? QStringLiteral("Macintosh HD") : sanitizeDisplayName(baseName)));

    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);

    auto* scroll = new QScrollArea(this);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);

    auto* body = new QWidget(scroll);
    auto* lay = new QVBoxLayout(body);
    lay->setContentsMargins(14, 14, 14, 14);
    lay->setSpacing(12);

    // Header
    auto* headerRow = new QHBoxLayout();
    headerRow->setSpacing(10);
    m_iconLabel = new QLabel(body);
    m_iconLabel->setFixedSize(48, 48);
    m_iconLabel->setAlignment(Qt::AlignCenter);

    auto* titleCol = new QVBoxLayout();
    titleCol->setSpacing(2);
    auto* topLine = new QHBoxLayout();
    m_nameLabel = new QLabel(body);
    m_nameLabel->setTextFormat(Qt::PlainText);
    QFont nf = m_nameLabel->font();
    nf.setBold(true);
    nf.setPixelSize(14);
    m_nameLabel->setFont(nf);
    m_nameLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_nameLabel->setMinimumWidth(0);

    m_headerSizeLabel = new QLabel(body);
    m_headerSizeLabel->setTextFormat(Qt::PlainText);
    QFont sf = m_headerSizeLabel->font();
    sf.setBold(true);
    sf.setPixelSize(12);
    m_headerSizeLabel->setFont(sf);

    topLine->addWidget(m_nameLabel, 1);
    topLine->addWidget(m_headerSizeLabel);

    m_headerModLabel = new QLabel(body);
    m_headerModLabel->setTextFormat(Qt::PlainText);
    titleCol->addLayout(topLine);
    titleCol->addWidget(m_headerModLabel);

    headerRow->addWidget(m_iconLabel);
    headerRow->addLayout(titleCol, 1);
    lay->addLayout(headerRow);

    // General card
    m_generalCard = new QWidget(body);
    auto* gLay = new QVBoxLayout(m_generalCard);
    gLay->setContentsMargins(10, 8, 10, 10);
    gLay->setSpacing(6);
    auto* gTitle = new QLabel(QStringLiteral("General"), m_generalCard);
    QFont secFont = gTitle->font();
    secFont.setBold(true);
    gTitle->setFont(secFont);
    gLay->addWidget(gTitle);

    auto* form = new QFormLayout();
    form->setContentsMargins(0, 0, 0, 0);
    form->setSpacing(4);
    form->setLabelAlignment(Qt::AlignRight | Qt::AlignTop);

    m_kindVal = new QLabel(m_generalCard);
    m_kindVal->setTextFormat(Qt::PlainText);
    m_kindVal->setWordWrap(true);
    m_sizeVal = new QLabel(m_generalCard);
    m_sizeVal->setTextFormat(Qt::PlainText);
    m_sizeVal->setWordWrap(true);
    m_whereVal = new QLabel(m_generalCard);
    m_whereVal->setTextFormat(Qt::PlainText);
    m_whereVal->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_whereVal->setMinimumWidth(0);
    m_whereVal->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_createdVal = new QLabel(m_generalCard);
    m_createdVal->setTextFormat(Qt::PlainText);
    m_modifiedVal = new QLabel(m_generalCard);
    m_modifiedVal->setTextFormat(Qt::PlainText);
    m_capacityTitle = new QLabel(QStringLiteral("Capacity:"), m_generalCard);
    m_capacityVal = new QLabel(m_generalCard);
    m_capacityVal->setTextFormat(Qt::PlainText);
    m_availableTitle = new QLabel(QStringLiteral("Available:"), m_generalCard);
    m_availableVal = new QLabel(m_generalCard);
    m_availableVal->setTextFormat(Qt::PlainText);
    m_origTitle = new QLabel(QStringLiteral("Original:"), m_generalCard);
    m_origVal = new QLabel(m_generalCard);
    m_origVal->setTextFormat(Qt::PlainText);
    m_origVal->setWordWrap(true);
    m_origVal->setTextInteractionFlags(Qt::TextSelectableByMouse);

    form->addRow(QStringLiteral("Kind:"), m_kindVal);
    form->addRow(QStringLiteral("Size:"), m_sizeVal);
    form->addRow(QStringLiteral("Where:"), m_whereVal);
    form->addRow(QStringLiteral("Created:"), m_createdVal);
    form->addRow(QStringLiteral("Modified:"), m_modifiedVal);
    form->addRow(m_capacityTitle, m_capacityVal);
    form->addRow(m_availableTitle, m_availableVal);
    form->addRow(m_origTitle, m_origVal);
    m_capacityTitle->hide();
    m_capacityVal->hide();
    m_availableTitle->hide();
    m_availableVal->hide();
    m_origTitle->hide();
    m_origVal->hide();
    gLay->addLayout(form);
    lay->addWidget(m_generalCard);

    // Name & Extension card
    m_nameCard = new QWidget(body);
    auto* nLay = new QVBoxLayout(m_nameCard);
    nLay->setContentsMargins(10, 8, 10, 10);
    nLay->setSpacing(6);
    auto* nTitle = new QLabel(QStringLiteral("Name & Extension:"), m_nameCard);
    nTitle->setFont(secFont);
    nLay->addWidget(nTitle);
    m_nameEdit = new QLineEdit(m_nameCard);
    m_nameStatus = new QLabel(m_nameCard);
    m_nameStatus->setTextFormat(Qt::PlainText);
    m_nameStatus->setWordWrap(true);
    nLay->addWidget(m_nameEdit);
    nLay->addWidget(m_nameStatus);
    connect(m_nameEdit, &QLineEdit::returnPressed, this, &FinderInfoDialog::applyNameChange);
    connect(m_nameEdit, &QLineEdit::editingFinished, this, &FinderInfoDialog::applyNameChange);
    lay->addWidget(m_nameCard);

    // Open With card
    m_openWithCard = new QWidget(body);
    auto* oLay = new QVBoxLayout(m_openWithCard);
    oLay->setContentsMargins(10, 8, 10, 10);
    oLay->setSpacing(6);
    auto* oTitle = new QLabel(QStringLiteral("Open with:"), m_openWithCard);
    oTitle->setFont(secFont);
    oLay->addWidget(oTitle);
    m_appCombo = new QComboBox(m_openWithCard);
    m_setDefaultBtn = new QPushButton(QStringLiteral("Set as Default"), m_openWithCard);
    m_openWithStatus = new QLabel(m_openWithCard);
    m_openWithStatus->setTextFormat(Qt::PlainText);
    m_openWithStatus->setWordWrap(true);
    oLay->addWidget(m_appCombo);
    oLay->addWidget(m_setDefaultBtn);
    oLay->addWidget(m_openWithStatus);
    connect(m_setDefaultBtn, &QPushButton::clicked, this, [this]() {
        const QString desktopId = m_appCombo->currentData().toString();
        if (desktopId.isEmpty() || m_mimeType.isEmpty())
        {
            return;
        }
        const bool ok = runCappedSubprocess(
            QStringLiteral("xdg-mime"),
            {QStringLiteral("default"), desktopId, m_mimeType},
            3000, 128LL * 1024 * 1024, 3);
        m_openWithStatus->setText(ok ? QStringLiteral("Default app updated.")
                                     : QStringLiteral("Failed to update default app."));
    });
    lay->addWidget(m_openWithCard);

    // Sharing & Permissions card
    m_permCard = new QWidget(body);
    auto* pLay = new QVBoxLayout(m_permCard);
    pLay->setContentsMargins(10, 8, 10, 10);
    pLay->setSpacing(6);
    auto* pTitle = new QLabel(QStringLiteral("Sharing & Permissions"), m_permCard);
    pTitle->setFont(secFont);
    pLay->addWidget(pTitle);

    m_permNote = new QLabel(m_permCard);
    m_permNote->setTextFormat(Qt::PlainText);
    m_permNote->setWordWrap(true);
    pLay->addWidget(m_permNote);

    auto* pForm = new QFormLayout();
    pForm->setContentsMargins(0, 0, 0, 0);
    pForm->setSpacing(4);
    m_ownerCombo = new QComboBox(m_permCard);
    m_groupCombo = new QComboBox(m_permCard);
    m_otherCombo = new QComboBox(m_permCard);
    populatePermCombo(m_ownerCombo);
    populatePermCombo(m_groupCombo);
    populatePermCombo(m_otherCombo);
    pForm->addRow(QStringLiteral("Owner:"), m_ownerCombo);
    pForm->addRow(QStringLiteral("Group:"), m_groupCombo);
    pForm->addRow(QStringLiteral("Everyone:"), m_otherCombo);
    pLay->addLayout(pForm);

    m_execCheck = new QCheckBox(QStringLiteral("Allow executing file as program"), m_permCard);
    pLay->addWidget(m_execCheck);

    m_applyPermBtn = new QPushButton(QStringLiteral("Apply Permissions"), m_permCard);
    m_applyPermBtn->setEnabled(false);
    m_permStatus = new QLabel(m_permCard);
    m_permStatus->setTextFormat(Qt::PlainText);
    m_permStatus->setWordWrap(true);
    pLay->addWidget(m_applyPermBtn);
    pLay->addWidget(m_permStatus);
    lay->addWidget(m_permCard);
    lay->addStretch(1);

    connect(m_ownerCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &FinderInfoDialog::onPermControlChanged);
    connect(m_groupCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &FinderInfoDialog::onPermControlChanged);
    connect(m_otherCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &FinderInfoDialog::onPermControlChanged);
    connect(m_execCheck, &QCheckBox::toggled, this, &FinderInfoDialog::onPermControlChanged);
    connect(m_applyPermBtn, &QPushButton::clicked, this, &FinderInfoDialog::applyEditedPermissions);

    scroll->setWidget(body);
    outer->addWidget(scroll);

    loadGeneralInfo();
    loadOpenWith();
    loadPermissions();
}

void FinderInfoDialog::applyTheme(const FinderThemeSpec& spec)
{
    m_theme = spec;
    setStyleSheet(QStringLiteral("QDialog { background: %1; color: %2; }")
                      .arg(spec.windowBg.name(QColor::HexArgb),
                           spec.textColor.name(QColor::HexArgb)));
    const QString cardCss = QStringLiteral("QWidget#infoCard { background: %1; border: 1px solid %2; border-radius: %3px; }")
                                .arg(spec.contentBg.name(QColor::HexArgb),
                                     spec.divider.name(QColor::HexArgb))
                                .arg(qMax(4, spec.controlRadius));
    for (QWidget* card : {m_generalCard, m_nameCard, m_openWithCard, m_permCard})
    {
        card->setObjectName(QStringLiteral("infoCard"));
        card->setStyleSheet(cardCss);
    }
    const QString mutedCss = QStringLiteral("color: %1; font-size: 11px;").arg(spec.mutedText.name(QColor::HexArgb));
    m_headerModLabel->setStyleSheet(mutedCss);
    m_nameStatus->setStyleSheet(mutedCss);
    m_openWithStatus->setStyleSheet(mutedCss);
    m_permNote->setStyleSheet(mutedCss);
    m_permStatus->setStyleSheet(mutedCss);
    m_nameEdit->setStyleSheet(QStringLiteral(
                                  "QLineEdit { background: %1; color: %2; border: 1px solid %3; "
                                  "border-radius: %4px; padding: 3px 6px; } "
                                  "QLineEdit:focus { border-color: %5; }")
                                  .arg(spec.searchBg.name(QColor::HexArgb),
                                       spec.textColor.name(QColor::HexArgb),
                                       spec.searchBorder.name(QColor::HexArgb))
                                  .arg(qMin(spec.controlRadius, 6))
                                  .arg(spec.accent.name(QColor::HexArgb)));

    const QColor opaqueMenuBg = spec.menuBg.isValid()
                                    ? QColor(spec.menuBg.red(), spec.menuBg.green(), spec.menuBg.blue(), 255)
                                    : (spec.dark ? QColor(38, 38, 42) : QColor(246, 246, 248));
    const QColor opaqueMenuText = spec.menuText.isValid()
                                      ? QColor(spec.menuText.red(), spec.menuText.green(), spec.menuText.blue(), 255)
                                      : (spec.dark ? QColor(235, 235, 240) : QColor(20, 20, 24));
    const QColor menuBorder = spec.menuBorder.isValid() ? spec.menuBorder : spec.divider;
    const QColor opaqueHiBg = spec.menuHighlightBg.isValid()
                                  ? QColor(spec.menuHighlightBg.red(), spec.menuHighlightBg.green(), spec.menuHighlightBg.blue(), 255)
                                  : (spec.accent.isValid() ? QColor(spec.accent.red(), spec.accent.green(), spec.accent.blue(), 255)
                                                           : (spec.dark ? QColor(10, 132, 255) : QColor(0, 122, 255)));
    const QColor opaqueHiText = spec.menuHighlightText.isValid()
                                    ? QColor(spec.menuHighlightText.red(), spec.menuHighlightText.green(), spec.menuHighlightText.blue(), 255)
                                    : QColor(255, 255, 255);
    const QString popupHex = opaqueMenuBg.name(QColor::HexRgb);
    const QString popupTextHex = opaqueMenuText.name(QColor::HexRgb);
    const QString hiBgHex = opaqueHiBg.name(QColor::HexRgb);
    const QString hiTextHex = opaqueHiText.name(QColor::HexRgb);

    const QString btnCss = QStringLiteral(
                               "QPushButton { background: %1; color: %2; border: 1px solid %3; "
                               "border-radius: %4px; padding: 4px 10px; } "
                               "QPushButton:hover { background: %5; } "
                               "QPushButton:disabled { opacity: 0.45; }")
                               .arg(spec.buttonBg.name(QColor::HexArgb),
                                    spec.textColor.name(QColor::HexArgb),
                                    spec.buttonBorder.name(QColor::HexArgb))
                               .arg(qMin(spec.controlRadius, 8))
                               .arg(spec.buttonHover.name(QColor::HexArgb));
    const QString comboCss = QStringLiteral(
                                 "QComboBox { combobox-popup: 0; background: %1; color: %2; border: 1px solid %3; "
                                 "border-radius: %4px; padding: 3px 8px; } "
                                 "QComboBox:hover { background: %5; } "
                                 "QComboBox QAbstractItemView { background-color: %6; color: %7; "
                                 "border: 1px solid %8; border-radius: %9px; padding: 3px; outline: none; "
                                 "selection-background-color: %10; selection-color: %11; } "
                                 "QComboBox QAbstractItemView::item { background-color: %6; color: %7; "
                                 "border-radius: 4px; padding: 4px 8px; min-height: 20px; } "
                                 "QComboBox QAbstractItemView::item:selected, "
                                 "QComboBox QAbstractItemView::item:hover { background-color: %10; color: %11; }")
                                 .arg(spec.buttonBg.name(QColor::HexArgb),
                                      spec.textColor.name(QColor::HexArgb),
                                      spec.buttonBorder.name(QColor::HexArgb))
                                 .arg(qMin(spec.controlRadius, 8))
                                 .arg(spec.buttonHover.name(QColor::HexArgb),
                                      popupHex,
                                      popupTextHex,
                                      menuBorder.name(QColor::HexArgb))
                                 .arg(spec.menuRadius)
                                 .arg(hiBgHex, hiTextHex);
    m_setDefaultBtn->setStyleSheet(btnCss);
    m_applyPermBtn->setStyleSheet(btnCss);
    for (QComboBox* combo : {m_appCombo, m_ownerCombo, m_groupCombo, m_otherCombo})
    {
        if (!combo)
        {
            continue;
        }
        combo->setStyleSheet(comboCss);
        if (combo->view())
        {
            QPalette vp = combo->view()->palette();
            vp.setColor(QPalette::Base, opaqueMenuBg);
            vp.setColor(QPalette::Window, opaqueMenuBg);
            vp.setColor(QPalette::Text, opaqueMenuText);
            vp.setColor(QPalette::WindowText, opaqueMenuText);
            vp.setColor(QPalette::Highlight, opaqueHiBg);
            vp.setColor(QPalette::HighlightedText, opaqueHiText);
            combo->view()->setPalette(vp);
            combo->view()->setAutoFillBackground(true);
        }
    }
}

void FinderInfoDialog::loadGeneralInfo()
{
    const QFileInfo fi(m_path);
    m_isSymlink = fi.isSymLink();
    m_isDir = !m_isSymlink && fi.isDir();

    const bool isAliasTarget = isFinderDisplayAliasTarget(m_path);
    const QString fallbackName = (m_path == QLatin1String("/"))
        ? QStringLiteral("Macintosh HD")
        : (m_path == trashFilesDir()
               ? QStringLiteral("Trash")
               : (fi.fileName().isEmpty() ? m_path : sanitizeDisplayName(fi.fileName())));
    const QString displayName = isAliasTarget
        ? displayLabelForPath(m_path, fallbackName, loadCustomLabels(finderConfigJsonPath()))
        : fallbackName;
    m_lastShownName = isAliasTarget ? displayName : fi.fileName();
    m_nameLabel->setText(m_nameLabel->fontMetrics().elidedText(displayName, Qt::ElideMiddle, 200));
    m_nameLabel->setToolTip(displayName);
    m_nameEdit->setText(m_lastShownName);
    setWindowTitle(QStringLiteral("%1 Info").arg(displayName));

    QString iconName;
    if (m_isDir)
    {
        iconName = folderIconNameForPath(m_path, QDir::homePath());
    }
    else if (m_isSymlink)
    {
        iconName = QStringLiteral("emblem-symbolic-link");
    }
    else
    {
        QMimeDatabase db;
        const QMimeType mime = db.mimeTypeForFile(fi.fileName(), QMimeDatabase::MatchExtension);
        m_mimeType = mime.name();
        iconName = mime.iconName();
    }
    QIcon icon = QIcon::fromTheme(iconName);
    if (icon.isNull())
    {
        icon = QIcon::fromTheme(m_isDir ? QStringLiteral("folder") : QStringLiteral("text-x-generic"));
    }
    m_iconLabel->setPixmap(icon.pixmap(48, 48));

    m_kindVal->setText(entryKindLabel(m_path, m_isDir, m_isSymlink));
    const QString parentPath = fi.absolutePath();
    m_whereVal->setText(m_whereVal->fontMetrics().elidedText(parentPath, Qt::ElideMiddle, 210));
    m_whereVal->setToolTip(parentPath);

    const QDateTime birth = fi.birthTime();
    m_createdVal->setText(birth.isValid() ? birth.toString(QStringLiteral("d MMM yyyy, HH:mm")) : QStringLiteral("--"));
    const QDateTime mod = fi.lastModified();
    const QString modStr = mod.isValid() ? mod.toString(QStringLiteral("d MMM yyyy, HH:mm")) : QStringLiteral("--");
    m_modifiedVal->setText(modStr);
    m_headerModLabel->setText(QStringLiteral("Modified: %1").arg(modStr));

    if (m_isSymlink)
    {
        m_origTitle->show();
        m_origVal->show();
        m_origVal->setText(sanitizeDisplayName(fi.symLinkTarget()));
    }

    if (m_isDir)
    {
        m_headerSizeLabel->setText(QStringLiteral("--"));
        m_sizeVal->setText(QStringLiteral("Calculating…"));
        auto cancel = std::make_shared<std::atomic_bool>(false);
        m_cancel = cancel;
        QPointer<FinderInfoDialog> self(this);
        const QString dirPath = m_path;
        const bool showVol = isAliasTarget;

        class StatsTask : public QRunnable
        {
          public:
            StatsTask(QPointer<FinderInfoDialog> dlg, std::shared_ptr<std::atomic_bool> c, QString p, bool vol)
                : m_dlg(std::move(dlg)), m_cancel(std::move(c)), m_path(std::move(p)), m_showVol(vol)
            {
                setAutoDelete(true);
            }
            void run() override
            {
                qint64 capBytes = -1;
                qint64 availBytes = -1;
                if (m_showVol)
                {
                    const QStorageInfo storage(m_path);
                    if (storage.isValid() && storage.isReady())
                    {
                        capBytes = storage.bytesTotal();
                        availBytes = storage.bytesAvailable();
                    }
                }
                const FolderStats st = calculateFolderStatsSafe(m_path, m_cancel.get());
                if (m_cancel->load(std::memory_order_relaxed))
                {
                    return;
                }
                if (QCoreApplication* app = QCoreApplication::instance())
                {
                    QMetaObject::invokeMethod(
                        app,
                        [dlg = m_dlg, st, capBytes, availBytes]() {
                            if (!dlg) return;
                            const QString prefix = st.truncated ? QStringLiteral("≥ ") : QString();
                            const QString human = prefix + formatByteSize(st.totalBytes);
                            dlg->m_headerSizeLabel->setText(human);
                            dlg->m_sizeVal->setText(QStringLiteral("%1 (%2 bytes) for %3%4 items")
                                                        .arg(human)
                                                        .arg(st.totalBytes)
                                                        .arg(prefix)
                                                        .arg(st.fileCount + st.dirCount));
                            if (capBytes > 0)
                            {
                                dlg->m_capacityTitle->show();
                                dlg->m_capacityVal->show();
                                dlg->m_capacityVal->setText(formatByteSize(capBytes));
                                dlg->m_availableTitle->show();
                                dlg->m_availableVal->show();
                                dlg->m_availableVal->setText(formatByteSize(availBytes));
                            }
                        },
                        Qt::QueuedConnection);
                }
            }

          private:
            QPointer<FinderInfoDialog> m_dlg;
            std::shared_ptr<std::atomic_bool> m_cancel;
            QString m_path;
            bool m_showVol = false;
        };
        QThreadPool::globalInstance()->start(new StatsTask(self, cancel, dirPath, showVol));
    }
    else
    {
        const qint64 sz = fi.size();
        const QString human = formatByteSize(sz);
        m_headerSizeLabel->setText(human);
        m_sizeVal->setText(QStringLiteral("%1 (%2 bytes)").arg(human).arg(sz));
    }
}

void FinderInfoDialog::loadOpenWith()
{
    if (m_isDir || m_isSymlink || m_mimeType.isEmpty() || isUntrustedDesktopFile(m_path))
    {
        m_openWithCard->hide();
        return;
    }
    m_appCombo->clear();
    m_appCombo->setEnabled(false);
    m_setDefaultBtn->setEnabled(false);
    m_openWithStatus->setText(QStringLiteral("Looking up handlers…"));

    const QString mime = m_mimeType;
    QPointer<FinderInfoDialog> self(this);
    class MimeTask : public QRunnable
    {
      public:
        MimeTask(QPointer<FinderInfoDialog> dlg, QString m)
            : m_dlg(std::move(dlg)), m_mime(std::move(m))
        {
            setAutoDelete(true);
        }
        void run() override
        {
            QByteArray defOut;
            runCappedSubprocess(QStringLiteral("xdg-mime"),
                                {QStringLiteral("query"), QStringLiteral("default"), m_mime},
                                2000, 128LL * 1024 * 1024, 2, &defOut);
            const QString defId = QString::fromUtf8(defOut).trimmed();
            const QVector<AppHandler> handlers = findDesktopHandlersForMime(m_mime);
            if (QCoreApplication* app = QCoreApplication::instance())
            {
                QMetaObject::invokeMethod(
                    app,
                    [dlg = m_dlg, defId, handlers]() {
                        if (!dlg) return;
                        dlg->m_appCombo->clear();
                        int selIdx = -1;
                        for (int i = 0; i < handlers.size(); ++i)
                        {
                            dlg->m_appCombo->addItem(handlers[i].name, handlers[i].desktopId);
                            if (handlers[i].desktopId == defId)
                            {
                                selIdx = i;
                            }
                        }
                        if (handlers.isEmpty())
                        {
                            dlg->m_openWithStatus->setText(defId.isEmpty()
                                                               ? QStringLiteral("No registered applications found.")
                                                               : QStringLiteral("Current default: %1").arg(defId));
                            return;
                        }
                        if (selIdx >= 0)
                        {
                            dlg->m_appCombo->setCurrentIndex(selIdx);
                        }
                        dlg->m_appCombo->setEnabled(true);
                        dlg->m_setDefaultBtn->setEnabled(true);
                        dlg->m_openWithStatus->setText(defId.isEmpty() ? QString() : QStringLiteral("Default: %1").arg(defId));
                    },
                    Qt::QueuedConnection);
            }
        }

      private:
        QPointer<FinderInfoDialog> m_dlg;
        QString m_mime;
    };
    QThreadPool::globalInstance()->start(new MimeTask(self, mime));
}

void FinderInfoDialog::loadPermissions()
{
    struct stat st{};
    if (::lstat(QFile::encodeName(m_path).constData(), &st) != 0)
    {
        m_permNote->setText(QStringLiteral("Unable to read permissions."));
        m_ownerCombo->setEnabled(false);
        m_groupCombo->setEnabled(false);
        m_otherCombo->setEnabled(false);
        m_execCheck->setEnabled(false);
        return;
    }

    if (S_ISLNK(st.st_mode))
    {
        m_permNote->setText(QStringLiteral("Permissions cannot be changed on a symbolic link."));
        m_ownerCombo->setEnabled(false);
        m_groupCombo->setEnabled(false);
        m_otherCombo->setEnabled(false);
        m_execCheck->setEnabled(false);
        m_applyPermBtn->hide();
        return;
    }

    m_origMode = st.st_mode & 0777;
    const QString owner = resolveUserName(st.st_uid);
    const QString group = resolveGroupName(st.st_gid);
    m_canEditPerms = (st.st_uid == ::geteuid());

    m_permNote->setText(m_canEditPerms
                            ? QStringLiteral("Owner: %1 · Group: %2").arg(owner, group)
                            : QStringLiteral("Owner: %1 · Group: %2 (read-only)").arg(owner, group));

    m_ownerCombo->blockSignals(true);
    m_groupCombo->blockSignals(true);
    m_otherCombo->blockSignals(true);
    m_execCheck->blockSignals(true);

    m_ownerCombo->setCurrentIndex(rwxToComboIndex((m_origMode >> 6) & 7));
    m_groupCombo->setCurrentIndex(rwxToComboIndex((m_origMode >> 3) & 7));
    m_otherCombo->setCurrentIndex(rwxToComboIndex(m_origMode & 7));
    m_execCheck->setVisible(!m_isDir);
    m_execCheck->setChecked((m_origMode & S_IXUSR) != 0);

    m_ownerCombo->blockSignals(false);
    m_groupCombo->blockSignals(false);
    m_otherCombo->blockSignals(false);
    m_execCheck->blockSignals(false);

    m_ownerCombo->setEnabled(m_canEditPerms);
    m_groupCombo->setEnabled(m_canEditPerms);
    m_otherCombo->setEnabled(m_canEditPerms);
    m_execCheck->setEnabled(m_canEditPerms && !m_isDir);
    m_applyPermBtn->setEnabled(false);
}

mode_t FinderInfoDialog::computeSelectedMode() const
{
    mode_t u = comboIndexToRwx(m_ownerCombo->currentIndex(), m_isDir);
    mode_t g = comboIndexToRwx(m_groupCombo->currentIndex(), m_isDir);
    mode_t o = comboIndexToRwx(m_otherCombo->currentIndex(), m_isDir);
    if (!m_isDir && m_execCheck->isChecked())
    {
        if (u & 4) u |= 1;
        if (g & 4) g |= 1;
        if (o & 4) o |= 1;
    }
    return ((u & 7) << 6) | ((g & 7) << 3) | (o & 7);
}

void FinderInfoDialog::onPermControlChanged()
{
    if (!m_canEditPerms)
    {
        return;
    }
    m_applyPermBtn->setEnabled(computeSelectedMode() != m_origMode);
    m_permStatus->clear();
}

void FinderInfoDialog::applyEditedPermissions()
{
    const mode_t nextMode = computeSelectedMode();
    QString err;
    if (!applyPermissionsSafe(m_path, nextMode, &err))
    {
        m_permStatus->setText(QStringLiteral("Failed: %1").arg(err));
        return;
    }
    m_origMode = nextMode;
    m_applyPermBtn->setEnabled(false);
    m_permStatus->setText(QStringLiteral("Permissions updated (%1).").arg(QString::number(nextMode, 8)));
}

void FinderInfoDialog::applyNameChange()
{
    const QString nextName = m_nameEdit->text().trimmed();
    if (nextName.isEmpty())
    {
        m_nameEdit->setText(m_lastShownName);
        return;
    }
    if (nextName == m_lastShownName)
    {
        return;
    }

    if (isFinderDisplayAliasTarget(m_path))
    {
        if (!saveCustomLabel(finderConfigJsonPath(), m_path, nextName))
        {
            m_nameStatus->setText(QStringLiteral("Could not save display name."));
            m_nameEdit->setText(m_lastShownName);
            return;
        }
        m_lastShownName = nextName;
        m_nameLabel->setText(m_nameLabel->fontMetrics().elidedText(nextName, Qt::ElideMiddle, 200));
        m_nameLabel->setToolTip(nextName);
        setWindowTitle(QStringLiteral("%1 Info").arg(nextName));
        m_nameStatus->setText(QStringLiteral("Display name updated."));
        emit labelChanged(m_path, nextName);
        return;
    }

    QString newPath;
    QString err;
    const QString oldPath = m_path;
    if (!renameEntrySafe(oldPath, nextName, &newPath, &err))
    {
        m_nameStatus->setText(QStringLiteral("Rename failed: %1").arg(err));
        m_nameEdit->setText(m_lastShownName);
        return;
    }
    m_path = newPath;
    m_lastShownName = nextName;
    updateTagPathOnRename(finderTagsJsonPath(), oldPath, newPath);
    const QString disp = sanitizeDisplayName(nextName);
    m_nameLabel->setText(m_nameLabel->fontMetrics().elidedText(disp, Qt::ElideMiddle, 200));
    m_nameLabel->setToolTip(disp);
    setWindowTitle(QStringLiteral("%1 Info").arg(disp));
    m_nameStatus->setText(QStringLiteral("Renamed."));
    emit entryRenamed(oldPath, newPath);
}

void FinderInfoDialog::closeEvent(QCloseEvent* event)
{
    if (m_cancel)
    {
        m_cancel->store(true, std::memory_order_relaxed);
    }
    QDialog::closeEvent(event);
}
