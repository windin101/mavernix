// Shared AppStream catalog, AUR search, and package install/remove/launch
// backend for mavernix-app-store. Complements pkg-backend.{hpp,cpp} and
// invokes pamac/pacman/flatpak/gzip/gtk-launch strictly via argv (no shell),
// preserving complete verbatim error diagnostics for fault finding.

#pragma once

#include "pkg-backend.hpp"

#include <QByteArray>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <QVector>

class QIODevice;

namespace PkgBackend
{

struct CatalogApp
{
    QString id;
    QString name;
    QString summary;
    QString description;
    QString developer;
    QString license;
    QString homepage;
    QStringList categories;
    QString launchable;
    QString iconPath;
    QString iconName;

    QString repoPkgName;
    QString repoOrigin;
    QString flatpakId;
    QString flatpakOrigin;
    bool flatpakIsUser = false;
    QString aurPkgName;

    QString version;
    bool installedRepo = false;
    bool installedFlatpak = false;
    bool installedAur = false;

    bool isInstalled() const { return installedRepo || installedFlatpak || installedAur; }
    bool hasRepo() const { return !repoPkgName.isEmpty(); }
    bool hasFlatpak() const { return !flatpakId.isEmpty(); }
    bool hasAur() const { return !aurPkgName.isEmpty(); }
};

struct CatalogLoadResult
{
    QVector<CatalogApp> apps;
    QVector<PkgErrorInfo> errors;
    bool fromCache = false;
};

struct InstalledFlatpakInfo
{
    QString appId;
    QString name;
    QString version;
    QString origin;
    bool isUser = false;
};

QString normalizeStoreCategory(const QString& raw);
QString categoryDisplayName(const QString& categoryKey);
QStringList standardStoreCategories();

QVector<CatalogApp> parseAppStreamXml(QIODevice* device, bool isFlatpak, const QString& originHint,
    const QString& iconBaseDir);
QVector<CatalogApp> mergeCatalogApps(const QVector<CatalogApp>& repoApps, const QVector<CatalogApp>& flatpakApps);
QVector<CatalogApp> parsePamacSearchOutput(const QString& text, bool aurOnly);
QVector<InstalledFlatpakInfo> parseFlatpakListOutput(const QString& text);

QString defaultCatalogCachePath();
bool saveCatalogCache(const QVector<CatalogApp>& apps, const QVariantMap& fingerprint,
    const QString& pathOverride = QString());
bool loadCatalogCache(QVector<CatalogApp>& outApps, const QVariantMap& expectedFingerprint,
    const QString& pathOverride = QString());

QString detectPreferredFlathubScope();

class PkgCatalogManager : public QObject
{
    Q_OBJECT

  public:
    explicit PkgCatalogManager(QObject* parent = nullptr);
    ~PkgCatalogManager() override;

    bool isBusy() const { return m_opProc != nullptr; }
    bool isLoadingCatalog() const { return m_loadingCatalog; }
    bool isSearchingAur() const { return m_aurProc != nullptr; }

    void loadCatalogAsync(bool forceRebuild = false);
    void refreshInstalledStateAsync();
    void searchAur(const QString& query);
    void cancelAurSearch();

    void installApp(const CatalogApp& app, PkgSource chosenSource);
    void removeApp(const CatalogApp& app, PkgSource chosenSource);
    bool launchApp(const CatalogApp& app, PkgSource preferredSource, PkgErrorInfo* outError = nullptr);
    void cancelOperation();

  signals:
    void catalogLoadStarted();
    void catalogLoaded(const PkgBackend::CatalogLoadResult& result);
    void installedStateRefreshed(const QSet<QString>& repoPkgs,
        const QVector<PkgBackend::InstalledFlatpakInfo>& flatpaks,
        const QVector<PkgBackend::PkgErrorInfo>& errors);
    void aurSearchStarted();
    void aurSearchFinished(const QVector<PkgBackend::CatalogApp>& results, const PkgBackend::PkgErrorInfo& error);
    void operationStarted(const QString& title);
    void operationProgress(const QString& phase, int percent);
    void operationOutput(const QString& line, bool isError);
    void operationFinished(bool ok, const PkgBackend::PkgErrorInfo& error);

  private:
    void startProcessOperation(const QString& title, const QString& program, const QStringList& args);
    void parseOperationProgress(const QString& line);

    bool m_loadingCatalog = false;
    bool m_refreshingInstalled = false;
    bool m_destroyed = false;

    QPointer<QProcess> m_aurProc;
    QByteArray m_aurStdout;
    QByteArray m_aurStderr;
    QString m_aurCmd;

    QPointer<QProcess> m_opProc;
    bool m_opCancelled = false;
    QString m_opTitle;
    QString m_opCmd;
    QByteArray m_opStdout;
    QByteArray m_opStderr;
};

} // namespace PkgBackend
