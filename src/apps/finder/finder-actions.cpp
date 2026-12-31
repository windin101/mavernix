#include "finder-actions.hpp"
#include "finder-model.hpp"
#include "finder-ops.hpp"
#include "finder-thumbs.hpp"

#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QImage>
#include <QImageReader>
#include <QImageWriter>
#include <QLabel>
#include <QLineEdit>
#include <QMetaObject>
#include <QMimeData>
#include <QPointer>
#include <QPushButton>
#include <QRunnable>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QThreadPool>
#include <QTransform>
#include <QVBoxLayout>

#include <cstdio>
#include <cstring>
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace
{

constexpr qint64 kMaxQuickActionImageBytes = 40LL * 1024 * 1024;
constexpr int kMaxQuickActionImageDim = 12000;

bool verifyRegularNoFollow(const QString& path, qint64 maxBytes, QString* errorOut)
{
    struct stat st{};
    if (::lstat(QFile::encodeName(path).constData(), &st) != 0)
    {
        if (errorOut) *errorOut = QString::fromLocal8Bit(std::strerror(errno));
        return false;
    }
    if (S_ISLNK(st.st_mode) || !S_ISREG(st.st_mode))
    {
        if (errorOut) *errorOut = QStringLiteral("Operation only supports regular files.");
        return false;
    }
    if (maxBytes > 0 && st.st_size > maxBytes)
    {
        if (errorOut) *errorOut = QStringLiteral("File is too large for this action.");
        return false;
    }
    return true;
}

bool renameNoReplace(const QString& src, const QString& dst, int* errnoOut = nullptr, QString* errorOut = nullptr)
{
    const QByteArray srcEnc = QFile::encodeName(src);
    const QByteArray dstEnc = QFile::encodeName(dst);
#ifdef RENAME_NOREPLACE
    if (::renameat2(AT_FDCWD, srcEnc.constData(), AT_FDCWD, dstEnc.constData(), RENAME_NOREPLACE) == 0)
    {
        return true;
    }
    const int err = errno;
    if (err != ENOSYS && err != EINVAL && err != EOPNOTSUPP)
    {
        if (errnoOut) *errnoOut = err;
        if (errorOut) *errorOut = QString::fromLocal8Bit(std::strerror(err));
        return false;
    }
#endif
    if (::link(srcEnc.constData(), dstEnc.constData()) != 0)
    {
        const int err2 = errno;
        if (errnoOut) *errnoOut = err2;
        if (errorOut) *errorOut = QString::fromLocal8Bit(std::strerror(err2));
        return false;
    }
    ::unlink(srcEnc.constData());
    return true;
}

bool placeUniqueNoReplace(const QString& tmpPath,
                          const QString& parentDir,
                          const QString& desiredBaseName,
                          QString* createdPathOut,
                          QString* errorOut)
{
    for (int attempt = 0; attempt < 16; ++attempt)
    {
        const QString destName = uniqueAvailableName(parentDir, desiredBaseName);
        const QString destPath = QDir::cleanPath(parentDir + QLatin1Char('/') + destName);
        int err = 0;
        if (renameNoReplace(tmpPath, destPath, &err, errorOut))
        {
            if (createdPathOut) *createdPathOut = destPath;
            return true;
        }
        if (err != EEXIST)
        {
            return false;
        }
    }
    if (errorOut) *errorOut = QStringLiteral("Could not allocate a unique output file name.");
    return false;
}

bool readImageNoFollow(const QString& srcPath,
                       qint64 maxBytes,
                       QImage* imgOut,
                       QByteArray* formatOut,
                       QString* errorOut)
{
    if (!srcPath.startsWith(QLatin1Char('/')))
    {
        if (errorOut) *errorOut = QStringLiteral("Path must be absolute.");
        return false;
    }
    const int fd = ::open(QFile::encodeName(srcPath).constData(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
    {
        if (errorOut) *errorOut = QString::fromLocal8Bit(std::strerror(errno));
        return false;
    }
    struct stat st{};
    if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode))
    {
        ::close(fd);
        if (errorOut) *errorOut = QStringLiteral("Operation only supports regular files.");
        return false;
    }
    if (maxBytes > 0 && st.st_size > maxBytes)
    {
        ::close(fd);
        if (errorOut) *errorOut = QStringLiteral("File is too large for this action.");
        return false;
    }
    QFile file;
    if (!file.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle))
    {
        ::close(fd);
        if (errorOut) *errorOut = QStringLiteral("Cannot open image file.");
        return false;
    }
    QImageReader reader(&file);
    reader.setAutoTransform(true);
    const QSize sz = reader.size();
    if (!reader.canRead() || !sz.isValid() || sz.width() <= 0 || sz.height() <= 0 ||
        sz.width() > kMaxQuickActionImageDim || sz.height() > kMaxQuickActionImageDim)
    {
        if (errorOut) *errorOut = QStringLiteral("Cannot read image file.");
        return false;
    }
    if (formatOut) *formatOut = reader.format().toLower();
    const QImage img = reader.read();
    if (img.isNull())
    {
        if (errorOut) *errorOut = QStringLiteral("Failed to decode image.");
        return false;
    }
    if (imgOut) *imgOut = img;
    return true;
}

} // namespace

