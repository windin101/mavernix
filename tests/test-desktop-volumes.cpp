#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include "desktop-volumes.hpp"

class TestDesktopVolumes : public QObject
{
    Q_OBJECT

  private slots:
    void blockDeviceParentNameCases()
    {
        QCOMPARE(blockDeviceParentName(QStringLiteral("/dev/sdb1")), QStringLiteral("sdb"));
        QCOMPARE(blockDeviceParentName(QStringLiteral("/dev/sdc12")), QStringLiteral("sdc"));
        QCOMPARE(blockDeviceParentName(QStringLiteral("/dev/nvme1n1p1")), QStringLiteral("nvme1n1"));
        QCOMPARE(blockDeviceParentName(QStringLiteral("/dev/mmcblk0p2")), QStringLiteral("mmcblk0"));
        QCOMPARE(blockDeviceParentName(QStringLiteral("/dev/sr0")), QStringLiteral("sr0"));
        QCOMPARE(blockDeviceParentName(QStringLiteral("/dev/loop4p1")), QStringLiteral("loop4"));
        QCOMPARE(blockDeviceParentName(QStringLiteral("sda1")), QStringLiteral("sda"));
    }

    void parseClassifiesSortsAndFiltersMounts()
    {
        const QString mounts = QStringLiteral(
            "proc /proc proc rw,nosuid,nodev,noexec 0 0\n"
            "sys /sys sysfs rw,nosuid,nodev,noexec 0 0\n"
            "tmpfs /run tmpfs rw,nosuid,nodev 0 0\n"
            "overlay /var/lib/docker/overlay2/abc overlay rw 0 0\n"
            "/dev/loop4 /var/lib/snapd/snap/bare/5 squashfs ro,nodev 0 0\n"
            "/dev/nvme0n1p2 / btrfs rw,subvol=/@ 0 0\n"
            "/dev/nvme0n1p2 /home btrfs rw,subvol=/@home 0 0\n"
            "systemd-1 /mnt/storage autofs rw 0 0\n"
            "systemd-1 /mnt/idle autofs rw 0 0\n"
            "/dev/nvme1n1p1 /mnt/data4tb ext4 rw 0 0\n"
            "/dev/nvme2n1p1 /mnt/nvme1n1p1 ext4 rw 0 0\n"
            "/dev/sdb1 /mnt/ext_ssd ext4 rw 0 0\n"
            "/dev/sdc1 /run/media/leeo/USB\\040DRIVE exfat rw 0 0\n"
            "/dev/sr0 /media/leeo/Ubuntu\\040ISO iso9660 ro 0 0\n"
            "//192.168.0.2/storage /mnt/storage cifs rw,vers=3.1.1 0 0\n"
            "192.168.0.5:/export /mnt/nfs_share nfs4 rw 0 0\n"
            "user@host:/srv /mnt/remote_ssh fuse.sshfs rw 0 0\n"
            "mavernix-gdrive: /home/leeo/Google\\040Drive fuse.rclone rw 0 0\n"
            "mavernix-onedrive: /home/leeo/OneDrive fuse.rclone rw 0 0\n"
            "extra-remote: /home/leeo/Backups fuse.rclone rw 0 0\n"
            "gvfsd-fuse /run/user/1000/gvfs fuse.gvfsd-fuse rw 0 0\n");

        const QMap<QString, QString> labels = {
            {QStringLiteral("/"), QStringLiteral("System HD")},
            {QStringLiteral("/mnt/data4tb"), QStringLiteral("Large Storage HD")},
            {QStringLiteral("/mnt/nvme1n1p1"), QStringLiteral("Personal Storage HD")},
            {QStringLiteral("/mnt/storage"), QStringLiteral("Network Bulk Storage")},
        };

        const QStringList gvfs = {
            QStringLiteral("mtp:host=Apple_Inc._iPod_12345"),
            QStringLiteral("smb-share:server=nas.local,share=media"),
            QStringLiteral("unrelated-entry"),
        };

        const auto removableProbe = [](const QString& dev) { return dev == QLatin1String("/dev/sdb1"); };

        const QVector<DesktopVolumeEntry> got =
            parseDesktopVolumes(mounts, QStringLiteral("/home/leeo"), labels, gvfs,
                                QStringLiteral("/run/user/1000/gvfs"), removableProbe);

        // Expected order:
        // 0: / ("System HD", hard_disk)
        // 1: /mnt/data4tb ("Large Storage HD", hard_disk)
        // 2: /mnt/nvme1n1p1 ("Personal Storage HD", hard_disk)
        // 3: /mnt/ext_ssd ("ext_ssd", external_disk)
        // 4: /run/media/leeo/USB DRIVE ("USB DRIVE", external_disk)
        // 5: /run/user/1000/gvfs/mtp:... (optical_disk)
        // 6: /media/leeo/Ubuntu ISO ("Ubuntu ISO", optical_disk)
        // 7: /home/leeo/Backups ("Backups", connected_server)
        // 8: /run/user/1000/gvfs/smb-share:... ("media", connected_server)
        // 9: /mnt/storage ("Network Bulk Storage", connected_server)
        // 10: /mnt/nfs_share ("nfs_share", connected_server)
        // 11: /mnt/remote_ssh ("remote_ssh", connected_server)
        QCOMPARE(got.size(), 12);

        QCOMPARE(got[0].path, QStringLiteral("/"));
        QCOMPARE(got[0].name, QStringLiteral("System HD"));
        QCOMPARE(got[0].volumeKind, QStringLiteral("hard_disk"));
        QCOMPARE(got[0].icon, QStringLiteral("drive-harddisk-root"));
        QCOMPARE(got[0].ejectable, false);

        QCOMPARE(got[1].path, QStringLiteral("/mnt/data4tb"));
        QCOMPARE(got[1].name, QStringLiteral("Large Storage HD"));
        QCOMPARE(got[1].volumeKind, QStringLiteral("hard_disk"));
        QCOMPARE(got[1].ejectable, false);

        QCOMPARE(got[2].path, QStringLiteral("/mnt/nvme1n1p1"));
        QCOMPARE(got[2].name, QStringLiteral("Personal Storage HD"));
        QCOMPARE(got[2].volumeKind, QStringLiteral("hard_disk"));

        QCOMPARE(got[3].path, QStringLiteral("/mnt/ext_ssd"));
        QCOMPARE(got[3].volumeKind, QStringLiteral("external_disk"));
        QCOMPARE(got[3].icon, QStringLiteral("drive-removable-media"));
        QCOMPARE(got[3].ejectable, true);

        QCOMPARE(got[4].path, QStringLiteral("/run/media/leeo/USB DRIVE"));
        QCOMPARE(got[4].name, QStringLiteral("USB DRIVE"));
        QCOMPARE(got[4].volumeKind, QStringLiteral("external_disk"));
        QCOMPARE(got[4].ejectable, true);

        QCOMPARE(got[5].path, QStringLiteral("/run/user/1000/gvfs/mtp:host=Apple_Inc._iPod_12345"));
        QCOMPARE(got[5].volumeKind, QStringLiteral("optical_disk"));
        QCOMPARE(got[5].icon, QStringLiteral("multimedia-player"));
        QCOMPARE(got[5].ejectable, true);

        QCOMPARE(got[6].path, QStringLiteral("/media/leeo/Ubuntu ISO"));
        QCOMPARE(got[6].name, QStringLiteral("Ubuntu ISO"));
        QCOMPARE(got[6].volumeKind, QStringLiteral("optical_disk"));
        QCOMPARE(got[6].icon, QStringLiteral("media-optical"));
        QCOMPARE(got[6].ejectable, true);

        QCOMPARE(got[7].path, QStringLiteral("/home/leeo/Backups"));
        QCOMPARE(got[7].volumeKind, QStringLiteral("connected_server"));
        QCOMPARE(got[7].ejectable, true);

        QCOMPARE(got[8].path, QStringLiteral("/run/user/1000/gvfs/smb-share:server=nas.local,share=media"));
        QCOMPARE(got[8].name, QStringLiteral("media"));
        QCOMPARE(got[8].volumeKind, QStringLiteral("connected_server"));
        QCOMPARE(got[8].ejectable, true);

        QCOMPARE(got[9].path, QStringLiteral("/mnt/storage"));
        QCOMPARE(got[9].name, QStringLiteral("Network Bulk Storage"));
        QCOMPARE(got[9].volumeKind, QStringLiteral("connected_server"));
        QCOMPARE(got[9].ejectable, true);

        QCOMPARE(got[10].path, QStringLiteral("/mnt/nfs_share"));
        QCOMPARE(got[10].volumeKind, QStringLiteral("connected_server"));

        QCOMPARE(got[11].path, QStringLiteral("/mnt/remote_ssh"));
        QCOMPARE(got[11].volumeKind, QStringLiteral("connected_server"));
    }

    void defaultRootLabelAndCustomLabelsLoader()
    {
        const QVector<DesktopVolumeEntry> defaults =
            parseDesktopVolumes(QString(), QStringLiteral("/home/leeo"), {});
        QCOMPARE(defaults.size(), 1);
        QCOMPARE(defaults[0].path, QStringLiteral("/"));
        QCOMPARE(defaults[0].name, QStringLiteral("Macintosh HD"));

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString jsonPath = dir.filePath(QStringLiteral("finder.json"));
        QFile f(jsonPath);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(R"({"custom_labels":{"/":"My Disk","/mnt/a/":"Alpha","bad":""}})");
        f.close();

        const QMap<QString, QString> loaded = loadFinderCustomLabels(jsonPath);
        QCOMPARE(loaded.value(QStringLiteral("/")), QStringLiteral("My Disk"));
        QCOMPARE(loaded.value(QStringLiteral("/mnt/a")), QStringLiteral("Alpha"));
        QVERIFY(!loaded.contains(QStringLiteral("bad")));
    }
};

QTEST_MAIN(TestDesktopVolumes)
#include "test-desktop-volumes.moc"
