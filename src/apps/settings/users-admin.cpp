#include "users-admin.hpp"

#include <crypt.h>
#include <grp.h>
#include <pwd.h>
#include <string.h>
#include <unistd.h>

#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusReply>
#include <QDBusVariant>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>

#include <algorithm>
#include <vector>

namespace UsersAdmin
{

namespace
{

const char* const kAccountsService = "org.freedesktop.Accounts";
const char* const kAccountsPath = "/org/freedesktop/Accounts";
const char* const kAccountsIface = "org.freedesktop.Accounts";
const char* const kAccountsUserIface = "org.freedesktop.Accounts.User";

bool isAdminGroupName(const QString& name)
{
    return name == QLatin1String("wheel") || name == QLatin1String("sudo");
}

QStringList groupsForPasswd(const struct passwd* pw, bool& outIsAdmin)
{
    outIsAdmin = false;
    QStringList out;
    if (pw == nullptr)
    {
        return out;
    }
    int ngroups = 16;
    std::vector<gid_t> gids(ngroups);
    if (getgrouplist(pw->pw_name, pw->pw_gid, gids.data(), &ngroups) == -1)
    {
        gids.resize(ngroups);
        getgrouplist(pw->pw_name, pw->pw_gid, gids.data(), &ngroups);
    }
    QSet<QString> seen;
    for (int i = 0; i < ngroups; ++i)
    {
        if (gids[i] == pw->pw_gid)
        {
            continue;
        }
        struct group* gr = getgrgid(gids[i]);
        if (gr != nullptr)
        {
            const QString gname = QString::fromLocal8Bit(gr->gr_name);
            if (isAdminGroupName(gname))
            {
                outIsAdmin = true;
            }
            if (!seen.contains(gname))
            {
                seen.insert(gname);
                out.append(gname);
            }
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

QDBusMessage callAccountsDbus(const QString& path, const QString& iface, const QString& method,
    const QVariantList& args, bool interactiveAuth = true)
{
    QDBusMessage msg = QDBusMessage::createMethodCall(QLatin1String(kAccountsService), path, iface, method);
    msg.setArguments(args);
    msg.setInteractiveAuthorizationAllowed(interactiveAuth);
    return QDBusConnection::systemBus().call(msg, QDBus::Block, 60000);
}

QVariant readDbusProperty(const QString& path, const QString& iface, const QString& propName)
{
    QDBusMessage msg = QDBusMessage::createMethodCall(QLatin1String(kAccountsService), path,
        QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
    msg << iface << propName;
    const QDBusMessage reply = QDBusConnection::systemBus().call(msg, QDBus::Block, 5000);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty())
    {
        return {};
    }
    const QDBusVariant dv = reply.arguments().first().value<QDBusVariant>();
    return dv.variant();
}

AdminOpResult dbusResultFromReply(const QDBusMessage& reply, const QString& title, const QString& descCmd)
{
    AdminOpResult res;
    res.command = descCmd;
    if (reply.type() == QDBusMessage::ReplyMessage)
    {
        res.ok = true;
        return res;
    }
    res.ok = false;
    res.title = title;
    res.exitCode = -1;
    res.stderrText = reply.errorName().isEmpty()
                         ? reply.errorMessage()
                         : (reply.errorName() + QStringLiteral(": ") + reply.errorMessage());
    return res;
}

AdminOpResult runPkexec(const QString& title, const QString& program, const QStringList& args)
{
    AdminOpResult res;
    if (!program.startsWith(QLatin1Char('/')))
    {
        res.title = title;
        res.exitCode = -1;
        res.stderrText = QStringLiteral("Refusing to run non-absolute helper path: %1").arg(program);
        return res;
    }
    const QString pkexecBin = QStringLiteral("/usr/bin/pkexec");
    if (!QFileInfo(pkexecBin).isExecutable())
    {
        res.title = title;
        res.exitCode = -1;
        res.stderrText = QStringLiteral("/usr/bin/pkexec is not installed or not executable.");
        return res;
    }
    res.command = pkexecBin + QLatin1Char(' ') + program + QLatin1Char(' ') + args.join(QLatin1Char(' '));
    QProcess proc;
    proc.setChildProcessModifier([]() { ::setsid(); });
    proc.start(pkexecBin, QStringList{program} + args);
    if (!proc.waitForStarted(10000))
    {
        res.title = title;
        res.exitCode = -1;
        res.stderrText = proc.errorString();
        return res;
    }
    if (!proc.waitForFinished(60000))
    {
        proc.kill();
        proc.waitForFinished(2000);
        res.title = title;
        res.exitCode = -2;
        res.stderrText = QStringLiteral("Authorization or command timed out.");
        return res;
    }
    res.exitCode = proc.exitCode();
    res.stdoutText = QString::fromUtf8(proc.readAllStandardOutput()).trimmed();
    res.stderrText = QString::fromUtf8(proc.readAllStandardError()).trimmed();
    if (proc.exitStatus() == QProcess::NormalExit && res.exitCode == 0)
    {
        res.ok = true;
        return res;
    }
    res.title = title;
    return res;
}

QString findTrustedAdminBinary(const QString& name)
{
    if (name.isEmpty() || name.contains(QLatin1Char('/')) || name.contains(QLatin1String("..")))
    {
        return {};
    }
    for (const QString& dir : {QStringLiteral("/usr/bin"), QStringLiteral("/usr/sbin")})
    {
        const QString candidate = dir + QLatin1Char('/') + name;
        const QFileInfo fi(candidate);
        if (fi.exists() && fi.isExecutable() && !fi.isDir())
        {
            return candidate;
        }
    }
    return {};
}

void wipeQString(QString& s)
{
    if (!s.isEmpty())
    {
        explicit_bzero(s.data(), static_cast<size_t>(s.size()) * sizeof(QChar));
        s.clear();
    }
}

QString hashPasswordWithPrefix(const QString& password, const char* prefix, unsigned long count, QString* outError)
{
    if (password.isEmpty())
    {
        if (outError) *outError = QStringLiteral("Password must not be empty.");
        return {};
    }

    char randBytes[16];
    quint32* words = reinterpret_cast<quint32*>(randBytes);
    QRandomGenerator::system()->fillRange(words, 4);

    char saltBuf[CRYPT_GENSALT_OUTPUT_SIZE];
    memset(saltBuf, 0, sizeof(saltBuf));
    if (crypt_gensalt_rn(prefix, count, randBytes, static_cast<int>(sizeof(randBytes)), saltBuf,
            static_cast<int>(sizeof(saltBuf))) == nullptr)
    {
        explicit_bzero(randBytes, sizeof(randBytes));
        if (outError) *outError = QStringLiteral("Failed to generate password salt.");
        return {};
    }
    explicit_bzero(randBytes, sizeof(randBytes));

    QByteArray pwBytes = password.toUtf8();
    struct crypt_data cdata;
    memset(&cdata, 0, sizeof(cdata));
    const char* hashed = crypt_r(pwBytes.constData(), saltBuf, &cdata);
    const QString result = hashed ? QString::fromLatin1(hashed) : QString();

    explicit_bzero(pwBytes.data(), static_cast<size_t>(pwBytes.size()));
    explicit_bzero(&cdata, sizeof(cdata));
    explicit_bzero(saltBuf, sizeof(saltBuf));

    if (result.isEmpty() || !result.startsWith(QLatin1String(prefix)))
    {
        if (outError) *outError = QStringLiteral("crypt_r failed to hash password.");
        return {};
    }
    return result;
}

AdminOpResult setPasswordHash(const QString& dbusPath, QString& pwHash, const QString& hint)
{
    if (dbusPath.isEmpty())
    {
        wipeQString(pwHash);
        return {false, QStringLiteral("AccountsService unavailable"), QString(), -1, {},
            QStringLiteral("Could not locate user object in org.freedesktop.Accounts.")};
    }
    const QDBusMessage reply = callAccountsDbus(dbusPath, QLatin1String(kAccountsUserIface),
        QStringLiteral("SetPassword"), {pwHash, hint});
    wipeQString(pwHash);
    return dbusResultFromReply(reply, QStringLiteral("Failed to change password"),
        QStringLiteral("org.freedesktop.Accounts.User.SetPassword(<redacted>, hint)"));
}

} // namespace

bool isValidUsername(const QString& username)
{
    static const QRegularExpression re(QStringLiteral("^[a-z_][a-z0-9_-]{0,31}$"));
    if (!re.match(username).hasMatch())
    {
        return false;
    }
    if (username == QLatin1String("root"))
    {
        return false;
    }
    return true;
}

bool isValidFullName(const QString& name)
{
    return name.size() <= 128 && !name.contains(QLatin1Char(':')) && !name.contains(QLatin1Char(',')) &&
           !name.contains(QLatin1Char('\n')) && !name.contains(QLatin1Char('\r'));
}

QStringList loadAvailableShells(const QString& shellsPath)
{
    QStringList shells;
    QFile f(shellsPath);
    if (f.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        const QString text = QString::fromUtf8(f.readAll());
        for (const QString& raw : text.split(QLatin1Char('\n')))
        {
            const QString line = raw.trimmed();
            if (line.isEmpty() || line.startsWith(QLatin1Char('#')))
            {
                continue;
            }
            if (!shells.contains(line))
            {
                shells.append(line);
            }
        }
    }
    if (shells.isEmpty())
    {
        shells = {QStringLiteral("/bin/bash"), QStringLiteral("/usr/bin/zsh"), QStringLiteral("/bin/sh")};
    }
    return shells;
}

QString hashPassword(const QString& password, QString* outError)
{
    QString err;
    const QString yescrypt = hashPasswordWithPrefix(password, "$y$", 0, &err);
    if (!yescrypt.isEmpty())
    {
        return yescrypt;
    }
    return hashPasswordSha512(password, outError);
}

QString hashPasswordSha512(const QString& password, QString* outError)
{
    return hashPasswordWithPrefix(password, "$6$", 100000, outError);
}

bool canDemoteOrDeleteAccount(const QVector<UserAccount>& all, const QString& targetUsername, bool isDelete,
    QString* reasonOut)
{
    const UserAccount* target = nullptr;
    int adminCount = 0;
    for (const UserAccount& acc : all)
    {
        if (acc.isAdmin && !acc.isLocked)
        {
            ++adminCount;
        }
        if (acc.username == targetUsername)
        {
            target = &acc;
        }
    }
    if (target == nullptr)
    {
        if (reasonOut) *reasonOut = QStringLiteral("User account not found.");
        return false;
    }
    if (isDelete && target->isCurrent)
    {
        if (reasonOut) *reasonOut = QStringLiteral("You cannot delete the account you are currently signed in as.");
        return false;
    }
    if (target->isAdmin && !target->isLocked && adminCount <= 1)
    {
        if (reasonOut)
        {
            *reasonOut = isDelete ? QStringLiteral("You cannot delete the last administrator account.")
                                  : QStringLiteral("You cannot remove administrator rights from the last administrator.");
        }
        return false;
    }
    return true;
}

QStringList commonSupplementaryGroups(const QStringList& extraCurrent)
{
    static const QStringList kSuggested = {
        QStringLiteral("wheel"),
        QStringLiteral("video"),
        QStringLiteral("audio"),
        QStringLiteral("input"),
        QStringLiteral("storage"),
        QStringLiteral("optical"),
        QStringLiteral("lp"),
        QStringLiteral("scanner"),
        QStringLiteral("docker"),
        QStringLiteral("libvirt"),
        QStringLiteral("kvm"),
        QStringLiteral("uucp"),
        QStringLiteral("plugdev"),
        QStringLiteral("users"),
        QStringLiteral("network"),
        QStringLiteral("adbusers"),
    };

    QSet<QString> existing;
    setgrent();
    while (struct group* gr = getgrent())
    {
        existing.insert(QString::fromLocal8Bit(gr->gr_name));
    }
    endgrent();

    QStringList out;
    for (const QString& g : kSuggested)
    {
        if (existing.contains(g) && !out.contains(g))
        {
            out.append(g);
        }
    }
    for (const QString& g : extraCurrent)
    {
        if (!out.contains(g))
        {
            out.append(g);
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

QVector<UserAccount> enumerateAccounts()
{
    QVector<UserAccount> list;
    const uid_t myUid = getuid();

    auto buildFromPasswd = [myUid](const struct passwd* pw) -> UserAccount {
        UserAccount acc;
        acc.uid = static_cast<qint64>(pw->pw_uid);
        acc.username = QString::fromLocal8Bit(pw->pw_name);
        acc.fullName = QString::fromLocal8Bit(pw->pw_gecos).section(QLatin1Char(','), 0, 0);
        acc.homeDir = QString::fromLocal8Bit(pw->pw_dir);
        acc.loginShell = QString::fromLocal8Bit(pw->pw_shell);
        acc.supplementaryGroups = groupsForPasswd(pw, acc.isAdmin);
        acc.isCurrent = (pw->pw_uid == myUid);

        // Enrich with AccountsService D-Bus properties when available.
        const QDBusMessage findReply = callAccountsDbus(QLatin1String(kAccountsPath), QLatin1String(kAccountsIface),
            QStringLiteral("FindUserById"), {QVariant::fromValue(acc.uid)}, false);
        if (findReply.type() == QDBusMessage::ReplyMessage && !findReply.arguments().isEmpty())
        {
            const QString objPath = findReply.arguments().first().value<QDBusObjectPath>().path();
            if (!objPath.isEmpty())
            {
                acc.dbusPath = objPath;
                const QVariant realName = readDbusProperty(objPath, QLatin1String(kAccountsUserIface),
                    QStringLiteral("RealName"));
                if (realName.isValid() && !realName.toString().isEmpty())
                {
                    acc.fullName = realName.toString();
                }
                const QVariant accType = readDbusProperty(objPath, QLatin1String(kAccountsUserIface),
                    QStringLiteral("AccountType"));
                if (accType.isValid())
                {
                    acc.isAdmin = (accType.toInt() == 1);
                }
                const QVariant locked = readDbusProperty(objPath, QLatin1String(kAccountsUserIface),
                    QStringLiteral("Locked"));
                if (locked.isValid())
                {
                    acc.isLocked = locked.toBool();
                }
                const QVariant autoLogin = readDbusProperty(objPath, QLatin1String(kAccountsUserIface),
                    QStringLiteral("AutomaticLogin"));
                if (autoLogin.isValid())
                {
                    acc.autoLogin = autoLogin.toBool();
                }
                const QVariant hint = readDbusProperty(objPath, QLatin1String(kAccountsUserIface),
                    QStringLiteral("PasswordHint"));
                if (hint.isValid())
                {
                    acc.passwordHint = hint.toString();
                }
                const QVariant shell = readDbusProperty(objPath, QLatin1String(kAccountsUserIface),
                    QStringLiteral("Shell"));
                if (shell.isValid() && !shell.toString().isEmpty())
                {
                    acc.loginShell = shell.toString();
                }
            }
        }
        return acc;
    };

    if (struct passwd* selfPw = getpwuid(myUid))
    {
        list.append(buildFromPasswd(selfPw));
    }

    setpwent();
    while (struct passwd* entry = getpwent())
    {
        if (entry->pw_uid < 1000 || entry->pw_uid >= 65534 || entry->pw_uid == myUid)
        {
            continue;
        }
        list.append(buildFromPasswd(entry));
    }
    endpwent();
    return list;
}

AdminOpResult createUser(const QString& username, const QString& fullName, bool isAdmin, const QString& password,
    const QString& passwordHint, const QString& shell)
{
    if (!isValidUsername(username))
    {
        return {false, QStringLiteral("Invalid username"), QString(), -1, {},
            QStringLiteral("Use lowercase letters, digits, '-' or '_' starting with a letter or '_' (max 32 chars).")};
    }
    if (!isValidFullName(fullName))
    {
        return {false, QStringLiteral("Invalid full name"), QString(), -1, {},
            QStringLiteral("Full name cannot contain ':', ',', or newlines (max 128 chars).")};
    }
    QString hashErr;
    QString pwHash = password.isEmpty() ? QString() : hashPassword(password, &hashErr);
    if (!password.isEmpty() && pwHash.isEmpty())
    {
        return {false, QStringLiteral("Failed to hash password"), QString(), -1, {}, hashErr};
    }

    const int accType = isAdmin ? 1 : 0;
    const QDBusMessage reply = callAccountsDbus(QLatin1String(kAccountsPath), QLatin1String(kAccountsIface),
        QStringLiteral("CreateUser"), {username, fullName, accType});
    AdminOpResult res = dbusResultFromReply(reply, QStringLiteral("Failed to create user '%1'").arg(username),
        QStringLiteral("org.freedesktop.Accounts.CreateUser(%1, %2, %3)").arg(username, fullName).arg(accType));
    if (!res.ok)
    {
        wipeQString(pwHash);
        return res;
    }

    const QString objPath = reply.arguments().isEmpty()
                                ? QString()
                                : reply.arguments().first().value<QDBusObjectPath>().path();
    if (!objPath.isEmpty())
    {
        if (!pwHash.isEmpty())
        {
            const AdminOpResult pwRes = setPasswordHash(objPath, pwHash, passwordHint);
            if (!pwRes.ok)
            {
                return pwRes;
            }
        }
        if (!shell.isEmpty())
        {
            const AdminOpResult shRes = setLoginShell(objPath, shell);
            if (!shRes.ok)
            {
                return shRes;
            }
        }
    }
    else
    {
        wipeQString(pwHash);
    }
    return res;
}

AdminOpResult deleteUser(qint64 uid, bool removeHomeFiles)
{
    const QDBusMessage reply = callAccountsDbus(QLatin1String(kAccountsPath), QLatin1String(kAccountsIface),
        QStringLiteral("DeleteUser"), {QVariant::fromValue(uid), removeHomeFiles});
    return dbusResultFromReply(reply, QStringLiteral("Failed to delete user (UID %1)").arg(uid),
        QStringLiteral("org.freedesktop.Accounts.DeleteUser(%1, removeFiles=%2)")
            .arg(uid)
            .arg(removeHomeFiles ? QStringLiteral("true") : QStringLiteral("false")));
}

AdminOpResult setRealName(const QString& dbusPath, const QString& username, const QString& fullName)
{
    if (!isValidFullName(fullName))
    {
        return {false, QStringLiteral("Invalid full name"), QString(), -1, {},
            QStringLiteral("Full name cannot contain ':', ',', or newlines (max 128 chars).")};
    }
    if (!dbusPath.isEmpty())
    {
        const QDBusMessage reply = callAccountsDbus(dbusPath, QLatin1String(kAccountsUserIface),
            QStringLiteral("SetRealName"), {fullName});
        AdminOpResult res = dbusResultFromReply(reply, QStringLiteral("Failed to update full name"),
            QStringLiteral("org.freedesktop.Accounts.User.SetRealName(%1)").arg(fullName));
        if (res.ok || reply.errorName() != QLatin1String("org.freedesktop.DBus.Error.ServiceUnknown"))
        {
            return res;
        }
    }
    if (!isValidUsername(username))
    {
        return {false, QStringLiteral("Invalid username"), QString(), -1, {}, username};
    }
    const QString usermodBin = findTrustedAdminBinary(QStringLiteral("usermod"));
    if (usermodBin.isEmpty())
    {
        return {false, QStringLiteral("Failed to update full name"), QString(), -1, {},
            QStringLiteral("Trusted usermod binary not found.")};
    }
    return runPkexec(QStringLiteral("Failed to update full name"), usermodBin,
        {QStringLiteral("-c"), fullName, QStringLiteral("--"), username});
}

AdminOpResult setAccountType(const QString& dbusPath, bool isAdmin)
{
    if (dbusPath.isEmpty())
    {
        return {false, QStringLiteral("AccountsService unavailable"), QString(), -1, {},
            QStringLiteral("Could not locate user object in org.freedesktop.Accounts.")};
    }
    const int accType = isAdmin ? 1 : 0;
    const QDBusMessage reply = callAccountsDbus(dbusPath, QLatin1String(kAccountsUserIface),
        QStringLiteral("SetAccountType"), {accType});
    return dbusResultFromReply(reply, QStringLiteral("Failed to change account type"),
        QStringLiteral("org.freedesktop.Accounts.User.SetAccountType(%1)").arg(accType));
}

AdminOpResult setPassword(const QString& dbusPath, const QString& password, const QString& hint)
{
    if (dbusPath.isEmpty())
    {
        return {false, QStringLiteral("AccountsService unavailable"), QString(), -1, {},
            QStringLiteral("Could not locate user object in org.freedesktop.Accounts.")};
    }
    QString hashErr;
    QString pwHash = hashPassword(password, &hashErr);
    if (pwHash.isEmpty())
    {
        return {false, QStringLiteral("Failed to hash password"), QString(), -1, {}, hashErr};
    }
    return setPasswordHash(dbusPath, pwHash, hint);
}

AdminOpResult setLocked(const QString& dbusPath, bool locked)
{
    if (dbusPath.isEmpty())
    {
        return {false, QStringLiteral("AccountsService unavailable"), QString(), -1, {},
            QStringLiteral("Could not locate user object in org.freedesktop.Accounts.")};
    }
    const QDBusMessage reply = callAccountsDbus(dbusPath, QLatin1String(kAccountsUserIface),
        QStringLiteral("SetLocked"), {locked});
    return dbusResultFromReply(reply, QStringLiteral("Failed to update account lock state"),
        QStringLiteral("org.freedesktop.Accounts.User.SetLocked(%1)")
            .arg(locked ? QStringLiteral("true") : QStringLiteral("false")));
}

AdminOpResult setAutomaticLogin(const QString& dbusPath, bool enabled)
{
    if (dbusPath.isEmpty())
    {
        return {false, QStringLiteral("AccountsService unavailable"), QString(), -1, {},
            QStringLiteral("Could not locate user object in org.freedesktop.Accounts.")};
    }
    const QDBusMessage reply = callAccountsDbus(dbusPath, QLatin1String(kAccountsUserIface),
        QStringLiteral("SetAutomaticLogin"), {enabled});
    return dbusResultFromReply(reply, QStringLiteral("Failed to update automatic login"),
        QStringLiteral("org.freedesktop.Accounts.User.SetAutomaticLogin(%1)")
            .arg(enabled ? QStringLiteral("true") : QStringLiteral("false")));
}

AdminOpResult setLoginShell(const QString& dbusPath, const QString& shell)
{
    if (dbusPath.isEmpty())
    {
        return {false, QStringLiteral("AccountsService unavailable"), QString(), -1, {},
            QStringLiteral("Could not locate user object in org.freedesktop.Accounts.")};
    }
    const QDBusMessage reply = callAccountsDbus(dbusPath, QLatin1String(kAccountsUserIface),
        QStringLiteral("SetShell"), {shell});
    return dbusResultFromReply(reply, QStringLiteral("Failed to update login shell"),
        QStringLiteral("org.freedesktop.Accounts.User.SetShell(%1)").arg(shell));
}

AdminOpResult setIconFile(const QString& dbusPath, const QString& iconPath)
{
    if (dbusPath.isEmpty())
    {
        return {true, {}, {}, 0, {}, {}};
    }
    const QDBusMessage reply = callAccountsDbus(dbusPath, QLatin1String(kAccountsUserIface),
        QStringLiteral("SetIconFile"), {iconPath});
    return dbusResultFromReply(reply, QStringLiteral("Failed to sync avatar to AccountsService"),
        QStringLiteral("org.freedesktop.Accounts.User.SetIconFile(%1)").arg(iconPath));
}

AdminOpResult setSupplementaryGroups(const QString& username, const QStringList& groups)
{
    if (!isValidUsername(username))
    {
        return {false, QStringLiteral("Invalid username"), QString(), -1, {}, username};
    }
    static const QRegularExpression groupRe(QStringLiteral("^[a-z_][a-z0-9_-]*$"));
    QStringList clean;
    for (const QString& g : groups)
    {
        const QString t = g.trimmed();
        if (!t.isEmpty() && groupRe.match(t).hasMatch() && !clean.contains(t))
        {
            clean.append(t);
        }
    }
    const QString usermodBin = findTrustedAdminBinary(QStringLiteral("usermod"));
    if (usermodBin.isEmpty())
    {
        return {false, QStringLiteral("Failed to update group memberships for %1").arg(username), QString(), -1, {},
            QStringLiteral("Trusted usermod binary not found.")};
    }
    return runPkexec(QStringLiteral("Failed to update group memberships for %1").arg(username), usermodBin,
        {QStringLiteral("-G"), clean.join(QLatin1Char(',')), QStringLiteral("--"), username});
}

} // namespace UsersAdmin

namespace HowdyAdmin
{

namespace
{

bool parseIniBool(const QString& val, bool fallback)
{
    const QString v = val.trimmed().toLower();
    if (v == QLatin1String("true") || v == QLatin1String("1") || v == QLatin1String("yes"))
    {
        return true;
    }
    if (v == QLatin1String("false") || v == QLatin1String("0") || v == QLatin1String("no"))
    {
        return false;
    }
    return fallback;
}

} // namespace

HowdyConfig parseHowdyConfigIni(const QString& iniText)
{
    HowdyConfig cfg;
    cfg.readable = !iniText.isEmpty();
    QString section;
    for (const QString& rawLine : iniText.split(QLatin1Char('\n')))
    {
        const QString line = rawLine.trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#')) || line.startsWith(QLatin1Char(';')))
        {
            continue;
        }
        if (line.startsWith(QLatin1Char('[')) && line.endsWith(QLatin1Char(']')))
        {
            section = line.mid(1, line.size() - 2).trimmed().toLower();
            continue;
        }
        const qsizetype eq = line.indexOf(QLatin1Char('='));
        if (eq <= 0)
        {
            continue;
        }
        const QString key = line.left(eq).trimmed().toLower();
        const QString val = line.mid(eq + 1).trimmed();

        if (section == QLatin1String("core"))
        {
            if (key == QLatin1String("disabled")) cfg.disabled = parseIniBool(val, cfg.disabled);
            else if (key == QLatin1String("detection_notice")) cfg.detectionNotice = parseIniBool(val, cfg.detectionNotice);
            else if (key == QLatin1String("abort_if_ssh")) cfg.abortIfSsh = parseIniBool(val, cfg.abortIfSsh);
            else if (key == QLatin1String("abort_if_lid_closed")) cfg.abortIfLidClosed = parseIniBool(val, cfg.abortIfLidClosed);
        }
        else if (section == QLatin1String("video"))
        {
            if (key == QLatin1String("device_path")) cfg.devicePath = val;
            else if (key == QLatin1String("certainty")) cfg.certainty = val.toDouble();
            else if (key == QLatin1String("timeout")) cfg.timeout = val.toInt();
            else if (key == QLatin1String("dark_threshold")) cfg.darkThreshold = val.toInt();
        }
    }
    return cfg;
}

QVector<HowdyModel> parseHowdyModelsJson(const QByteArray& json)
{
    QVector<HowdyModel> out;
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &err);
    if (err.error != QJsonParseError::NoError || !doc.isArray())
    {
        return out;
    }
    for (const QJsonValue& v : doc.array())
    {
        const QJsonObject o = v.toObject();
        HowdyModel m;
        m.id = o.value(QStringLiteral("id")).toInt(-1);
        m.label = o.value(QStringLiteral("label")).toString();
        m.createdEpoch = static_cast<qint64>(o.value(QStringLiteral("time")).toDouble(0));
        if (m.id >= 0)
        {
            out.append(m);
        }
    }
    return out;
}

QString sanitizeHowdyLabel(const QString& raw)
{
    QString out;
    out.reserve(24);
    for (const QChar ch : raw)
    {
        const bool allowed = (ch >= QLatin1Char('A') && ch <= QLatin1Char('Z')) ||
                             (ch >= QLatin1Char('a') && ch <= QLatin1Char('z')) ||
                             (ch >= QLatin1Char('0') && ch <= QLatin1Char('9')) ||
                             ch == QLatin1Char(' ') || ch == QLatin1Char('_') ||
                             ch == QLatin1Char('.') || ch == QLatin1Char('-');
        if (!allowed)
        {
            continue;
        }
        out.append(ch);
    }
    out = out.trimmed();
    while (out.startsWith(QLatin1Char('-')) || out.startsWith(QLatin1Char('.')))
    {
        out.remove(0, 1);
        out = out.trimmed();
    }
    if (out.size() > 24)
    {
        out.truncate(24);
        out = out.trimmed();
    }
    return out;
}

bool isValidVideoDevicePath(const QString& path)
{
    static const QRegularExpression re(QStringLiteral("^/dev/video[0-9]{1,3}$"));
    return re.match(path).hasMatch();
}

bool isAllowedHowdySettingKey(const QString& key)
{
    static const QSet<QString> kAllowed = {
        QStringLiteral("device_path"),
        QStringLiteral("certainty"),
        QStringLiteral("timeout"),
        QStringLiteral("dark_threshold"),
        QStringLiteral("detection_notice"),
        QStringLiteral("abort_if_ssh"),
        QStringLiteral("abort_if_lid_closed"),
    };
    return kAllowed.contains(key);
}

bool isHowdyInstalled()
{
    return QFileInfo::exists(QStringLiteral("/usr/bin/howdy")) ||
           QFileInfo::exists(QStringLiteral("/usr/lib/howdy/cli.py"));
}

HowdyConfig loadHowdyConfig(const QString& configPath)
{
    HowdyConfig cfg;
    cfg.installed = isHowdyInstalled();
    QFile f(configPath);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        return cfg;
    }
    cfg = parseHowdyConfigIni(QString::fromUtf8(f.readAll()));
    cfg.installed = isHowdyInstalled();
    return cfg;
}

QVector<HowdyModel> loadHowdyModelsForUser(const QString& username, const QString& modelsDir)
{
    if (!UsersAdmin::isValidUsername(username))
    {
        return {};
    }
    QFile f(modelsDir + QLatin1Char('/') + username + QStringLiteral(".dat"));
    if (!f.open(QIODevice::ReadOnly))
    {
        return {};
    }
    return parseHowdyModelsJson(f.readAll());
}

QVector<VideoDeviceInfo> enumerateVideoDevices()
{
    QVector<VideoDeviceInfo> devs;
    QDir v4l(QStringLiteral("/sys/class/video4linux"));
    if (!v4l.exists())
    {
        return devs;
    }
    QStringList entries = v4l.entryList({QStringLiteral("video*")}, QDir::Dirs | QDir::NoDotAndDotDot);
    std::sort(entries.begin(), entries.end(), [](const QString& a, const QString& b) {
        return a.mid(5).toInt() < b.mid(5).toInt();
    });
    for (const QString& e : entries)
    {
        VideoDeviceInfo info;
        info.path = QStringLiteral("/dev/") + e;
        QFile nf(v4l.filePath(e) + QStringLiteral("/name"));
        if (nf.open(QIODevice::ReadOnly | QIODevice::Text))
        {
            info.name = QString::fromUtf8(nf.readAll()).trimmed();
        }
        devs.append(info);
    }
    return devs;
}

} // namespace HowdyAdmin