bool rotateImageFileSafe(const QString& path, int degreesClockwise, QString* errorOut)
{
    if (path.endsWith(QLatin1String(".svgz"), Qt::CaseInsensitive))
    {
        if (errorOut) *errorOut = QStringLiteral("Compressed SVG files cannot be rotated directly.");
        return false;
    }
    QImage img;
    QByteArray fmt;
    if (!readImageNoFollow(path, kMaxQuickActionImageBytes, &img, &fmt, errorOut))
    {
        return false;
    }
    const QImage rotated = img.transformed(QTransform().rotate(degreesClockwise), Qt::SmoothTransformation);
    if (!verifyRegularNoFollow(path, kMaxQuickActionImageBytes, errorOut))
    {
        return false;
    }
    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly))
    {
        if (errorOut) *errorOut = out.errorString();
        return false;
    }
    const QByteArray writeFmt = fmt.isEmpty() ? QByteArray("png") : fmt;
    QImageWriter writer(&out, writeFmt);
    if (writeFmt == "jpeg" || writeFmt == "jpg")
    {
        writer.setQuality(92);
    }
    else if (writeFmt == "webp")
    {
        writer.setQuality(90);
    }
    if (!writer.write(rotated))
    {
        out.cancelWriting();
        if (errorOut) *errorOut = writer.errorString();
        return false;
    }
    if (!out.commit())
    {
        if (errorOut) *errorOut = out.errorString();
        return false;
    }
    return true;
}

bool convertImageFileSafe(const QString& srcPath,
                          const QString& targetExt,
                          QString* createdPathOut,
                          QString* errorOut)
{
    if (srcPath.endsWith(QLatin1String(".svgz"), Qt::CaseInsensitive))
    {
        if (errorOut) *errorOut = QStringLiteral("Compressed SVG files cannot be converted directly.");
        return false;
    }
    const QString ext = targetExt.trimmed().toLower();
    QByteArray fmt;
    int quality = -1;
    if (ext == QLatin1String("png")) { fmt = "png"; }
    else if (ext == QLatin1String("jpg") || ext == QLatin1String("jpeg")) { fmt = "jpeg"; quality = 90; }
    else if (ext == QLatin1String("webp")) { fmt = "webp"; quality = 88; }
    else
    {
        if (errorOut) *errorOut = QStringLiteral("Unsupported image format.");
        return false;
    }

    QImage img;
    if (!readImageNoFollow(srcPath, kMaxQuickActionImageBytes, &img, nullptr, errorOut))
    {
        return false;
    }

    const QFileInfo fi(srcPath);
    const QString parentDir = fi.absolutePath();
    QTemporaryDir tmpDir(parentDir + QStringLiteral("/.mavernix-qa-XXXXXX"));
    if (!tmpDir.isValid())
    {
        if (errorOut) *errorOut = QStringLiteral("Could not create temporary staging folder.");
        return false;
    }
    ::chmod(QFile::encodeName(tmpDir.path()).constData(), 0700);
    const QString tmpPath = tmpDir.filePath(QStringLiteral("out.") + ext);

    QFile out(tmpPath);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
        if (errorOut) *errorOut = out.errorString();
        return false;
    }
    QImageWriter writer(&out, fmt);
    if (quality > 0)
    {
        writer.setQuality(quality);
    }
    if (!writer.write(img))
    {
        if (errorOut) *errorOut = writer.errorString();
        return false;
    }
    out.close();

    return placeUniqueNoReplace(tmpPath, parentDir, fi.completeBaseName() + QLatin1Char('.') + ext,
                                createdPathOut, errorOut);
}

