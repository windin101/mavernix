#include "mailcraft-installer.hpp"
#include "setup-state.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QUrl>

namespace
{

const char* const kReleaseBase = "https://github.com/ZIDAN44/mailcraft/releases/download/v0.46.0";
const char* const kArchiveName = "mailcraft-0.46.0-linux-x86_64.tar.gz";

const char* const kWrapperScript =
    "#!/usr/bin/env python3\n"
    "import json, os, re, sys, tempfile\n"
    "from pathlib import Path\n"
    "\n"
    "ACCENT_HEX = {\n"
    "    \"blue\": \"#007aff\", \"purple\": \"#953d96\", \"pink\": \"#f74f9e\", \"red\": \"#e0383e\",\n"
    "    \"orange\": \"#f7821b\", \"yellow\": \"#d69800\", \"green\": \"#62ba46\", \"graphite\": \"#8e8e93\",\n"
    "}\n"
    "HEX_RE = re.compile(r\"^#[0-9a-f]{6}$\")\n"
    "\n"
    "def resolve_accent():\n"
    "    plain = Path.home() / \".config\" / \"mavernix\" / \"plain.json\"\n"
    "    if plain.is_file():\n"
    "        try:\n"
    "            name = str(json.loads(plain.read_text(\"utf-8\")).get(\"appearance\", {}).get(\"accent\", \"\")).strip().lower()\n"
    "            if name in ACCENT_HEX:\n"
    "                return ACCENT_HEX[name]\n"
    "        except Exception:\n"
    "            pass\n"
    "    shell_env = os.environ.get(\"DESKTOP_SHELL_SETTINGS\", \"\")\n"
    "    shell_path = Path(shell_env) if shell_env else Path(f\"/run/user/{os.getuid()}/mavernix/shell.json\")\n"
    "    if shell_path.is_file():\n"
    "        try:\n"
    "            raw = str(json.loads(shell_path.read_text(\"utf-8\")).get(\"theme\", {}).get(\"controls\", {}).get(\"highlight_color\", \"\")).strip().lower()\n"
    "            if HEX_RE.match(raw):\n"
    "                return raw\n"
    "        except Exception:\n"
    "            pass\n"
    "    return None\n"
    "\n"
    "def is_running():\n"
    "    me = str(os.getpid())\n"
    "    proc = Path(\"/proc\")\n"
    "    if not proc.is_dir():\n"
    "        return False\n"
    "    for entry in proc.iterdir():\n"
    "        if not entry.name.isdigit() or entry.name == me:\n"
    "            continue\n"
    "        try:\n"
    "            if (entry / \"comm\").read_text(\"utf-8\").strip() == \"mailcraft\":\n"
    "                return True\n"
    "        except Exception:\n"
    "            continue\n"
    "    return False\n"
    "\n"
    "def sync_accent():\n"
    "    if is_running():\n"
    "        return\n"
    "    ui = Path.home() / \".local\" / \"share\" / \"mailcraft\" / \"ui.json\"\n"
    "    accent = resolve_accent()\n"
    "    if not ui.is_file() or not accent:\n"
    "        return\n"
    "    try:\n"
    "        data = json.loads(ui.read_text(\"utf-8\"))\n"
    "        prefs = data.setdefault(\"prefs\", {})\n"
    "        if str(prefs.get(\"accent\", \"\")).strip().lower() == accent:\n"
    "            return\n"
    "        prefs[\"accent\"] = accent\n"
    "        fd, tmp = tempfile.mkstemp(prefix=\"ui.json.tmp.\", dir=str(ui.parent))\n"
    "        try:\n"
    "            os.fchmod(fd, 0o600)\n"
    "            with os.fdopen(fd, \"w\", encoding=\"utf-8\") as f:\n"
    "                f.write(json.dumps(data, indent=2) + \"\\n\")\n"
    "                f.flush()\n"
    "                os.fsync(f.fileno())\n"
    "            os.replace(tmp, ui)\n"
    "        except Exception:\n"
    "            if os.path.exists(tmp):\n"
    "                os.unlink(tmp)\n"
    "            raise\n"
    "    except Exception:\n"
    "        pass\n"
    "\n"
    "sync_accent()\n"
    "oauth = Path.home() / \".config\" / \"mavernix\" / \"google-oauth.json\"\n"
    "env = os.environ.copy()\n"
    "if oauth.is_file():\n"
    "    try:\n"
    "        d = json.loads(oauth.read_text(\"utf-8\"))\n"
    "        cid, csec = d.get(\"client_id\", \"\"), d.get(\"client_secret\", \"\")\n"
    "        if cid and csec:\n"
    "            env.setdefault(\"MAILCRAFT_GOOGLE_CLIENT_ID\", cid)\n"
    "            env.setdefault(\"MAILCRAFT_GOOGLE_CLIENT_SECRET\", csec)\n"
    "    except Exception:\n"
    "        pass\n"
    "binary = str(Path.home() / \".local\" / \"opt\" / \"mailcraft\" / \"bin\" / \"mailcraft\")\n"
    "os.execve(binary, [binary, *sys.argv[1:]], env)\n";

} // namespace

