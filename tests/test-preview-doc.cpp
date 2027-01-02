#include "preview-doc.hpp"

#include <QImage>
#include <QTemporaryDir>
#include <QtTest>

class TestPreviewDoc : public QObject
{
    Q_OBJECT

  private slots:
    void loadRotateResizeAndExport()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        const QString srcPath = dir.filePath(QStringLiteral("sample.png"));
        QImage src(40, 20, QImage::Format_ARGB32);
        src.fill(QColor(0x10, 0x80, 0xf0));
        QVERIFY(src.save(srcPath, "PNG"));

        PreviewDocument doc;
        QString err;
        QVERIFY(doc.load(srcPath, &err));
        QCOMPARE(doc.kind(), PreviewDocument::Kind::Image);
        QCOMPARE(doc.pageCount(), 1);
        QCOMPARE(doc.pagePixelSize(0), QSize(40, 20));

        doc.rotateRight();
        QCOMPARE(doc.rotationDegrees(), 90);
        QCOMPARE(doc.pagePixelSize(0), QSize(20, 40));

        const QImage rotated = doc.renderPage(0, 1.0);
        QCOMPARE(rotated.size(), QSize(20, 40));

        const QString jpgPath = dir.filePath(QStringLiteral("out.jpg"));
        QVERIFY(doc.exportImage(jpgPath, QStringLiteral("JPEG"), 90, &err));
        QImage reloaded(jpgPath);
        QVERIFY(!reloaded.isNull());
        QCOMPARE(reloaded.size(), QSize(20, 40));

        doc.rotateLeft();
        QVERIFY(doc.resizeImage(QSize(16, 12)));
        QCOMPARE(doc.pagePixelSize(0), QSize(16, 12));
        QVERIFY(doc.inspectorSummary(0).contains(QStringLiteral("sample.png")));
    }
};

QTEST_MAIN(TestPreviewDoc)
#include "test-preview-doc.moc"
