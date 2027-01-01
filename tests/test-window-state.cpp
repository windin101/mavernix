#include "window-state.hpp"

#include <QCloseEvent>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QtTest/QtTest>
#include <QWidget>

class TestWindowState : public QObject
{
    Q_OBJECT

  private slots:
    void roundTripAndMultiAppPreservation();
    void permissionsAreOwnerOnly();
    void invalidInputsRejected();
    void symlinkAndOversizedRejected();
    void loadedDimensionsClamped();
    void clampWindowSizeBehavior();
    void restoreAndFlushOnClose();
};

void TestWindowState::roundTripAndMultiAppPreservation()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("sub/window-state.json"));

    QVERIFY(MavernixWindowState::saveWindowState(QStringLiteral("mavernix-notes"), 1240, 780, false, path));
    QVERIFY(MavernixWindowState::saveWindowState(QStringLiteral("mavernix-news"), 1360, 860, true, path));

    const auto notes = MavernixWindowState::loadWindowState(QStringLiteral("mavernix-notes"), path);
    QVERIFY(notes.found);
    QCOMPARE(notes.width, 1240);
    QCOMPARE(notes.height, 780);
    QCOMPARE(notes.maximized, false);

    const auto news = MavernixWindowState::loadWindowState(QStringLiteral("mavernix-news"), path);
    QVERIFY(news.found);
    QCOMPARE(news.width, 1360);
    QCOMPARE(news.height, 860);
    QCOMPARE(news.maximized, true);

    const auto missing = MavernixWindowState::loadWindowState(QStringLiteral("mavernix-unknown"), path);
    QVERIFY(!missing.found);
}

void TestWindowState::permissionsAreOwnerOnly()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("window-state.json"));

    QVERIFY(MavernixWindowState::saveWindowState(QStringLiteral("mavernix-finder"), 1024, 700, false, path));
    const QFileDevice::Permissions perms = QFileInfo(path).permissions();
    QVERIFY(perms & QFileDevice::ReadOwner);
    QVERIFY(perms & QFileDevice::WriteOwner);
    QVERIFY(!(perms & QFileDevice::ReadGroup));
    QVERIFY(!(perms & QFileDevice::WriteGroup));
    QVERIFY(!(perms & QFileDevice::ReadOther));
    QVERIFY(!(perms & QFileDevice::WriteOther));
}

void TestWindowState::invalidInputsRejected()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("window-state.json"));

    QVERIFY(!MavernixWindowState::saveWindowState(QString(), 800, 600, false, path));
    QVERIFY(!MavernixWindowState::saveWindowState(QStringLiteral("app"), 0, 600, false, path));
    QVERIFY(!MavernixWindowState::saveWindowState(QStringLiteral("app"), 800, -1, false, path));
    QVERIFY(!QFile::exists(path));
}

void TestWindowState::symlinkAndOversizedRejected()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString realPath = dir.filePath(QStringLiteral("real.json"));
    const QString linkPath = dir.filePath(QStringLiteral("link.json"));
    const QString bigPath = dir.filePath(QStringLiteral("big.json"));

    QVERIFY(MavernixWindowState::saveWindowState(QStringLiteral("app"), 900, 600, false, realPath));
    QVERIFY(QFile::link(realPath, linkPath));
    QVERIFY(!MavernixWindowState::loadWindowState(QStringLiteral("app"), linkPath).found);

    QFile big(bigPath);
    QVERIFY(big.open(QIODevice::WriteOnly));
    big.write("{\"app\":{\"width\":800,\"height\":600,\"pad\":\"");
    big.write(QByteArray(1024 * 1024 + 16, 'x'));
    big.write("\"}}");
    big.close();
    QVERIFY(!MavernixWindowState::loadWindowState(QStringLiteral("app"), bigPath).found);
}

void TestWindowState::loadedDimensionsClamped()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("clamp.json"));
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write("{\"tiny\":{\"width\":50,\"height\":20},\"huge\":{\"width\":99999,\"height\":50000}}");
    f.close();

    const auto tiny = MavernixWindowState::loadWindowState(QStringLiteral("tiny"), path);
    QVERIFY(tiny.found);
    QCOMPARE(tiny.width, 100);
    QCOMPARE(tiny.height, 100);

    const auto huge = MavernixWindowState::loadWindowState(QStringLiteral("huge"), path);
    QVERIFY(huge.found);
    QCOMPARE(huge.width, 16384);
    QCOMPARE(huge.height, 16384);
}

void TestWindowState::clampWindowSizeBehavior()
{
    // Fits cleanly
    QCOMPARE(MavernixWindowState::clampWindowSize(QSize(1100, 720), QSize(800, 500), QSize(1920, 1080)),
             QSize(1100, 720));
    // Larger than screen clamps to available
    QCOMPARE(MavernixWindowState::clampWindowSize(QSize(2400, 1400), QSize(800, 500), QSize(1920, 1040)),
             QSize(1920, 1040));
    // Smaller than minimum grows to minimum
    QCOMPARE(MavernixWindowState::clampWindowSize(QSize(400, 300), QSize(820, 560), QSize(1920, 1080)),
             QSize(820, 560));
    // Screen smaller than minimum does not overflow screen
    QCOMPARE(MavernixWindowState::clampWindowSize(QSize(1000, 800), QSize(820, 560), QSize(640, 480)),
             QSize(640, 480));
    // Non-positive desired dimensions fall back cleanly
    QCOMPARE(MavernixWindowState::clampWindowSize(QSize(0, -10), QSize(300, 200), QSize(1920, 1080)),
             QSize(300, 200));
    QCOMPARE(MavernixWindowState::clampWindowSize(QSize(0, 0), QSize(0, 0), QSize(1920, 1080)),
             QSize(200, 160));
}

void TestWindowState::restoreAndFlushOnClose()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("window-state.json"));

    {
        QWidget w;
        w.setMinimumSize(400, 300);
        MavernixWindowState::restoreAndAttachWindowState(&w, QStringLiteral("mavernix-test"), QSize(640, 480), path);
        QCOMPARE(w.size(), QSize(640, 480));
        w.resize(780, 540);
        QCloseEvent ce;
        QCoreApplication::sendEvent(&w, &ce);
    }

    const auto saved = MavernixWindowState::loadWindowState(QStringLiteral("mavernix-test"), path);
    QVERIFY(saved.found);
    QCOMPARE(saved.width, 780);
    QCOMPARE(saved.height, 540);
    QCOMPARE(saved.maximized, false);

    QVERIFY(MavernixWindowState::saveWindowState(QStringLiteral("mavernix-test"), 700, 500, true, path));
    {
        QWidget w;
        w.setMinimumSize(400, 300);
        MavernixWindowState::restoreAndAttachWindowState(&w, QStringLiteral("mavernix-test"), QSize(640, 480), path);
        QVERIFY(w.windowState().testFlag(Qt::WindowMaximized));
    }
}

QTEST_MAIN(TestWindowState)
#include "test-window-state.moc"