MailcraftInstaller::MailcraftInstaller(QObject* parent) : QObject(parent)
{
}

bool MailcraftInstaller::isInstalled()
{
    const QString localWrapper = QDir::homePath() + QStringLiteral("/.local/bin/mailcraft");
    if (QFileInfo::exists(localWrapper))
    {
        return true;
    }
    return !QStandardPaths::findExecutable(QStringLiteral("mailcraft")).isEmpty();
}

void MailcraftInstaller::install()
{
    if (m_busy)
    {
        return;
    }
    m_busy = true;
    emit progressChanged(5, QStringLiteral("Downloading MailCraft checksums…"));

    const QUrl sumsUrl(QStringLiteral("%1/SHA256SUMS.txt").arg(QLatin1String(kReleaseBase)));
    QNetworkRequest req{sumsUrl};
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);

    QNetworkReply* reply = m_network.get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError)
        {
            m_busy = false;
            emit finished(false, QStringLiteral("Failed to download SHA256SUMS.txt: %1").arg(reply->errorString()));
            return;
        }
        const QString expected =
            SetupStateUtil::parseSha256ForFilename(reply->readAll(), QLatin1String(kArchiveName));
        if (expected.isEmpty())
        {
            m_busy = false;
            emit finished(false, QStringLiteral("Could not find MailCraft checksum in SHA256SUMS.txt."));
            return;
        }
        downloadArchive(expected);
    });
}

void MailcraftInstaller::downloadArchive(const QString& expectedSha256)
{
    emit progressChanged(10, QStringLiteral("Downloading MailCraft v0.46.0…"));

    const QUrl archiveUrl(QStringLiteral("%1/%2").arg(QLatin1String(kReleaseBase), QLatin1String(kArchiveName)));
    QNetworkRequest req{archiveUrl};
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);

    QNetworkReply* reply = m_network.get(req);
    connect(reply, &QNetworkReply::downloadProgress, this, [this](qint64 received, qint64 total) {
        if (total > 0)
        {
            const int pct = 10 + static_cast<int>((received * 70LL) / total);
            emit progressChanged(pct, QStringLiteral("Downloading MailCraft v0.46.0…"));
        }
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, expectedSha256]() {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError)
        {
            m_busy = false;
            emit finished(false, QStringLiteral("Download failed: %1").arg(reply->errorString()));
            return;
        }
        const QByteArray bytes = reply->readAll();
        emit progressChanged(82, QStringLiteral("Verifying SHA-256 signature…"));
        if (!SetupStateUtil::verifySha256(bytes, expectedSha256))
        {
            m_busy = false;
            emit finished(false, QStringLiteral("SHA-256 verification failed. Aborting MailCraft install."));
            return;
        }
        extractAndConfigure(bytes);
    });
}

