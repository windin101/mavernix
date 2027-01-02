#include "finder-connect.hpp"

#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>
#include <QVBoxLayout>

namespace
{

const QStringList kAllowedSchemes = {
    QStringLiteral("smb"),
    QStringLiteral("sftp"),
    QStringLiteral("ssh"),
    QStringLiteral("dav"),
    QStringLiteral("davs"),
    QStringLiteral("ftp"),
    QStringLiteral("nfs"),
    QStringLiteral("afp"),
};

} // namespace

bool isAllowedServerUri(const QString& rawUri, QString* normalizedOut, QString* errorOut)
{
    const QString trimmed = rawUri.trimmed();
    if (trimmed.isEmpty())
    {
        if (errorOut) *errorOut = QStringLiteral("Enter a server address.");
        return false;
    }
    for (const QChar ch : trimmed)
    {
        if (ch.isSpace() || ch.unicode() < 0x20 || ch.unicode() == 0x7f)
        {
            if (errorOut) *errorOut = QStringLiteral("Server address cannot contain spaces or control characters.");
            return false;
        }
    }
    const QUrl url(trimmed, QUrl::StrictMode);
    const QString scheme = url.scheme().toLower();
    if (!url.isValid() || !kAllowedSchemes.contains(scheme))
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Supported protocols: smb://, sftp://, davs://, dav://, nfs://, ftp://, afp://.");
        }
        return false;
    }
    if (url.host().trimmed().isEmpty())
    {
        if (errorOut) *errorOut = QStringLiteral("Server address must include a hostname.");
        return false;
    }
    if (normalizedOut)
    {
        *normalizedOut = url.toString(QUrl::None);
    }
    return true;
}

FinderConnectDialog::FinderConnectDialog(const FinderThemeSpec& spec, QWidget* parent)
    : QDialog(parent, Qt::Dialog)
{
    setWindowTitle(QStringLiteral("Connect to Server"));
    resize(480, 340);
    setStyleSheet(finderDialogStylesheet(spec));

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 16, 16, 14);
    root->setSpacing(10);

    auto* addrLabel = new QLabel(QStringLiteral("Server Address:"), this);
    QFont bf = addrLabel->font();
    bf.setBold(true);
    addrLabel->setFont(bf);
    root->addWidget(addrLabel);

    auto* addrRow = new QHBoxLayout();
    m_addressEdit = new QLineEdit(this);
    m_addressEdit->setPlaceholderText(QStringLiteral("smb://server/share, sftp://user@host/path, davs://host/path, nfs://host/export"));
    m_recentCombo = new QComboBox(this);
    m_recentCombo->setFixedWidth(96);
    m_recentCombo->addItem(QStringLiteral("Recent"));
    applyFinderComboPalette(m_recentCombo, spec);
    addrRow->addWidget(m_addressEdit, 1);
    addrRow->addWidget(m_recentCombo);
    root->addLayout(addrRow);

    auto* favLabel = new QLabel(QStringLiteral("Favorite Servers:"), this);
    root->addWidget(favLabel);

    m_favList = new QListWidget(this);
    m_favList->setSelectionMode(QAbstractItemView::SingleSelection);
    root->addWidget(m_favList, 1);

    m_busyBar = new QProgressBar(this);
    m_busyBar->setRange(0, 0);
    m_busyBar->setFixedHeight(6);
    m_busyBar->hide();
    root->addWidget(m_busyBar);

    m_statusLabel = new QLabel(this);
    m_statusLabel->setTextFormat(Qt::PlainText);
    m_statusLabel->setWordWrap(true);
    m_statusLabel->setStyleSheet(QStringLiteral("color: %1; font-size: 12px;")
                                     .arg(spec.mutedText.name(QColor::HexArgb)));
    root->addWidget(m_statusLabel);

    auto* btnRow = new QHBoxLayout();
    m_addFavBtn = new QPushButton(QStringLiteral("+"), this);
    m_addFavBtn->setFixedWidth(32);
    m_addFavBtn->setToolTip(QStringLiteral("Add to Favorite Servers"));
    m_removeFavBtn = new QPushButton(QStringLiteral("−"), this);
    m_removeFavBtn->setFixedWidth(32);
    m_removeFavBtn->setToolTip(QStringLiteral("Remove selected favorite"));
    auto* cancelBtn = new QPushButton(QStringLiteral("Cancel"), this);
    m_connectBtn = new QPushButton(QStringLiteral("Connect"), this);
    m_connectBtn->setDefault(true);

    btnRow->addWidget(m_addFavBtn);
    btnRow->addWidget(m_removeFavBtn);
    btnRow->addStretch(1);
    btnRow->addWidget(cancelBtn);
    btnRow->addWidget(m_connectBtn);
    root->addLayout(btnRow);

    connect(m_addFavBtn, &QPushButton::clicked, this, &FinderConnectDialog::addFavorite);
    connect(m_removeFavBtn, &QPushButton::clicked, this, &FinderConnectDialog::removeFavorite);
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_connectBtn, &QPushButton::clicked, this, &FinderConnectDialog::startConnect);
    connect(m_addressEdit, &QLineEdit::returnPressed, this, &FinderConnectDialog::startConnect);
    connect(m_favList, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        if (item) m_addressEdit->setText(item->text());
    });
    connect(m_favList, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) {
        if (item)
        {
            m_addressEdit->setText(item->text());
            startConnect();
        }
    });
    connect(m_recentCombo, QOverload<int>::of(&QComboBox::activated), this, [this](int idx) {
        if (idx > 0)
        {
            m_addressEdit->setText(m_recentCombo->itemText(idx));
            m_recentCombo->setCurrentIndex(0);
        }
    });

    loadServers();
}

