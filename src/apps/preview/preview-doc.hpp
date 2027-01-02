#pragma once

#include <QImage>
#include <QPdfDocument>
#include <QSize>
#include <QString>
#include <memory>

class PreviewDocument
{
  public:
    enum class Kind
    {
        None,
        Image,
        Pdf,
    };

    PreviewDocument() = default;

    bool load(const QString& path, QString* error = nullptr);
    void clear();

    Kind kind() const { return m_kind; }
    QString filePath() const { return m_path; }
    QString formatName() const { return m_format; }
    int pageCount() const;
    QSize pagePixelSize(int pageIndex) const;
    int rotationDegrees() const { return m_rotationDeg; }

    void rotateLeft();
    void rotateRight();
    void flipHorizontal();
    void flipVertical();
    bool resizeImage(const QSize& targetSize);

    QImage renderPage(int pageIndex, double scale = 1.0) const;
    bool exportImage(const QString& destPath, const QString& format, int quality = 92, QString* error = nullptr) const;
    QString inspectorSummary(int pageIndex) const;

  private:
    QImage applyTransforms(const QImage& src) const;

    Kind m_kind = Kind::None;
    QString m_path;
    QString m_format;
    QImage m_image;
    std::unique_ptr<QPdfDocument> m_pdf;
    int m_rotationDeg = 0;
    bool m_flipH = false;
    bool m_flipV = false;
};