void MailcraftInstaller::extractAndConfigure(const QByteArray& archiveBytes)
{
    QTemporaryDir tempDir;
    if (!tempDir.isValid())
    {
        m_busy = false;
        emit finished(false, QStringLiteral("Could not create temporary download directory."));
        return;
    }

    const QString archivePath = tempDir.filePath(QLatin1String(kArchiveName));
    QFile out(archivePath);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate) || out.write(archiveBytes) != archiveBytes.size())
    {
        m_busy = false;
        emit finished(false, QStringLiteral("Could not write temporary MailCraft archive."));
        return;
    }
    out.close();

    // Validate every archive entry path before extracting.
    QProcess listProc;
    listProc.start(QStringLiteral("tar"), {QStringLiteral("-tzf"), archivePath});
    if (!listProc.waitForFinished(30000) || listProc.exitCode() != 0)
    {
        m_busy = false;
        emit finished(false, QStringLiteral("Could not inspect MailCraft archive."));
        return;
    }
    const QList<QByteArray> entries = listProc.readAllStandardOutput().split('\n');
    for (const QByteArray& rawEntry : entries)
    {
        const QString entry = QString::fromUtf8(rawEntry).trimmed();
        if (entry.isEmpty())
        {
            continue;
        }
        if (!SetupStateUtil::isSafeTarEntryPath(entry))
        {
            m_busy = false;
            emit finished(false, QStringLiteral("Unsafe path detected in MailCraft archive. Aborting."));
            return;
        }
    }

    emit progressChanged(88, QStringLiteral("Extracting MailCraft to ~/.local/opt/mailcraft…"));
    const QString installDir = QDir::homePath() + QStringLiteral("/.local/opt/mailcraft");
    QDir().mkpath(installDir);

    QProcess extractProc;
    extractProc.start(QStringLiteral("tar"),
                      {QStringLiteral("-xzf"), archivePath, QStringLiteral("-C"), installDir,
                       QStringLiteral("--strip-components=1")});
    if (!extractProc.waitForFinished(60000) || extractProc.exitCode() != 0)
    {
        m_busy = false;
        emit finished(false, QStringLiteral("Failed to extract MailCraft archive."));
        return;
    }

    emit progressChanged(95, QStringLiteral("Configuring MailCraft launcher and mailto handler…"));
    if (!writeWrapperAndDesktop())
    {
        m_busy = false;
        emit finished(false, QStringLiteral("Extracted MailCraft, but could not write launcher wrapper."));
        return;
    }

    m_busy = false;
    emit progressChanged(100, QStringLiteral("MailCraft v0.46.0 installed."));
    emit finished(true, QStringLiteral("MailCraft v0.46.0 installed and verified."));
}

bool MailcraftInstaller::writeWrapperAndDesktop()
{
    const QString binDir = QDir::homePath() + QStringLiteral("/.local/bin");
    const QString appsDir = QDir::homePath() + QStringLiteral("/.local/share/applications");
    QDir().mkpath(binDir);
    QDir().mkpath(appsDir);

    const QString wrapperPath = binDir + QStringLiteral("/mailcraft");
    QFile wrapper(wrapperPath);
    if (!wrapper.open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
        return false;
    }
    const QByteArray scriptBytes(kWrapperScript);
    if (wrapper.write(scriptBytes) != scriptBytes.size())
    {
        return false;
    }
    wrapper.close();
    QFile::setPermissions(wrapperPath,
                          QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner |
                              QFileDevice::ReadGroup | QFileDevice::ExeGroup | QFileDevice::ReadOther |
                              QFileDevice::ExeOther);

    const QString desktopPath = appsDir + QStringLiteral("/io.github.zidan44.MailCraft.desktop");
    const QByteArray desktopBytes =
        QStringLiteral(
            "[Desktop Entry]\n"
            "Type=Application\n"
            "Name=MailCraft\n"
            "GenericName=Mail\n"
            "Comment=Read, write and organise your email\n"
            "Exec=%1 %U\n"
            "TryExec=%1\n"
            "Icon=internet-mail\n"
            "Terminal=false\n"
            "StartupNotify=false\n"
            "StartupWMClass=io.github.zidan44.MailCraft\n"
            "Categories=Network;Email;Office;\n"
            "Keywords=email;mail;e-mail;imap;smtp;inbox;outlook;\n"
            "MimeType=x-scheme-handler/mailto;message/rfc822;application/vnd.ms-outlook;text/calendar;text/vcard;text/x-vcard;text/directory;\n")
            .arg(wrapperPath)
            .toUtf8();
    QFile desktop(desktopPath);
    if (!desktop.open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
        return false;
    }
    desktop.write(desktopBytes);
    desktop.close();

    QProcess::execute(QStringLiteral("xdg-mime"),
                      {QStringLiteral("default"), QStringLiteral("io.github.zidan44.MailCraft.desktop"),
                       QStringLiteral("x-scheme-handler/mailto")});
    if (!QStandardPaths::findExecutable(QStringLiteral("update-desktop-database")).isEmpty())
    {
        QProcess::execute(QStringLiteral("update-desktop-database"), {appsDir});
    }
    return true;
}
