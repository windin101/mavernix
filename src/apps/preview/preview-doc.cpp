#include "preview-doc.hpp"

#include <QBuffer>
#include <QFileInfo>
#include <QImageReader>
#include <QSaveFile>
#include <QTransform>

bool PreviewDocument::load(const QString& path, QString* error)
{
    clear();
    const QFileInfo fi(path);
    if (!fi.exists() || !fi.isFile())
    {
        if (error) *error = QStringLiteral("File not found: %1").arg(path);
        return false;
    }

    const QString suffix = fi.suffix().toLower();
    if (suffix == QLatin1String("pdf"))
    {
        auto pdf = std::make_unique<QPdfDocument>();
        const auto err = pdf->load(path);
        if (err != QPdfDocument::Error::None || pdf->pageCount() <= 0)
        {
            if (error) *error = QStringLiteral("Could not open PDF document.");
            return false;
        }
        m_pdf = std::move(pdf);
        m_kind = Kind::Pdf;
        m_path = path;
        m_format = QStringLiteral("PDF");
        return true;
    }

    QImageReader reader(path);
    reader.setAutoTransform(true);
    const QImage img = reader.read();
    if (img.isNull())
    {
        if (error) *error = QStringLiteral("Could not load image: %1").arg(reader.errorString());
        return false;
    }
    m_image = img;
    m_kind = Kind::Image;
    m_path = path;
    m_format = QString::fromLatin1(reader.format()).toUpper();
    if (m_format.isEmpty()) m_format = suffix.toUpper();
    return true;
}

void PreviewDocument::clear()
{
    m_kind = Kind::None;
    m_path.clear();
    m_format.clear();
    m_image = QImage();
    m_pdf.reset();
    m_rotationDeg = 0;
    m_flipH = false;
    m_flipV = false;
}

int PreviewDocument::pageCount() const
{
    if (m_kind == Kind::Image) return 1;
    if (m_kind == Kind::Pdf && m_pdf) return m_pdf->pageCount();
    return 0;
}

QSize PreviewDocument::pagePixelSize(int pageIndex) const
{
    QSize base;
    if (m_kind == Kind::Image)
    {
        base = m_image.size();
    }
    else if (m_kind == Kind::Pdf && m_pdf && pageIndex >= 0 && pageIndex < m_pdf->pageCount())
    {
        base = m_pdf->pagePointSize(pageIndex).toSize();
    }
    if (m_rotationDeg == 90 || m_rotationDeg == 270)
    {
        return QSize(base.height(), base.width());
    }
    return base;
}

void PreviewDocument::rotateLeft()
{
    m_rotationDeg = (m_rotationDeg + 270) % 360;
}

void PreviewDocument::rotateRight()
{
    m_rotationDeg = (m_rotationDeg + 90) % 360;
}

void PreviewDocument::flipHorizontal()
{
    m_flipH = !m_flipH;
}

void PreviewDocument::flipVertical()
{
    m_flipV = !m_flipV;
}

bool PreviewDocument::resizeImage(const QSize& targetSize)
{
    if (m_kind != Kind::Image || !targetSize.isValid() || targetSize.width() <= 0 || targetSize.height() <= 0)
    {
        return false;
    }
    m_image = m_image.scaled(targetSize, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    return true;
}

QImage PreviewDocument::applyTransforms(const QImage& src) const
{
    if (src.isNull()) return src;
    QImage out = src;
    if (m_flipH || m_flipV)
    {
        out = out.flipped((m_flipH ? Qt::Horizontal : Qt::Orientations()) |
                          (m_flipV ? Qt::Vertical : Qt::Orientations()));
    }
    if (m_rotationDeg != 0)
    {
        QTransform xf;
        xf.rotate(m_rotationDeg);
        out = out.transformed(xf, Qt::SmoothTransformation);
    }
    return out;
}

QImage PreviewDocument::renderPage(int pageIndex, double scale) const
{
    const double clampedScale = qBound(0.05, scale, 8.0);
    if (m_kind == Kind::Image)
    {
        QImage out = applyTransforms(m_image);
        if (qAbs(clampedScale - 1.0) > 0.001)
        {
            const QSize s(qMax(1, static_cast<int>(out.width() * clampedScale)),
                          qMax(1, static_cast<int>(out.height() * clampedScale)));
            out = out.scaled(s, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        }
        return out;
    }
    if (m_kind == Kind::Pdf && m_pdf && pageIndex >= 0 && pageIndex < m_pdf->pageCount())
    {
        const QSizeF pt = m_pdf->pagePointSize(pageIndex);
        const QSize renderSize(qMax(1, static_cast<int>(pt.width() * clampedScale * 1.5)),
                               qMax(1, static_cast<int>(pt.height() * clampedScale * 1.5)));
        QImage pageImg = m_pdf->render(pageIndex, renderSize);
        return applyTransforms(pageImg);
    }
    return {};
}

bool PreviewDocument::exportImage(const QString& destPath, const QString& format, int quality, QString* error) const
{
    if (m_kind == Kind::None)
    {
        if (error) *error = QStringLiteral("No document open.");
        return false;
    }
    const QImage img = renderPage(0, 1.0);
    if (img.isNull())
    {
        if (error) *error = QStringLiteral("Failed to render image.");
        return false;
    }

    QByteArray fmt = format.trimmed().toUpper().toLatin1();
    if (fmt == "JPG") fmt = "JPEG";
    if (fmt.isEmpty()) fmt = "PNG";

    QByteArray bytes;
    QBuffer buf(&bytes);
    buf.open(QIODevice::WriteOnly);
    if (!img.save(&buf, fmt.constData(), qBound(1, quality, 100)))
    {
        if (error) *error = QStringLiteral("Format %1 is not supported.").arg(QString::fromLatin1(fmt));
        return false;
    }

    QSaveFile out(destPath);
    if (!out.open(QIODevice::WriteOnly) || out.write(bytes) != bytes.size() || !out.commit())
    {
        if (error) *error = QStringLiteral("Could not write file: %1").arg(destPath);
        return false;
    }
    return true;
}

QString PreviewDocument::inspectorSummary(int pageIndex) const
{
    if (m_kind == Kind::None) return QStringLiteral("No document loaded.");
    const QFileInfo fi(m_path);
    const QSize sz = pagePixelSize(pageIndex);
    const QString sizeStr = QStringLiteral("%1 KB").arg(fi.size() / 1024.0, 0, 'f', 1);
    return QStringLiteral(
               "<b>File:</b> %1<br>"
               "<b>Type:</b> %2<br>"
               "<b>Dimensions:</b> %3 × %4<br>"
               "<b>Pages:</b> %5<br>"
               "<b>Rotation:</b> %6°<br>"
               "<b>File Size:</b> %7")
        .arg(fi.fileName().toHtmlEscaped(),
             m_format.toHtmlEscaped())
        .arg(sz.width())
        .arg(sz.height())
        .arg(pageCount())
        .arg(m_rotationDeg)
        .arg(sizeStr);
}
