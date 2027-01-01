// Safe attachment storage (.attachments/<scope>/, mode 0600) and non-blocking
// local OCR indexing (tesseract / pdftotext / pdftoppm invoked directly via QProcess).

#pragma once

#include <QImage>
#include <QString>
#include <QStringList>

#include <functional>

class QObject;

namespace NotesAttachments
{

constexpr qint64 kMaxAttachmentBytes = 25 * 1024 * 1024;
constexpr int kMaxOcrChars = 65536;

enum class AttachmentKind
{
    Image,
    Pdf,
    Audio,
    File,
};

struct ImportedAttachment
{
    bool ok = false;
    QString relPath;
    QString absPath;
    QString displayName;
    AttachmentKind kind = AttachmentKind::File;
    QString error;
};

AttachmentKind classifyAttachment(const QString& path);
QString sanitizeAttachmentFileName(const QString& raw);
QString sanitizeScopeId(const QString& raw);

ImportedAttachment importFile(const QString& storeRoot, const QString& noteScopeId, const QString& srcFilePath);
ImportedAttachment importImage(const QString& storeRoot, const QString& noteScopeId, const QImage& image,
                               const QString& baseName = QStringLiteral("image.png"));
QString allocateAttachmentPath(const QString& storeRoot, const QString& noteScopeId, const QString& baseName,
                               QString* relPathOut = nullptr);

QStringList extractAttachmentRelPaths(const QString& markdown);
QString resolveSafeAttachmentPath(const QString& storeRoot, const QString& relPath);

void runOcrAsync(QObject* context, const QString& absPath, AttachmentKind kind,
                 std::function<void(const QString& extractedText)> callback);

} // namespace NotesAttachments
