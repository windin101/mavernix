// Shared Arch/Manjaro + Flatpak + optional AUR + Firmware update backend
// for mavernix-settings (Software Update) and mavernix-app-store.
// Invokes pamac/pacman/checkupdates/flatpak/fwupdmgr strictly via argv
// (never through a shell) and preserves complete verbatim error diagnostics.

#pragma once

#include <QByteArray>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QVector>
#include <functional>

namespace PkgBackend
{

enum class PkgSource
{
    Repo,
    Flatpak,
    Aur,
    Firmware,
};

struct PkgUpdateItem
{
    QString id;
    QString displayName;
    QString summary;
    QString iconName;
    QString currentVersion;
    QString newVersion;
    qint64 downloadBytes = 0;
    PkgSource source = PkgSource::Repo;
    QString origin;
    bool isKernel = false;
    bool isUserFlatpak = false;
    QString branch;
    QString remoteCommit;
};

struct PkgErrorInfo
{
    bool failed = false;
    QString title;
    QString command;
    int exitCode = 0;
    QString stdoutText;
    QString stderrText;
    QString timestamp;
};

struct UpdateCheckResult
{
    QVector<PkgUpdateItem> items;
    QVector<PkgErrorInfo> errors;
    qint64 checkedEpoch = 0;
    bool rebootRequired = false;
    QString backendName;
};

struct UpdatePrefs
{
    bool autoCheck = true;
    int checkIntervalHours = 6;
    bool includeFlatpak = true;
    bool includeAur = false;
    bool includeFirmware = true;
};

struct AppStreamEntry
{
    QString id;
    QString pkgName;
    QString name;
    QString summary;
    QString iconName;
    QStringList categories;
};

struct UpdateStepSpec
{
    QString label;
    QString program;
    QStringList args;
    bool isSystemRepo = false;
    bool isAur = false;
    bool isFlatpakSystem = false;
    bool isFlatpakUser = false;
    bool isFirmware = false;
};

QString sourceToString(PkgSource source);
PkgSource sourceFromString(const QString& raw);

qint64 parseHumanSize(const QString& text);
QString formatByteSize(qint64 bytes);
bool isKernelPackageName(const QString& pkgName);
bool isValidPkgName(const QString& name);
bool isValidFlatpakAppId(const QString& appId);
QString findTrustedSystemBinary(const QString& name);

QVector<PkgUpdateItem> parsePamacCheckUpdates(const QString& text);
QVector<PkgUpdateItem> parseCheckUpdatesOutput(const QString& text);
QVector<PkgUpdateItem> parseFlatpakUpdates(const QString& text, bool isUser);
QString parseFlatpakInfoAltId(const QString& infoText);
bool isFlatpakOciAlreadyInstalled(const QString& remoteCommit, const QString& installedAltId);
QVector<PkgUpdateItem> filterAlreadyInstalledFlatpakOciUpdates(
    const QVector<PkgUpdateItem>& items,
    const std::function<QString(const PkgUpdateItem&)>& lookupInstalledAltId);
QVector<PkgUpdateItem> parseFwupdUpdatesJson(const QByteArray& json);
QVector<UpdateStepSpec> planAllUpdateSteps(const UpdateCheckResult& current, bool includeAur,
                                           const QString& pamacBin, const QString& pkexecBin,
                                           const QString& pacmanBin, const QString& flatpakBin,
                                           const QString& fwupdBin, QVector<PkgErrorInfo>* planningErrors = nullptr);

QHash<QString, AppStreamEntry> loadAppStreamByPkgName();

QString formatDiagnosticReport(const PkgErrorInfo& err, const QString& osInfo = QString());
QString formatMultiDiagnosticReport(const QVector<PkgErrorInfo>& errors, const QString& osInfo = QString());

QString defaultCachePath();
QString defaultPrefsPath();
UpdateCheckResult loadCachedUpdateStatus(const QString& pathOverride = QString());
bool saveCachedUpdateStatus(const UpdateCheckResult& result, const QString& pathOverride = QString());
UpdatePrefs loadUpdatePrefs(const QString& pathOverride = QString());
bool saveUpdatePrefs(const UpdatePrefs& prefs, const QString& pathOverride = QString());

bool detectRunningKernelMismatch();
QString detectAvailableBackendName();

class PkgUpdateManager : public QObject
{
    Q_OBJECT

  public:
    explicit PkgUpdateManager(QObject* parent = nullptr);
    ~PkgUpdateManager() override;

    bool isBusy() const { return m_activeProc != nullptr; }

    void checkForUpdates(const UpdatePrefs& prefs);
    void runAllUpdates(const UpdateCheckResult& current, bool includeAur);
    void runSingleFlatpakUpdate(const QString& appId, bool isUser);
    void runSingleAurUpdate(const QString& pkgName);
    void cancelOperation();

    QVector<PkgErrorInfo> lastOperationErrors() const { return m_opErrors; }
    bool lastOperationHadPartialSuccess() const { return m_opSucceededSteps > 0; }

  signals:
    void checkStarted();
    void checkFinished(const PkgBackend::UpdateCheckResult& result);
    void operationStarted(const QString& title);
    void operationProgress(const QString& phase, int percent);
    void operationOutput(const QString& line, bool isError);
    void operationFinished(bool ok, const PkgBackend::PkgErrorInfo& error, bool rebootRequired);

  private:
    using Step = UpdateStepSpec;

    void runNextCheckStep();
    void runNextOpStep();
    void parseAndEmitProgress(const QString& line);

    QPointer<QProcess> m_activeProc;
    bool m_cancelled = false;

    // Check queue state
    bool m_checking = false;
    QVector<Step> m_checkQueue;
    UpdateCheckResult m_checkAccum;

    // Operation queue state
    QVector<Step> m_opQueue;
    int m_opTotalSteps = 0;
    int m_opDoneSteps = 0;
    int m_opSucceededSteps = 0;
    bool m_opSawKernelUpdate = false;
    QVector<PkgErrorInfo> m_opErrors;
    QByteArray m_opStdoutAccum;
    QByteArray m_opStderrAccum;
    QString m_opCurrentCmd;
    QString m_opCurrentLabel;
};

} // namespace PkgBackend
