#include "mailcraft-installer.hpp"
#include "setup-state.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QRandomGenerator>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QUrl>

#include <cerrno>
#include <fcntl.h>
#include <memory>
#include <sys/stat.h>
#include <unistd.h>

namespace
{

const char* const kReleaseBase = "https://github.com/ZIDAN44/mailcraft/releases/download/v0.46.0";
const char* const kArchiveName = "mailcraft-0.46.0-linux-x86_64.tar.gz";
constexpr int kSumsTimeoutMs = 15000;
constexpr int kArchiveTimeoutMs = 120000;
constexpr qint64 kMaxSumsBytes = 256 * 1024;
constexpr qint64 kMaxArchiveBytes = 200 * 1024 * 1024;

bool writeAtomicMode(const QString& path, const QByteArray& bytes, mode_t mode)
{
    const QFileInfo info(path);
    if (!QDir().mkpath(info.absolutePath()))
    {
        return false;
    }
    int fd = -1;
    QByteArray tmpNative;
    for (int attempt = 0; attempt < 8; ++attempt)
    {
        const quint64 randVal = QRandomGenerator::system()->generate64();
        const QString tmpPath = QStringLiteral("%1.tmp.%2").arg(path).arg(randVal, 16, 16, QLatin1Char('0'));
        tmpNative = QFile::encodeName(tmpPath);
        fd = ::open(tmpNative.constData(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, mode);
        if (fd >= 0 || errno != EEXIST)
        {
            break;
        }
    }
    if (fd < 0)
    {
        return false;
    }
    ::fchmod(fd, mode);
    const char* ptr = bytes.constData();
    qint64 remaining = bytes.size();
    while (remaining > 0)
    {
        const ssize_t written = ::write(fd, ptr, static_cast<size_t>(remaining));
        if (written < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }
            ::close(fd);
            ::unlink(tmpNative.constData());
            return false;
        }
        ptr += written;
        remaining -= written;
    }
    ::fsync(fd);
    if (::close(fd) != 0)
    {
        ::unlink(tmpNative.constData());
        return false;
    }
    const QByteArray finalNative = QFile::encodeName(path);
    if (::rename(tmpNative.constData(), finalNative.constData()) != 0)
    {
        ::unlink(tmpNative.constData());
        return false;
    }
    return true;
}

const char* const kWrapperScript =
    "#!/usr/bin/env python3\n"
    "import json, os, re, shlex, shutil, subprocess, sys, tempfile\n"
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
    "    if not plain.is_symlink() and plain.is_file():\n"
    "        try:\n"
    "            name = str(json.loads(plain.read_text(\"utf-8\")).get(\"appearance\", {}).get(\"accent\", \"\")).strip().lower()\n"
    "            if name in ACCENT_HEX:\n"
    "                return ACCENT_HEX[name]\n"
    "        except Exception:\n"
    "            pass\n"
    "    shell_env = os.environ.get(\"DESKTOP_SHELL_SETTINGS\", \"\")\n"
    "    shell_path = Path(shell_env) if shell_env else Path(f\"/run/user/{os.getuid()}/mavernix/shell.json\")\n"
    "    if not shell_path.is_symlink() and shell_path.is_file():\n"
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
    "    if ui.is_symlink() or not ui.is_file() or not accent:\n"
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
    "def load_google_client():\n"
    "    secret_tool = shutil.which(\"secret-tool\")\n"
    "    if secret_tool:\n"
    "        try:\n"
    "            res = subprocess.run(\n"
    "                [secret_tool, \"lookup\", \"service\", \"google-oauth\", \"account\", \"default\"],\n"
    "                capture_output=True, text=True, timeout=3\n"
    "            )\n"
    "            if res.returncode == 0 and res.stdout.strip():\n"
    "                d = json.loads(res.stdout)\n"
    "                cid, csec = d.get(\"client_id\", \"\"), d.get(\"client_secret\", \"\")\n"
    "                if cid and csec:\n"
    "                    return cid, csec\n"
    "        except Exception:\n"
    "            pass\n"
    "    oauth = Path.home() / \".config\" / \"mavernix\" / \"google-oauth.json\"\n"
    "    if not oauth.is_symlink() and oauth.is_file():\n"
    "        try:\n"
    "            d = json.loads(oauth.read_text(\"utf-8\"))\n"
    "            cid, csec = d.get(\"client_id\", \"\"), d.get(\"client_secret\", \"\")\n"
    "            if cid and csec:\n"
    "                return cid, csec\n"
    "        except Exception:\n"
    "            pass\n"
    "    return \"\", \"\"\n"
    "\n"
    "def ensure_scrub_shims():\n"
    "    shim_dir = Path.home() / \".local\" / \"lib\" / \"mavernix\" / \"mailcraft-bin\"\n"
    "    try:\n"
    "        shim_dir.mkdir(parents=True, exist_ok=True)\n"
    "        os.chmod(shim_dir, 0o700)\n"
    "    except Exception:\n"
    "        return None\n"
    "    shim_str = str(shim_dir)\n"
    "    for tool in (\"xdg-open\", \"gio\"):\n"
    "        real = Path(f\"/usr/bin/{tool}\")\n"
    "        if not real.is_file():\n"
    "            found = shutil.which(tool)\n"
    "            if not found or Path(found).parent == shim_dir:\n"
    "                continue\n"
    "            real = Path(found)\n"
    "        body = (\n"
    "            \"#!/bin/sh\\n\"\n"
    "            \"unset MAILCRAFT_GOOGLE_CLIENT_ID MAILCRAFT_GOOGLE_CLIENT_SECRET\\n\"\n"
    "            f\"SHIM_DIR={shlex.quote(shim_str)}\\n\"\n"
    "            \"NEW_PATH=\\\"\\\"\\n\"\n"
    "            \"OLD_IFS=\\\"$IFS\\\"; IFS=:\\n\"\n"
    "            \"for d in $PATH; do\\n\"\n"
    "            \"    [ \\\"$d\\\" = \\\"$SHIM_DIR\\\" ] && continue\\n\"\n"
    "            \"    NEW_PATH=\\\"${NEW_PATH:+$NEW_PATH:}$d\\\"\\n\"\n"
    "            \"done\\n\"\n"
    "            \"IFS=\\\"$OLD_IFS\\\"\\n\"\n"
    "            \"export PATH=\\\"$NEW_PATH\\\"\\n\"\n"
    "            f\"exec {shlex.quote(str(real))} \\\"$@\\\"\\n\"\n"
    "        )\n"
    "        target = shim_dir / tool\n"
    "        try:\n"
    "            if target.is_file() and not target.is_symlink() and target.read_text(\"utf-8\") == body:\n"
    "                continue\n"
    "            fd, tmp = tempfile.mkstemp(prefix=f\"{tool}.tmp.\", dir=shim_str)\n"
    "            try:\n"
    "                os.fchmod(fd, 0o755)\n"
    "                with os.fdopen(fd, \"w\", encoding=\"utf-8\") as f:\n"
    "                    f.write(body)\n"
    "                    f.flush()\n"
    "                    os.fsync(f.fileno())\n"
    "                os.replace(tmp, target)\n"
    "            except Exception:\n"
    "                if os.path.exists(tmp):\n"
    "                    os.unlink(tmp)\n"
    "                raise\n"
    "        except Exception:\n"
    "            continue\n"
    "    return shim_str\n"
    "\n"
    "sync_accent()\n"
    "env = os.environ.copy()\n"
    "cid, csec = load_google_client()\n"
    "if cid and csec:\n"
    "    env.setdefault(\"MAILCRAFT_GOOGLE_CLIENT_ID\", cid)\n"
    "    env.setdefault(\"MAILCRAFT_GOOGLE_CLIENT_SECRET\", csec)\n"
    "shim_dir = ensure_scrub_shims()\n"
    "if shim_dir:\n"
    "    parts = [p for p in env.get(\"PATH\", \"\").split(\":\") if p and p != shim_dir]\n"
    "    env[\"PATH\"] = \":\".join([shim_dir, *parts])\n"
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
    req.setTransferTimeout(kSumsTimeoutMs);

