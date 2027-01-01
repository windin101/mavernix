#include "notes-attachments.hpp"

#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPointer>
#include <QProcess>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>

#include <cerrno>
#include <fcntl.h>
#include <memory>
#include <sys/stat.h>
#include <unistd.h>

namespace
{

const char* const kAttachmentsDir = ".attachments";

bool writePrivateFile(const QString& absPath, const QByteArray& bytes)
{
    const mode_t mode = 0600;
    QByteArray tmpNative;
    int fd = -1;
    for (int attempt = 0; attempt < 8; ++attempt)
    {
        const quint64 r = QRandomGenerator::system()->generate64();
        tmpNative = QFile::encodeName(QStringLiteral("%1.tmp.%2").arg(absPath).arg(r, 16, 16, QLatin1Char('0')));
        fd = ::open(tmpNative.constData(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, mode);
        if (fd >= 0 || errno != EEXIST)
        {
            break;
        }
    }
    if (fd >= 0)
    {
        ::fchmod(fd, 0600);
        const char* ptr = bytes.constData();
        qint64 rem = bytes.size();
        bool ok = true;
        while (rem > 0)
        {
            const ssize_t w = ::write(fd, ptr, static_cast<size_t>(rem));
            if (w < 0)
            {
                if (errno == EINTR)
                {
                    continue;
                }
                ok = false;
                break;
            }
            ptr += w;
            rem -= w;
        }
        ::fsync(fd);
        if (::close(fd) != 0)
        {
            ok = false;
        }
        const QByteArray finalNative = QFile::encodeName(absPath);
        if (ok && ::rename(tmpNative.constData(), finalNative.constData()) == 0)
        {
            return true;
        }
        ::unlink(tmpNative.constData());
    }

    // Fallback for FUSE mounts that reject atomic rename.
    const QByteArray finalNative = QFile::encodeName(absPath);
    const int directFd = ::open(finalNative.constData(), O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, mode);
    if (directFd < 0)
    {
        return false;
    }
    ::fchmod(directFd, 0600);
    const char* ptr = bytes.constData();
    qint64 rem = bytes.size();
    bool ok = true;
    while (rem > 0)
    {
        const ssize_t w = ::write(directFd, ptr, static_cast<size_t>(rem));
        if (w < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }
            ok = false;
            break;
        }
        ptr += w;
        rem -= w;
    }
    ::fsync(directFd);
    if (::close(directFd) != 0)
    {
        ok = false;
    }
    return ok;
}

bool ensureScopeDir(const QString& storeRoot, const QString& safeScope, QString& dirOut)
{
    const QFileInfo rootInfo(QDir::cleanPath(storeRoot));
    if (rootInfo.isSymLink())
    {
        return false;
    }
    const QString storeRootCanon = rootInfo.canonicalFilePath();
    if (storeRootCanon.isEmpty())
    {
        return false;
    }

    const QString attRoot = storeRootCanon + QLatin1Char('/') + QLatin1String(kAttachmentsDir);
    const QByteArray attNative = QFile::encodeName(attRoot);
    struct stat st{};
    if (::lstat(attNative.constData(), &st) == 0)
    {
        if (S_ISLNK(st.st_mode) || !S_ISDIR(st.st_mode))
        {
            return false;
        }
    }
    else if (errno == ENOENT)
    {
        if (::mkdir(attNative.constData(), 0700) != 0)
        {
            return false;
        }
    }
    else
    {
        return false;
    }
    const QString attRootCanon = QFileInfo(attRoot).canonicalFilePath();
    if (attRootCanon.isEmpty() || !attRootCanon.startsWith(storeRootCanon + QLatin1Char('/')))
    {
        return false;
    }
    ::chmod(attNative.constData(), 0700);

    const QString scopePath = attRootCanon + QLatin1Char('/') + safeScope;
    const QByteArray scopeNative = QFile::encodeName(scopePath);
    if (::lstat(scopeNative.constData(), &st) == 0)
    {
        if (S_ISLNK(st.st_mode) || !S_ISDIR(st.st_mode))
        {
            return false;
        }
    }
    else if (errno == ENOENT)
    {
        if (::mkdir(scopeNative.constData(), 0700) != 0)
        {
            return false;
        }
    }
    else
    {
        return false;
    }
    const QString scopeCanon = QFileInfo(scopePath).canonicalFilePath();
    if (scopeCanon.isEmpty() || !scopeCanon.startsWith(attRootCanon + QLatin1Char('/')))
    {
        return false;
    }
    ::chmod(scopeNative.constData(), 0700);
    dirOut = scopeCanon;
    return true;
}

QString uniqueFileInDir(const QString& dirPath, const QString& sanitizedName)
{
    const int dot = sanitizedName.lastIndexOf(QLatin1Char('.'));
    const QString stem = (dot > 0) ? sanitizedName.left(dot) : sanitizedName;
    const QString ext = (dot > 0) ? sanitizedName.mid(dot) : QString();
    QString candidate = sanitizedName;
    int n = 2;
    while (QFileInfo::exists(dirPath + QLatin1Char('/') + candidate))
    {
        candidate = QStringLiteral("%1-%2%3").arg(stem).arg(n).arg(ext);
        n += 1;
    }
    return candidate;
}

void runTesseractSequence(QPointer<QObject> guard, const QString& tesseractBin, const QStringList& imagePaths,
                          int index, QString accumulated, std::shared_ptr<QTemporaryDir> tempDir,
                          std::function<void(const QString&)> callback)
{
    if (!guard || index >= imagePaths.size() || accumulated.size() >= NotesAttachments::kMaxOcrChars)
    {
        if (guard && callback)
        {
            callback(accumulated.left(NotesAttachments::kMaxOcrChars).trimmed());
        }
        return;
    }

    constexpr qint64 kMaxOcrBytes = static_cast<qint64>(NotesAttachments::kMaxOcrChars) * 4;
    auto* proc = new QProcess(guard.data());
    auto* timer = new QTimer(proc);
    timer->setSingleShot(true);
    timer->setInterval(20000);
    QObject::connect(timer, &QTimer::timeout, proc, &QProcess::kill);

    auto outBuf = std::make_shared<QByteArray>();
    auto done = std::make_shared<bool>(false);
    auto sharedCb = std::make_shared<std::function<void(const QString&)>>(std::move(callback));

    QObject::connect(proc, &QProcess::readyReadStandardOutput, guard.data(), [proc, outBuf, kMaxOcrBytes]() {
        const QByteArray chunk = proc->readAllStandardOutput();
        if (outBuf->size() + chunk.size() > kMaxOcrBytes)
        {
            outBuf->append(chunk.left(qMax<qsizetype>(0, kMaxOcrBytes - outBuf->size())));
            proc->kill();
            return;
        }
        outBuf->append(chunk);
    });

    auto advance = [guard, proc, timer, tesseractBin, imagePaths, index, accumulated, tempDir, outBuf, done, sharedCb](
                       bool ok) {
        if (*done)
        {
            return;
        }
        *done = true;
        timer->stop();
        QString next = accumulated;
        if (ok)
        {
            const QByteArray tail = proc->readAllStandardOutput();
            if (!tail.isEmpty() && outBuf->size() < kMaxOcrBytes)
            {
                outBuf->append(tail.left(qMax<qsizetype>(0, kMaxOcrBytes - outBuf->size())));
            }
            const QString chunk = QString::fromUtf8(*outBuf).trimmed();
            if (!chunk.isEmpty())
            {
                if (!next.isEmpty())
                {
                    next += QLatin1Char('\n');
                }
                next += chunk;
            }
        }
        proc->deleteLater();
        runTesseractSequence(guard, tesseractBin, imagePaths, index + 1, next, tempDir, std::move(*sharedCb));
    };

    QObject::connect(proc, &QProcess::errorOccurred, guard.data(),
                     [advance](QProcess::ProcessError err) {
                         if (err == QProcess::FailedToStart)
                         {
                             advance(false);
                         }
                     });
    QObject::connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), guard.data(),
                     [advance](int exitCode, QProcess::ExitStatus status) {
                         advance(status == QProcess::NormalExit && exitCode == 0);
                     });
    timer->start();
    proc->start(tesseractBin, {imagePaths[index], QStringLiteral("stdout"), QStringLiteral("--psm"),
                               QStringLiteral("3")});
}

} // namespace