bool convertVideoToMp4Safe(const QString& srcPath, QString* createdPathOut, QString* errorOut)
{
    if (!isRegularNonSymlinkFile(srcPath))
    {
        if (errorOut) *errorOut = QStringLiteral("Operation only supports regular files.");
        return false;
    }
    const QFileInfo fi(srcPath);
    const QString parentDir = fi.absolutePath();
    QTemporaryDir tmpDir(parentDir + QStringLiteral("/.mavernix-qa-XXXXXX"));
    if (!tmpDir.isValid())
    {
        if (errorOut) *errorOut = QStringLiteral("Could not create temporary staging folder.");
        return false;
    }
    ::chmod(QFile::encodeName(tmpDir.path()).constData(), 0700);
    const QString tmpPath = tmpDir.filePath(QStringLiteral("out.mp4"));
    const QStringList args = {
        QStringLiteral("-nostdin"),
        QStringLiteral("-hide_banner"),
        QStringLiteral("-loglevel"), QStringLiteral("error"),
        QStringLiteral("-protocol_whitelist"), QStringLiteral("file"),
        QStringLiteral("-threads"), QStringLiteral("2"),
        QStringLiteral("-i"), srcPath,
        QStringLiteral("-c:v"), QStringLiteral("libx264"),
        QStringLiteral("-preset"), QStringLiteral("veryfast"),
        QStringLiteral("-crf"), QStringLiteral("23"),
        QStringLiteral("-c:a"), QStringLiteral("aac"),
        QStringLiteral("-movflags"), QStringLiteral("+faststart"),
        QStringLiteral("-y"),
        tmpPath,
    };
    const bool ok = runCappedSubprocess(
        QStringLiteral("ffmpeg"), args, 120000, 2560LL * 1024 * 1024, 120);
    if (!ok || !QFileInfo::exists(tmpPath) || QFileInfo(tmpPath).size() == 0)
    {
        if (errorOut) *errorOut = QStringLiteral("ffmpeg conversion to MP4 failed.");
        return false;
    }
    return placeUniqueNoReplace(tmpPath, parentDir, fi.completeBaseName() + QStringLiteral(".mp4"),
                                createdPathOut, errorOut);
}

bool extractAudioMp3Safe(const QString& srcPath, QString* createdPathOut, QString* errorOut)
{
    if (!isRegularNonSymlinkFile(srcPath))
    {
        if (errorOut) *errorOut = QStringLiteral("Operation only supports regular files.");
        return false;
    }
    const QFileInfo fi(srcPath);
    const QString parentDir = fi.absolutePath();
    QTemporaryDir tmpDir(parentDir + QStringLiteral("/.mavernix-qa-XXXXXX"));
    if (!tmpDir.isValid())
    {
        if (errorOut) *errorOut = QStringLiteral("Could not create temporary staging folder.");
        return false;
    }
    ::chmod(QFile::encodeName(tmpDir.path()).constData(), 0700);
    const QString tmpPath = tmpDir.filePath(QStringLiteral("out.mp3"));
    const QStringList args = {
        QStringLiteral("-nostdin"),
        QStringLiteral("-hide_banner"),
        QStringLiteral("-loglevel"), QStringLiteral("error"),
        QStringLiteral("-protocol_whitelist"), QStringLiteral("file"),
        QStringLiteral("-i"), srcPath,
        QStringLiteral("-vn"),
        QStringLiteral("-c:a"), QStringLiteral("libmp3lame"),
        QStringLiteral("-q:a"), QStringLiteral("2"),
        QStringLiteral("-y"),
        tmpPath,
    };
    const bool ok = runCappedSubprocess(
        QStringLiteral("ffmpeg"), args, 60000, 1024LL * 1024 * 1024, 60);
    if (!ok || !QFileInfo::exists(tmpPath) || QFileInfo(tmpPath).size() == 0)
    {
        if (errorOut) *errorOut = QStringLiteral("ffmpeg audio extraction failed.");
        return false;
    }
    return placeUniqueNoReplace(tmpPath, parentDir, fi.completeBaseName() + QStringLiteral(".mp3"),
                                createdPathOut, errorOut);
}