FinderConnectDialog::~FinderConnectDialog()
{
    if (m_mountProc && m_mountProc->state() != QProcess::NotRunning)
    {
        m_mountProc->kill();
        m_mountProc->waitForFinished(500);
    }
}

QString FinderConnectDialog::serversJsonPath()
{
    const QString cfg = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation);
    return QDir(cfg).filePath(QStringLiteral("mavernix/finder-servers.json"));
}

void FinderConnectDialog::loadServers()
{
    m_favorites.clear();
    m_recents.clear();
    QFile f(serversJsonPath());
    if (f.open(QIODevice::ReadOnly))
    {
        const QJsonObject obj = QJsonDocument::fromJson(f.readAll()).object();
        for (const QJsonValue& v : obj.value(QStringLiteral("favorites")).toArray())
        {
            const QString s = v.toString().trimmed();
            if (!s.isEmpty() && !m_favorites.contains(s)) m_favorites.append(s);
        }
        for (const QJsonValue& v : obj.value(QStringLiteral("recents")).toArray())
        {
            const QString s = v.toString().trimmed();
            if (!s.isEmpty() && !m_recents.contains(s)) m_recents.append(s);
        }
    }
    m_favList->clear();
    m_favList->addItems(m_favorites);
    while (m_recentCombo->count() > 1) m_recentCombo->removeItem(1);
    for (const QString& r : m_recents) m_recentCombo->addItem(r);
}

void FinderConnectDialog::saveServers() const
{
    const QString path = serversJsonPath();
    QDir().mkpath(QFileInfo(path).absolutePath());
    QJsonObject obj;
    obj.insert(QStringLiteral("favorites"), QJsonArray::fromStringList(m_favorites));
    obj.insert(QStringLiteral("recents"), QJsonArray::fromStringList(m_recents));
    QSaveFile f(path);
    if (f.open(QIODevice::WriteOnly))
    {
        f.write(QJsonDocument(obj).toJson(QJsonDocument::Indented));
        f.commit();
    }
}

void FinderConnectDialog::addFavorite()
{
    QString normalized;
    QString err;
    if (!isAllowedServerUri(m_addressEdit->text(), &normalized, &err))
    {
        m_statusLabel->setText(err);
        return;
    }
    if (!m_favorites.contains(normalized))
    {
        m_favorites.append(normalized);
        m_favList->addItem(normalized);
        saveServers();
    }
    m_statusLabel->setText(QStringLiteral("Added to Favorite Servers."));
}

