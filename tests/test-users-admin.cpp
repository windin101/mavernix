#include <crypt.h>
#include <string.h>

#include <QTemporaryDir>
#include <QtTest>

#include "users-admin.hpp"

class TestUsersAdmin : public QObject
{
    Q_OBJECT

  private slots:
    void validatesUsernames()
    {
        QVERIFY(UsersAdmin::isValidUsername(QStringLiteral("leeo")));
        QVERIFY(UsersAdmin::isValidUsername(QStringLiteral("alice_1-b")));
        QVERIFY(!UsersAdmin::isValidUsername(QString()));
        QVERIFY(!UsersAdmin::isValidUsername(QStringLiteral("root")));
        QVERIFY(!UsersAdmin::isValidUsername(QStringLiteral("Alice")));
        QVERIFY(!UsersAdmin::isValidUsername(QStringLiteral("1user")));
        QVERIFY(!UsersAdmin::isValidUsername(QStringLiteral("bad;user")));
        QVERIFY(!UsersAdmin::isValidUsername(QString(33, QLatin1Char('a'))));
    }

    void validatesFullNames()
    {
        QVERIFY(UsersAdmin::isValidFullName(QStringLiteral("Lee Osborne")));
        QVERIFY(UsersAdmin::isValidFullName(QString()));
        QVERIFY(!UsersAdmin::isValidFullName(QStringLiteral("Bad:Name")));
        QVERIFY(!UsersAdmin::isValidFullName(QStringLiteral("Bad,Name")));
        QVERIFY(!UsersAdmin::isValidFullName(QStringLiteral("Bad\nName")));
        QVERIFY(!UsersAdmin::isValidFullName(QString(129, QLatin1Char('x'))));
    }

    void hashesPasswordSha512AndVerifies()
    {
        QString err;
        const QString h = UsersAdmin::hashPasswordSha512(QStringLiteral("hunter2-test"), &err);
        QVERIFY2(err.isEmpty(), qPrintable(err));
        QVERIFY(h.startsWith(QStringLiteral("$6$rounds=100000$")));

        struct crypt_data cdata;
        memset(&cdata, 0, sizeof(cdata));
        const QByteArray hBytes = h.toLatin1();
        const char* checkOk = crypt_r("hunter2-test", hBytes.constData(), &cdata);
        QVERIFY(checkOk != nullptr);
        QCOMPARE(QString::fromLatin1(checkOk), h);

        memset(&cdata, 0, sizeof(cdata));
        const char* checkBad = crypt_r("wrong", hBytes.constData(), &cdata);
        QVERIFY(checkBad != nullptr);
        QVERIFY(QString::fromLatin1(checkBad) != h);

        const QString preferred = UsersAdmin::hashPassword(QStringLiteral("hunter2-test"), &err);
        QVERIFY2(err.isEmpty(), qPrintable(err));
        QVERIFY(preferred.startsWith(QStringLiteral("$y$")) || preferred.startsWith(QStringLiteral("$6$rounds=100000$")));
        memset(&cdata, 0, sizeof(cdata));
        const QByteArray pBytes = preferred.toLatin1();
        QCOMPARE(QString::fromLatin1(crypt_r("hunter2-test", pBytes.constData(), &cdata)), preferred);
    }

    void guardsLastAdminAndCurrentUser()
    {
        UsersAdmin::UserAccount a;
        a.username = QStringLiteral("alice");
        a.isAdmin = true;
        a.isCurrent = true;

        UsersAdmin::UserAccount b;
        b.username = QStringLiteral("bob");
        b.isAdmin = false;
        b.isCurrent = false;

        QString reason;
        QVERIFY(!UsersAdmin::canDemoteOrDeleteAccount({a, b}, QStringLiteral("alice"), true, &reason));
        QVERIFY(!reason.isEmpty());
        QVERIFY(!UsersAdmin::canDemoteOrDeleteAccount({a, b}, QStringLiteral("alice"), false, &reason));
        QVERIFY(UsersAdmin::canDemoteOrDeleteAccount({a, b}, QStringLiteral("bob"), true, &reason));

        b.isAdmin = true;
        QVERIFY(UsersAdmin::canDemoteOrDeleteAccount({a, b}, QStringLiteral("alice"), false, &reason));
        QVERIFY(!UsersAdmin::canDemoteOrDeleteAccount({a, b}, QStringLiteral("alice"), true, &reason));
    }