FileChecksums computeFileChecksumsSafe(const QString& path, const std::atomic_bool* cancel)
{
    FileChecksums res;
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_NOFOLLOW);
    if (fd < 0)
    {
        res.error = QString::fromLocal8Bit(std::strerror(errno));
        return res;
    }
    struct stat st{};
    if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode))
    {
        ::close(fd);
        res.error = QStringLiteral("Checksums only support regular files.");
        return res;
    }

    QCryptographicHash sha(QCryptographicHash::Sha256);
    QCryptographicHash md5(QCryptographicHash::Md5);
    char buf[262144];
    while (true)
    {
        if (cancel && cancel->load(std::memory_order_relaxed))
        {
            ::close(fd);
            res.error = QStringLiteral("Cancelled.");
            return res;
        }
        const ssize_t n = ::read(fd, buf, sizeof(buf));
        if (n < 0)
        {
            if (errno == EINTR) continue;
            res.error = QString::fromLocal8Bit(std::strerror(errno));
            ::close(fd);
            return res;
        }
        if (n == 0)
        {
            break;
        }
        sha.addData(QByteArrayView(buf, n));
        md5.addData(QByteArrayView(buf, n));
        res.bytes += n;
    }
    ::close(fd);
    res.sha256 = QString::fromLatin1(sha.result().toHex());
    res.md5 = QString::fromLatin1(md5.result().toHex());
    res.ok = true;
    return res;
}

bool createFileFromClipboardSafe(const QString& destDir,
                                 const QMimeData* mime,
                                 QString* createdPathOut,
                                 QString* errorOut)
{
    if (!mime)
    {
        if (errorOut) *errorOut = QStringLiteral("Clipboard is empty.");
        return false;
    }
    const QString cleanedDir = QDir::cleanPath(destDir);
    if (!QDir(cleanedDir).exists())
    {
        if (errorOut) *errorOut = QStringLiteral("Destination folder does not exist.");
        return false;
    }

    if (mime->hasImage())
    {
        const QImage img = qvariant_cast<QImage>(mime->imageData());
        if (!img.isNull())
        {
            const QString name = uniqueAvailableName(cleanedDir, QStringLiteral("Clipboard.png"));
            const QString destPath = QDir::cleanPath(cleanedDir + QLatin1Char('/') + name);
            QSaveFile out(destPath);
            if (!out.open(QIODevice::WriteOnly))
            {
                if (errorOut) *errorOut = out.errorString();
                return false;
            }
            if (!img.save(&out, "PNG") || !out.commit())
            {
                out.cancelWriting();
                if (errorOut) *errorOut = QStringLiteral("Could not save clipboard image.");
                return false;
            }
            if (createdPathOut) *createdPathOut = destPath;
            return true;
        }
    }

    if (mime->hasText())
    {
        const QString text = mime->text();
        if (!text.isEmpty())
        {
            const QString name = uniqueAvailableName(cleanedDir, QStringLiteral("Clipboard.txt"));
            const QString destPath = QDir::cleanPath(cleanedDir + QLatin1Char('/') + name);
            QSaveFile out(destPath);
            if (!out.open(QIODevice::WriteOnly))
            {
                if (errorOut) *errorOut = out.errorString();
                return false;
            }
            out.write(text.toUtf8());
            if (!out.commit())
            {
                if (errorOut) *errorOut = out.errorString();
                return false;
            }
            if (createdPathOut) *createdPathOut = destPath;
            return true;
        }
    }

    if (errorOut) *errorOut = QStringLiteral("Clipboard does not contain text or an image.");
    return false;
}