void FinderConnectDialog::removeFavorite()
{
    const int row = m_favList->currentRow();
    if (row < 0 || row >= m_favorites.size()) return;
    m_favorites.removeAt(row);
    delete m_favList->takeItem(row);
    saveServers();
}

QString FinderConnectDialog::resolveGvfsMountPath(const QString& uri) const
{
    const QUrl url(uri);
    const QString scheme = url.scheme().toLower();
    const QString host = url.host().toLower();
    const QString runtimeDir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (!runtimeDir.isEmpty())
    {
        QDir gvfsDir(QDir(runtimeDir).filePath(QStringLiteral("gvfs")));
        if (gvfsDir.exists())
        {
            const QFileInfoList entries = gvfsDir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot);
            for (const QFileInfo& fi : entries)
            {
                const QString name = fi.fileName().toLower();
                if (name.contains(scheme) && name.contains(host))
                {
                    return fi.absoluteFilePath();
                }
            }
            if (entries.size() == 1)
            {
                return entries.first().absoluteFilePath();
            }
        }
    }
    QFile mounts(QStringLiteral("/proc/mounts"));
    if (mounts.open(QIODevice::ReadOnly))
    {
        const QString text = QString::fromUtf8(mounts.readAll());
        for (const QString& line : text.split(QLatin1Char('\n'), Qt::SkipEmptyParts))
        {
            if (line.toLower().contains(host))
            {
                const QStringList parts = line.split(QLatin1Char(' '), Qt::SkipEmptyParts);
                if (parts.size() >= 2 && QDir(parts[1]).exists())
                {
                    return parts[1];
                }
            }
        }
    }
    return QString();
}

void FinderConnectDialog::startConnect()
{
    QString normalized;
    QString err;
    if (!isAllowedServerUri(m_addressEdit->text(), &normalized, &err))
    {
        m_statusLabel->setText(err);
        return;
    }

    m_activeUri = normalized;
    m_recents.removeAll(normalized);
    m_recents.prepend(normalized);
    while (m_recents.size() > 10) m_recents.removeLast();
    saveServers();

    m_busyBar->show();
    m_connectBtn->setEnabled(false);
    m_statusLabel->setText(QStringLiteral("Connecting to %1…").arg(normalized));

    if (m_mountProc)
    {
        m_mountProc->deleteLater();
    }
    m_mountProc = new QProcess(this);
    connect(m_mountProc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this](int exitCode, QProcess::ExitStatus exitStatus) {
                m_busyBar->hide();
                m_connectBtn->setEnabled(true);
                const QString errOut = QString::fromUtf8(m_mountProc->readAllStandardError()).trimmed();
                if (exitStatus == QProcess::NormalExit && exitCode == 0)
                {
                    const QString mountPath = resolveGvfsMountPath(m_activeUri);
                    if (!mountPath.isEmpty())
                    {
                        emit serverMounted(mountPath);
                        accept();
                        return;
                    }
                    m_statusLabel->setText(QStringLiteral("Connected, but could not locate the mount folder."));
                    return;
                }
                // If already mounted, try resolving directly.
                if (errOut.contains(QLatin1String("already mounted"), Qt::CaseInsensitive))
                {
                    const QString mountPath = resolveGvfsMountPath(m_activeUri);
                    if (!mountPath.isEmpty())
                    {
                        emit serverMounted(mountPath);
                        accept();
                        return;
                    }
                }
                m_statusLabel->setText(errOut.isEmpty()
                                           ? QStringLiteral("Connection failed (exit code %1).").arg(exitCode)
                                           : errOut);
            });
    connect(m_mountProc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError) {
        m_busyBar->hide();
        m_connectBtn->setEnabled(true);
        m_statusLabel->setText(QStringLiteral("Could not launch gio to mount the server."));
    });
    m_mountProc->start(QStringLiteral("gio"), {QStringLiteral("mount"), normalized});
}