    void parsesHowdyConfigAndModels()
    {
        const QString ini = QStringLiteral(
            "[core]\n"
            "disabled = false\n"
            "detection_notice = true\n"
            "abort_if_ssh = true\n"
            "abort_if_lid_closed = false\n"
            "[video]\n"
            "device_path = /dev/video2\n"
            "certainty = 3.5\n"
            "timeout = 4\n"
            "dark_threshold = 60\n");
        const auto cfg = HowdyAdmin::parseHowdyConfigIni(ini);
        QVERIFY(cfg.readable);
        QVERIFY(!cfg.disabled);
        QVERIFY(cfg.detectionNotice);
        QVERIFY(cfg.abortIfSsh);
        QVERIFY(!cfg.abortIfLidClosed);
        QCOMPARE(cfg.devicePath, QStringLiteral("/dev/video2"));
        QCOMPARE(cfg.timeout, 4);
        QCOMPARE(cfg.darkThreshold, 60);
        QVERIFY(qAbs(cfg.certainty - 3.5) < 0.001);

        const QByteArray json = QByteArrayLiteral(
            "[{\"id\":0,\"label\":\"leeo\",\"time\":1781415846},"
            " {\"id\":1,\"label\":\"glasses\",\"time\":1781429999}]");
        const auto models = HowdyAdmin::parseHowdyModelsJson(json);
        QCOMPARE(models.size(), 2);
        QCOMPARE(models[0].id, 0);
        QCOMPARE(models[0].label, QStringLiteral("leeo"));
        QCOMPARE(models[1].id, 1);
        QCOMPARE(models[1].label, QStringLiteral("glasses"));
    }

    void sanitizesHowdyLabelAndKeys()
    {
        QCOMPARE(HowdyAdmin::sanitizeHowdyLabel(QStringLiteral("My,Face\nLabel")), QStringLiteral("MyFaceLabel"));
        QCOMPARE(HowdyAdmin::sanitizeHowdyLabel(QStringLiteral("-Uroot")), QStringLiteral("Uroot"));
        QCOMPARE(HowdyAdmin::sanitizeHowdyLabel(QStringLiteral("--dark")), QStringLiteral("dark"));
        QCOMPARE(HowdyAdmin::sanitizeHowdyLabel(QStringLiteral("---")), QString());
        QCOMPARE(HowdyAdmin::sanitizeHowdyLabel(QStringLiteral("<script>")), QStringLiteral("script"));
        QCOMPARE(HowdyAdmin::sanitizeHowdyLabel(QString(40, QLatin1Char('z'))).size(), 24);
        QVERIFY(HowdyAdmin::isAllowedHowdySettingKey(QStringLiteral("device_path")));
        QVERIFY(HowdyAdmin::isAllowedHowdySettingKey(QStringLiteral("certainty")));
        QVERIFY(!HowdyAdmin::isAllowedHowdySettingKey(QStringLiteral("arbitrary_key")));
        QVERIFY(HowdyAdmin::isValidVideoDevicePath(QStringLiteral("/dev/video0")));
        QVERIFY(HowdyAdmin::isValidVideoDevicePath(QStringLiteral("/dev/video12")));
        QVERIFY(!HowdyAdmin::isValidVideoDevicePath(QStringLiteral("-Uroot")));
        QVERIFY(!HowdyAdmin::isValidVideoDevicePath(QStringLiteral("/dev/sda")));
        QVERIFY(!HowdyAdmin::isValidVideoDevicePath(QStringLiteral("/dev/video0/../etc")));
    }

    void loadsAvailableShellsFromFile()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString p = tmp.path() + QStringLiteral("/shells");
        QFile f(p);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
        f.write("# comment\n/bin/bash\n\n/usr/bin/zsh\n/bin/bash\n");
        f.close();
        const auto shells = UsersAdmin::loadAvailableShells(p);
        QCOMPARE(shells, (QStringList{QStringLiteral("/bin/bash"), QStringLiteral("/usr/bin/zsh")}));
    }
};

QTEST_MAIN(TestUsersAdmin)
#include "test-users-admin.moc"