FinderChecksumDialog::FinderChecksumDialog(const QString& path, QWidget* parent)
    : QDialog(parent, Qt::Dialog),
      m_path(QDir::cleanPath(path))
{
    setAttribute(Qt::WA_DeleteOnClose, true);
    resize(560, 195);
    setMinimumWidth(420);

    const QString name = sanitizeDisplayName(QFileInfo(m_path).fileName());
    setWindowTitle(QStringLiteral("Checksums — %1").arg(name));

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 14, 16, 14);
    root->setSpacing(10);

    m_headerLabel = new QLabel(name, this);
    m_headerLabel->setTextFormat(Qt::PlainText);
    QFont hf = m_headerLabel->font();
    hf.setBold(true);
    hf.setPixelSize(14);
    m_headerLabel->setFont(hf);
    m_sizeLabel = new QLabel(QStringLiteral("Calculating…"), this);
    m_sizeLabel->setTextFormat(Qt::PlainText);
    root->addWidget(m_headerLabel);
    root->addWidget(m_sizeLabel);

    QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    mono.setPointSize(qMax(9, mono.pointSize() - 1));

    auto* form = new QFormLayout();
    form->setSpacing(6);

    auto makeRow = [&](QLineEdit*& edit) {
        auto* row = new QWidget(this);
        auto* h = new QHBoxLayout(row);
        h->setContentsMargins(0, 0, 0, 0);
        h->setSpacing(6);
        edit = new QLineEdit(row);
        edit->setReadOnly(true);
        edit->setFont(mono);
        auto* copyBtn = new QPushButton(QStringLiteral("Copy"), row);
        connect(copyBtn, &QPushButton::clicked, this, [edit]() {
            if (!edit->text().isEmpty())
            {
                QApplication::clipboard()->setText(edit->text());
            }
        });
        h->addWidget(edit, 1);
        h->addWidget(copyBtn);
        return row;
    };

    form->addRow(QStringLiteral("SHA-256:"), makeRow(m_shaEdit));
    form->addRow(QStringLiteral("MD5:"), makeRow(m_md5Edit));
    root->addLayout(form);

    m_statusLabel = new QLabel(this);
    m_statusLabel->setTextFormat(Qt::PlainText);
    m_statusLabel->setWordWrap(true);
    root->addWidget(m_statusLabel);

    auto cancel = std::make_shared<std::atomic_bool>(false);
    m_cancel = cancel;
    QPointer<FinderChecksumDialog> self(this);
    const QString filePath = m_path;

    class HashTask : public QRunnable
    {
      public:
        HashTask(QPointer<FinderChecksumDialog> dlg, std::shared_ptr<std::atomic_bool> c, QString p)
            : m_dlg(std::move(dlg)), m_cancel(std::move(c)), m_path(std::move(p))
        {
            setAutoDelete(true);
        }
        void run() override
        {
            const FileChecksums r = computeFileChecksumsSafe(m_path, m_cancel.get());
            if (m_cancel->load(std::memory_order_relaxed))
            {
                return;
            }
            if (QCoreApplication* app = QCoreApplication::instance())
            {
                QMetaObject::invokeMethod(
                    app,
                    [dlg = m_dlg, r]() {
                        if (!dlg) return;
                        if (!r.ok)
                        {
                            dlg->m_sizeLabel->setText(QStringLiteral("Failed"));
                            dlg->m_statusLabel->setText(r.error);
                            return;
                        }
                        dlg->m_sizeLabel->setText(QStringLiteral("%1 (%2 bytes)").arg(formatByteSize(r.bytes)).arg(r.bytes));
                        dlg->m_shaEdit->setText(r.sha256);
                        dlg->m_md5Edit->setText(r.md5);
                    },
                    Qt::QueuedConnection);
            }
        }

      private:
        QPointer<FinderChecksumDialog> m_dlg;
        std::shared_ptr<std::atomic_bool> m_cancel;
        QString m_path;
    };
    QThreadPool::globalInstance()->start(new HashTask(self, cancel, filePath));
}

void FinderChecksumDialog::applyTheme(const FinderThemeSpec& spec)
{
    setStyleSheet(QStringLiteral(
                      "QDialog { background: %1; color: %2; } "
                      "QLineEdit { background: %3; color: %2; border: 1px solid %4; border-radius: %5px; padding: 3px 6px; } "
                      "QPushButton { background: %6; color: %2; border: 1px solid %7; border-radius: %5px; padding: 3px 10px; } "
                      "QPushButton:hover { background: %8; }")
                      .arg(spec.windowBg.name(QColor::HexArgb),
                           spec.textColor.name(QColor::HexArgb),
                           spec.contentBg.name(QColor::HexArgb),
                           spec.divider.name(QColor::HexArgb))
                      .arg(qMin(spec.controlRadius, 6))
                      .arg(spec.buttonBg.name(QColor::HexArgb),
                           spec.buttonBorder.name(QColor::HexArgb),
                           spec.buttonHover.name(QColor::HexArgb)));
    m_sizeLabel->setStyleSheet(QStringLiteral("color: %1; font-size: 12px;").arg(spec.mutedText.name(QColor::HexArgb)));
    m_statusLabel->setStyleSheet(QStringLiteral("color: %1; font-size: 11px;").arg(spec.mutedText.name(QColor::HexArgb)));
}

void FinderChecksumDialog::closeEvent(QCloseEvent* event)
{
    if (m_cancel)
    {
        m_cancel->store(true, std::memory_order_relaxed);
    }
    QDialog::closeEvent(event);
}