    QNetworkReply* reply = m_network.get(req);
    auto buf = std::make_shared<QByteArray>();
    auto tooLarge = std::make_shared<bool>(false);
    connect(reply, &QNetworkReply::readyRead, this, [reply, buf, tooLarge]() {
        if (*tooLarge)
        {
            return;
        }
        const QVariant lenVar = reply->header(QNetworkRequest::ContentLengthHeader);
        if (lenVar.isValid() && lenVar.toLongLong() > kMaxSumsBytes)
        {
            *tooLarge = true;
            buf->clear();
            reply->abort();
            return;
        }
        buf->append(reply->readAll());
        if (buf->size() > kMaxSumsBytes)
        {
            *tooLarge = true;
            buf->clear();
            reply->abort();
        }
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, buf, tooLarge]() {
        if (!*tooLarge)
        {
            buf->append(reply->readAll());
            if (buf->size() > kMaxSumsBytes)
            {
                *tooLarge = true;
                buf->clear();
            }
        }
        const bool netOk = !*tooLarge && (reply->error() == QNetworkReply::NoError);
        const QString errStr = *tooLarge ? QStringLiteral("Checksum file exceeded size limit.") : reply->errorString();
        reply->deleteLater();
        if (!netOk)
        {
            m_busy = false;
            emit finished(false, QStringLiteral("Failed to download SHA256SUMS.txt: %1").arg(errStr));
            return;
        }
        const QString expected = SetupStateUtil::parseSha256ForFilename(*buf, QLatin1String(kArchiveName));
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
    req.setTransferTimeout(kArchiveTimeoutMs);

    QNetworkReply* reply = m_network.get(req);
    auto buf = std::make_shared<QByteArray>();
    auto tooLarge = std::make_shared<bool>(false);
    connect(reply, &QNetworkReply::downloadProgress, this, [this, reply, buf, tooLarge](qint64 received, qint64 total) {
        if (total > kMaxArchiveBytes || received > kMaxArchiveBytes)
        {
            *tooLarge = true;
            buf->clear();
            reply->abort();
            return;
        }
        if (total > 0)
        {
            const int pct = 10 + static_cast<int>((received * 70LL) / total);
            emit progressChanged(pct, QStringLiteral("Downloading MailCraft v0.46.0…"));
        }
    });
    connect(reply, &QNetworkReply::readyRead, this, [reply, buf, tooLarge]() {
        if (*tooLarge)
        {
            return;
        }
        buf->append(reply->readAll());
        if (buf->size() > kMaxArchiveBytes)
        {
            *tooLarge = true;
            buf->clear();
            reply->abort();
        }
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, expectedSha256, buf, tooLarge]() {
        if (!*tooLarge)
        {
            buf->append(reply->readAll());
            if (buf->size() > kMaxArchiveBytes)
            {
                *tooLarge = true;
                buf->clear();
            }
        }
        const bool netOk = !*tooLarge && (reply->error() == QNetworkReply::NoError);
        const QString errStr = *tooLarge ? QStringLiteral("Archive exceeded maximum size limit.") : reply->errorString();
        reply->deleteLater();
        if (!netOk)
        {
            m_busy = false;
            emit finished(false, QStringLiteral("Download failed: %1").arg(errStr));
            return;
        }
        emit progressChanged(82, QStringLiteral("Verifying SHA-256 signature…"));
        if (!SetupStateUtil::verifySha256(*buf, expectedSha256))
        {
            m_busy = false;
            emit finished(false, QStringLiteral("SHA-256 verification failed. Aborting MailCraft install."));
            return;
        }
        extractAndConfigure(*buf);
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

    // Validate every archive entry type (no symlinks/hardlinks/specials) and path before extracting.
    QProcess listProc;
    listProc.start(QStringLiteral("tar"), {QStringLiteral("-tvzf"), archivePath});
    if (!listProc.waitForFinished(30000) || listProc.exitCode() != 0)
    {
        m_busy = false;
        emit finished(false, QStringLiteral("Could not inspect MailCraft archive."));
        return;
    }
    const QList<QByteArray> entries = listProc.readAllStandardOutput().split('\n');
    int entryCount = 0;
    for (const QByteArray& rawEntry : entries)
    {
        const QString entry = QString::fromUtf8(rawEntry).trimmed();
        if (entry.isEmpty())
        {
            continue;
        }
        ++entryCount;
        if (!SetupStateUtil::isSafeTarListingLine(entry))
        {
            m_busy = false;
            emit finished(false, QStringLiteral("Unsafe entry detected in MailCraft archive. Aborting."));
            return;
        }
    }
    if (entryCount == 0)
    {
        m_busy = false;
        emit finished(false, QStringLiteral("MailCraft archive is empty. Aborting."));
        return;
    }

    emit progressChanged(88, QStringLiteral("Extracting MailCraft to ~/.local/opt/mailcraft…"));
    const QString installDir = QDir::homePath() + QStringLiteral("/.local/opt/mailcraft");
    QDir().mkpath(installDir);

    QProcess extractProc;
    extractProc.start(QStringLiteral("tar"),
                      {QStringLiteral("-xzf"), archivePath, QStringLiteral("-C"), installDir,
                       QStringLiteral("--no-same-owner"), QStringLiteral("--no-same-permissions"),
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
    const QByteArray scriptBytes(kWrapperScript);
    if (!writeAtomicMode(wrapperPath, scriptBytes, 0755))
    {
        return false;
    }

    QString execQuoted = wrapperPath;
    if (execQuoted.contains(QLatin1Char(' ')) || execQuoted.contains(QLatin1Char('"')) ||
        execQuoted.contains(QLatin1Char('\\')))
    {
        execQuoted.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
        execQuoted.replace(QLatin1Char('"'), QStringLiteral("\\\""));
        execQuoted = QLatin1Char('"') + execQuoted + QLatin1Char('"');
    }
    const QString desktopPath = appsDir + QStringLiteral("/io.github.zidan44.MailCraft.desktop");
    const QByteArray desktopBytes =
        QStringLiteral(
            "[Desktop Entry]\n"
            "Type=Application\n"
            "Name=MailCraft\n"
            "GenericName=Mail\n"
            "Comment=Read, write and organise your email\n"
            "Exec=%1 %U\n"
            "TryExec=%2\n"
            "Icon=internet-mail\n"
            "Terminal=false\n"
            "StartupNotify=false\n"
            "StartupWMClass=io.github.zidan44.MailCraft\n"
            "Categories=Network;Email;Office;\n"
            "Keywords=email;mail;e-mail;imap;smtp;inbox;outlook;\n"
            "MimeType=x-scheme-handler/mailto;message/rfc822;application/vnd.ms-outlook;text/calendar;text/vcard;text/x-vcard;text/directory;\n")
            .arg(execQuoted, wrapperPath)
            .toUtf8();
    if (!writeAtomicMode(desktopPath, desktopBytes, 0644))
    {
        return false;
    }

    QProcess::execute(QStringLiteral("xdg-mime"),
                      {QStringLiteral("default"), QStringLiteral("io.github.zidan44.MailCraft.desktop"),
                       QStringLiteral("x-scheme-handler/mailto")});
    if (!QStandardPaths::findExecutable(QStringLiteral("update-desktop-database")).isEmpty())
    {
        QProcess::execute(QStringLiteral("update-desktop-database"), {appsDir});
    }
    return true;
}
