// AccountsService D-Bus + Polkit user administration helpers and Howdy face
// authentication configuration/model helpers for mavernix-settings UsersPane.

#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QVector>

namespace UsersAdmin
{

struct UserAccount
{
    qint64 uid = -1;
    QString username;
    QString fullName;
    QString homeDir;
    QString loginShell;
    QString passwordHint;
    QString dbusPath;
    QStringList supplementaryGroups;
    bool isAdmin = false;
    bool isCurrent = false;
    bool isLocked = false;
    bool autoLogin = false;
};

struct AdminOpResult
{
    bool ok = false;
    QString title;
    QString command;
    int exitCode = 0;
    QString stdoutText;
    QString stderrText;
};

bool isValidUsername(const QString& username);
bool isValidFullName(const QString& name);
QStringList loadAvailableShells(const QString& shellsPath = QStringLiteral("/etc/shells"));
QString hashPassword(const QString& password, QString* outError = nullptr);
QString hashPasswordSha512(const QString& password, QString* outError = nullptr);
bool canDemoteOrDeleteAccount(const QVector<UserAccount>& all, const QString& targetUsername, bool isDelete,
    QString* reasonOut = nullptr);
QStringList commonSupplementaryGroups(const QStringList& extraCurrent = {});

QVector<UserAccount> enumerateAccounts();

AdminOpResult createUser(const QString& username, const QString& fullName, bool isAdmin, const QString& password,
    const QString& passwordHint, const QString& shell);
AdminOpResult deleteUser(qint64 uid, bool removeHomeFiles);
AdminOpResult setRealName(const QString& dbusPath, const QString& username, const QString& fullName);
AdminOpResult setAccountType(const QString& dbusPath, bool isAdmin);
AdminOpResult setPassword(const QString& dbusPath, const QString& password, const QString& hint);
AdminOpResult setLocked(const QString& dbusPath, bool locked);
AdminOpResult setAutomaticLogin(const QString& dbusPath, bool enabled);
AdminOpResult setLoginShell(const QString& dbusPath, const QString& shell);
AdminOpResult setIconFile(const QString& dbusPath, const QString& iconPath);
AdminOpResult setSupplementaryGroups(const QString& username, const QStringList& groups);

} // namespace UsersAdmin

namespace HowdyAdmin
{

struct HowdyModel
{
    int id = -1;
    QString label;
    qint64 createdEpoch = 0;
};

struct HowdyConfig
{
    bool installed = false;
    bool readable = false;
    bool disabled = false;
    QString devicePath;
    double certainty = 3.5;
    int timeout = 4;
    int darkThreshold = 60;
    bool detectionNotice = true;
    bool abortIfSsh = true;
    bool abortIfLidClosed = true;
};

struct VideoDeviceInfo
{
    QString path;
    QString name;
};

HowdyConfig parseHowdyConfigIni(const QString& iniText);
QVector<HowdyModel> parseHowdyModelsJson(const QByteArray& json);
QString sanitizeHowdyLabel(const QString& raw);
bool isAllowedHowdySettingKey(const QString& key);
bool isValidVideoDevicePath(const QString& path);

bool isHowdyInstalled();
HowdyConfig loadHowdyConfig(const QString& configPath = QStringLiteral("/etc/howdy/config.ini"));
QVector<HowdyModel> loadHowdyModelsForUser(const QString& username,
    const QString& modelsDir = QStringLiteral("/etc/howdy/models"));
QVector<VideoDeviceInfo> enumerateVideoDevices();

} // namespace HowdyAdmin