namespace NotesAttachments
{

AttachmentKind classifyAttachment(const QString& path)
{
    const QString ext = QFileInfo(path).suffix().toLower();
    if (ext == QLatin1String("png") || ext == QLatin1String("jpg") || ext == QLatin1String("jpeg") ||
        ext == QLatin1String("webp") || ext == QLatin1String("gif") || ext == QLatin1String("bmp"))
    {
        return AttachmentKind::Image;
    }
    if (ext == QLatin1String("pdf"))
    {
        return AttachmentKind::Pdf;
    }
    if (ext == QLatin1String("m4a") || ext == QLatin1String("wav") || ext == QLatin1String("mp3") ||
        ext == QLatin1String("ogg") || ext == QLatin1String("opus") || ext == QLatin1String("flac") ||
        ext == QLatin1String("aac") || ext == QLatin1String("webm"))
    {
        return AttachmentKind::Audio;
    }
    return AttachmentKind::File;
}

QString sanitizeAttachmentFileName(const QString& raw)
{
    QString base = QFileInfo(raw).fileName().trimmed();
    base.replace(QLatin1Char('/'), QLatin1Char('_'));
    base.replace(QLatin1Char('\\'), QLatin1Char('_'));
    while (base.startsWith(QLatin1Char('.')))
    {
        base = base.mid(1);
    }
    base.replace(QStringLiteral(".."), QStringLiteral("_"));

    QString out;
    out.reserve(base.size());
    for (const QChar ch : base)
    {
        if (ch.unicode() < 128 &&
            (ch.isLetterOrNumber() || ch == QLatin1Char('.') || ch == QLatin1Char('-') || ch == QLatin1Char('_') ||
             ch == QLatin1Char(' ')))
        {
            out.append(ch);
        }
        else
        {
            out.append(QLatin1Char('_'));
        }
    }
    out = out.simplified();
    if (out.isEmpty())
    {
        return QStringLiteral("attachment.bin");
    }
    if (out.size() > 100)
    {
        const int dot = out.lastIndexOf(QLatin1Char('.'));
        if (dot > 0 && out.size() - dot <= 10)
        {
            const QString ext = out.mid(dot);
            out = out.left(100 - ext.size()) + ext;
        }
        else
        {
            out = out.left(100);
        }
    }
    return out;
}

QString sanitizeScopeId(const QString& raw)
{
    QString out;
    for (const QChar ch : raw.toLower())
    {
        if (ch.unicode() < 128 && (ch.isLetterOrNumber() || ch == QLatin1Char('-') || ch == QLatin1Char('_')))
        {
            out.append(ch);
        }
        else
        {
            out.append(QLatin1Char('-'));
        }
        if (out.size() >= 64)
        {
            break;
        }
    }
    while (out.startsWith(QLatin1Char('-')))
    {
        out = out.mid(1);
    }
    while (out.endsWith(QLatin1Char('-')))
    {
        out.chop(1);
    }
    return out.isEmpty() ? QStringLiteral("note") : out;
}

ImportedAttachment importFile(const QString& storeRoot, const QString& noteScopeId, const QString& srcFilePath)
{
    ImportedAttachment res;
    const QByteArray srcNative = QFile::encodeName(srcFilePath);
    const int srcFd = ::open(srcNative.constData(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (srcFd < 0)
    {
        res.error = (errno == ELOOP) ? QStringLiteral("Symlink attachments are not allowed")
                                     : QStringLiteral("Source file does not exist");
        return res;
    }
    struct stat st{};
    if (::fstat(srcFd, &st) != 0 || !S_ISREG(st.st_mode))
    {
        ::close(srcFd);
        res.error = QStringLiteral("Source file must be a regular file");
        return res;
    }
    if (st.st_size < 0 || st.st_size > kMaxAttachmentBytes)
    {
        ::close(srcFd);
        res.error = QStringLiteral("File exceeds 25 MB attachment limit");
        return res;
    }

    QByteArray bytes;
    char chunk[16384];
    while (true)
    {
        const ssize_t n = ::read(srcFd, chunk, sizeof(chunk));
        if (n == 0)
        {
            break;
        }
        if (n < 0)
        {
            if (errno == EINTR) continue;
            ::close(srcFd);
            res.error = QStringLiteral("Could not read source file");
            return res;
        }
        if (bytes.size() + n > kMaxAttachmentBytes)
        {
            ::close(srcFd);
            res.error = QStringLiteral("File exceeds 25 MB attachment limit");
            return res;
        }
        bytes.append(chunk, static_cast<qsizetype>(n));
    }
    ::close(srcFd);

    const QString safeScope = sanitizeScopeId(noteScopeId);
    QString scopeDir;
    if (!ensureScopeDir(storeRoot, safeScope, scopeDir))
    {
        res.error = QStringLiteral("Could not create attachments directory");
        return res;
    }

    const QString safeName = sanitizeAttachmentFileName(QFileInfo(srcFilePath).fileName());
    const QString finalName = uniqueFileInDir(scopeDir, safeName);
    const QString absPath = scopeDir + QLatin1Char('/') + finalName;
    if (!writePrivateFile(absPath, bytes))
    {
        res.error = QStringLiteral("Could not write attachment copy");
        return res;
    }

    res.relPath = QStringLiteral(".attachments/%1/%2").arg(safeScope, finalName);
    res.absPath = resolveSafeAttachmentPath(storeRoot, res.relPath);
    if (res.absPath.isEmpty())
    {
        QFile::remove(absPath);
        res.relPath.clear();
        res.error = QStringLiteral("Attachment path escaped root directory");
        return res;
    }
    res.displayName = finalName;
    res.kind = classifyAttachment(finalName);
    res.ok = true;
    return res;
}

ImportedAttachment importImage(const QString& storeRoot, const QString& noteScopeId, const QImage& image,
                               const QString& baseName)
{
    ImportedAttachment res;
    if (image.isNull())
    {
        res.error = QStringLiteral("Image is empty");
        return res;
    }
    QByteArray pngBytes;
    QBuffer buf(&pngBytes);
    if (!buf.open(QIODevice::WriteOnly) || !image.save(&buf, "PNG"))
    {
        res.error = QStringLiteral("Could not encode PNG image");
        return res;
    }
    if (pngBytes.size() > kMaxAttachmentBytes)
    {
        res.error = QStringLiteral("Image exceeds 25 MB attachment limit");
        return res;
    }

    const QString safeScope = sanitizeScopeId(noteScopeId);
    QString scopeDir;
    if (!ensureScopeDir(storeRoot, safeScope, scopeDir))
    {
        res.error = QStringLiteral("Could not create attachments directory");
        return res;
    }

    QString safeName = sanitizeAttachmentFileName(baseName);
    if (!safeName.endsWith(QLatin1String(".png"), Qt::CaseInsensitive))
    {
        safeName += QStringLiteral(".png");
    }
    const QString finalName = uniqueFileInDir(scopeDir, safeName);
    const QString absPath = scopeDir + QLatin1Char('/') + finalName;
    if (!writePrivateFile(absPath, pngBytes))
    {
        res.error = QStringLiteral("Could not save image attachment");
        return res;
    }

    res.relPath = QStringLiteral(".attachments/%1/%2").arg(safeScope, finalName);
    res.absPath = resolveSafeAttachmentPath(storeRoot, res.relPath);
    res.displayName = finalName;
    res.kind = AttachmentKind::Image;
    res.ok = !res.absPath.isEmpty();
    return res;
}

QString allocateAttachmentPath(const QString& storeRoot, const QString& noteScopeId, const QString& baseName,
                               QString* relPathOut)
{
    const QString safeScope = sanitizeScopeId(noteScopeId);
    QString scopeDir;
    if (!ensureScopeDir(storeRoot, safeScope, scopeDir))
    {
        return QString();
    }
    const QString safeName = sanitizeAttachmentFileName(baseName);
    const QString finalName = uniqueFileInDir(scopeDir, safeName);
    if (relPathOut)
    {
        *relPathOut = QStringLiteral(".attachments/%1/%2").arg(safeScope, finalName);
    }
    return scopeDir + QLatin1Char('/') + finalName;
}

QStringList extractAttachmentRelPaths(const QString& markdown)
{
    QStringList out;
    static const QRegularExpression kRefRe(QStringLiteral("\\]\\((\\.attachments/[^)\\s]+)\\)"));
    auto it = kRefRe.globalMatch(markdown);
    while (it.hasNext())
    {
        const QString rel = it.next().captured(1).trimmed();
        if (!rel.contains(QStringLiteral("..")) && !rel.contains(QLatin1Char('\\')) && !out.contains(rel))
        {
            out.append(rel);
        }
    }
    return out;
}

QString resolveSafeAttachmentPath(const QString& storeRoot, const QString& relPath)
{
    if (!relPath.startsWith(QLatin1String(".attachments/")) || relPath.contains(QLatin1Char('\\')))
    {
        return QString();
    }
    const QStringList parts = relPath.split(QLatin1Char('/'));
    for (const QString& part : parts)
    {
        if (part.isEmpty() || part == QLatin1String(".") || part == QLatin1String(".."))
        {
            return QString();
        }
    }
    const QString attRootCanon =
        QFileInfo(QDir::cleanPath(storeRoot) + QLatin1Char('/') + QLatin1String(kAttachmentsDir)).canonicalFilePath();
    if (attRootCanon.isEmpty())
    {
        return QString();
    }
    const QFileInfo target(QDir::cleanPath(storeRoot) + QLatin1Char('/') + relPath);
    if (!target.exists() || target.isSymLink())
    {
        return QString();
    }
    const QString targetCanon = target.canonicalFilePath();
    if (targetCanon.isEmpty() || !targetCanon.startsWith(attRootCanon + QLatin1Char('/')))
    {
        return QString();
    }
    return targetCanon;
}

void runOcrAsync(QObject* context, const QString& absPath, AttachmentKind kind,
                 std::function<void(const QString& extractedText)> callback)
{
    if (!context || absPath.isEmpty() || !callback)
    {
        return;
    }
    if (!QDir::isAbsolutePath(absPath))
    {
        callback(QString());
        return;
    }
    QPointer<QObject> guard(context);
    const QString tesseractBin = QStandardPaths::findExecutable(QStringLiteral("tesseract"));

    if (kind == AttachmentKind::Image)
    {
        if (tesseractBin.isEmpty())
        {
            callback(QString());
            return;
        }
        runTesseractSequence(guard, tesseractBin, {absPath}, 0, QString(), nullptr, std::move(callback));
        return;
    }

    if (kind == AttachmentKind::Pdf)
    {
        const QString pdftotextBin = QStandardPaths::findExecutable(QStringLiteral("pdftotext"));
        if (!pdftotextBin.isEmpty())
        {
            constexpr qint64 kMaxOcrBytes = static_cast<qint64>(kMaxOcrChars) * 4;
            auto* proc = new QProcess(context);
            auto* timer = new QTimer(proc);
            timer->setSingleShot(true);
            timer->setInterval(10000);
            QObject::connect(timer, &QTimer::timeout, proc, &QProcess::kill);

            auto outBuf = std::make_shared<QByteArray>();
            auto done = std::make_shared<bool>(false);
            auto sharedCb = std::make_shared<std::function<void(const QString&)>>(std::move(callback));

            QObject::connect(proc, &QProcess::readyReadStandardOutput, context, [proc, outBuf, kMaxOcrBytes]() {
                const QByteArray chunk = proc->readAllStandardOutput();
                if (outBuf->size() + chunk.size() > kMaxOcrBytes)
                {
                    outBuf->append(chunk.left(qMax<qsizetype>(0, kMaxOcrBytes - outBuf->size())));
                    proc->kill();
                    return;
                }
                outBuf->append(chunk);
            });

            auto handleDone = [guard, proc, timer, absPath, tesseractBin, outBuf, done, sharedCb](bool ok) {
                if (*done)
                {
                    return;
                }
                *done = true;
                timer->stop();
                QString text;
                if (ok)
                {
                    const QByteArray tail = proc->readAllStandardOutput();
                    if (!tail.isEmpty() && outBuf->size() < kMaxOcrBytes)
                    {
                        outBuf->append(tail.left(qMax<qsizetype>(0, kMaxOcrBytes - outBuf->size())));
                    }
                    text = QString::fromUtf8(*outBuf).trimmed();
                }
                proc->deleteLater();
                QString compact = text;
                compact.remove(QRegularExpression(QStringLiteral("\\s+")));
                if (compact.size() >= 20 || tesseractBin.isEmpty())
                {
                    if (guard)
                    {
                        (*sharedCb)(text.left(kMaxOcrChars));
                    }
                    return;
                }
                // Fallback to pdftoppm + tesseract for scanned PDFs.
                const QString pdftoppmBin = QStandardPaths::findExecutable(QStringLiteral("pdftoppm"));
                if (pdftoppmBin.isEmpty() || !guard)
                {
                    if (guard)
                    {
                        (*sharedCb)(text.left(kMaxOcrChars));
                    }
                    return;
                }
                auto tempDir = std::make_shared<QTemporaryDir>();
                if (!tempDir->isValid())
                {
                    (*sharedCb)(text.left(kMaxOcrChars));
                    return;
                }
                ::chmod(QFile::encodeName(tempDir->path()).constData(), 0700);
                const QString prefix = tempDir->filePath(QStringLiteral("page"));
                auto* ppm = new QProcess(guard.data());
                auto* pTimer = new QTimer(ppm);
                pTimer->setSingleShot(true);
                pTimer->setInterval(15000);
                auto ppmDone = std::make_shared<bool>(false);
                auto finishPpm = [guard, ppm, pTimer, tempDir, tesseractBin, ppmDone, sharedCb]() {
                    if (*ppmDone)
                    {
                        return;
                    }
                    *ppmDone = true;
                    pTimer->stop();
                    ppm->deleteLater();
                    if (!guard)
                    {
                        return;
                    }
                    QDir td(tempDir->path());
                    QStringList pages = td.entryList({QStringLiteral("page-*.png")}, QDir::Files | QDir::NoSymLinks, QDir::Name);
                    QStringList absPages;
                    for (const QString& p : pages)
                    {
                        absPages.append(td.filePath(p));
                    }
                    runTesseractSequence(guard, tesseractBin, absPages, 0, QString(), tempDir,
                                         std::move(*sharedCb));
                };
                QObject::connect(pTimer, &QTimer::timeout, ppm, &QProcess::kill);
                QObject::connect(ppm, &QProcess::errorOccurred, guard.data(),
                                 [finishPpm](QProcess::ProcessError err) {
                                     if (err == QProcess::FailedToStart) finishPpm();
                                 });
                QObject::connect(ppm, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), guard.data(),
                                 [finishPpm](int, QProcess::ExitStatus) { finishPpm(); });
                pTimer->start();
                ppm->start(pdftoppmBin, {QStringLiteral("-png"), QStringLiteral("-r"), QStringLiteral("150"),
                                         QStringLiteral("-f"), QStringLiteral("1"), QStringLiteral("-l"),
                                         QStringLiteral("5"), absPath, prefix});
            };

            QObject::connect(proc, &QProcess::errorOccurred, context,
                             [handleDone](QProcess::ProcessError err) {
                                 if (err == QProcess::FailedToStart) handleDone(false);
                             });
            QObject::connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), context,
                             [handleDone](int exitCode, QProcess::ExitStatus status) {
                                 handleDone(status == QProcess::NormalExit && exitCode == 0);
                             });
            timer->start();
            proc->start(pdftotextBin, {absPath, QStringLiteral("-")});
            return;
        }
    }

    callback(QString());
}

} // namespace NotesAttachments
