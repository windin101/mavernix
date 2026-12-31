#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include "notes-store.hpp"

class TestNotesStore : public QObject
{
    Q_OBJECT

  private slots:
    void mountPointDetection()
    {
        const QByteArray mounts =
            "mavernix-gdrive: /home/leeo/Google\\040Drive fuse.rclone rw,nosuid,nodev 0 0\n"
            "/dev/nvme0n1p2 / ext4 rw,relatime 0 0\n";
        QVERIFY(NotesStoreUtil::isMountPointActive(QStringLiteral("/home/leeo/Google Drive"), mounts));
        QVERIFY(!NotesStoreUtil::isMountPointActive(QStringLiteral("/home/leeo/Other Drive"), mounts));
    }

    void extractTitleSnippetSanitizeAndSlug()
    {
        const auto parsed =
            NotesStoreUtil::extractTitleAndSnippet(QStringLiteral("\n\n# Grocery List\n\nBuy milk and coffee\nBread"));
        QCOMPARE(parsed.first, QStringLiteral("Grocery List"));
        QCOMPARE(parsed.second, QStringLiteral("Buy milk and coffee"));

        const auto emptyParsed = NotesStoreUtil::extractTitleAndSnippet(QStringLiteral("   \n\n  "));
        QCOMPARE(emptyParsed.first, QStringLiteral("New Note"));
        QCOMPARE(emptyParsed.second, QString());

        QCOMPARE(NotesStoreUtil::sanitizeFolderName(QStringLiteral("  Work Notes  ")), QStringLiteral("Work Notes"));
        QVERIFY(NotesStoreUtil::sanitizeFolderName(QStringLiteral(".Trash")).isEmpty());
        QVERIFY(NotesStoreUtil::sanitizeFolderName(QStringLiteral("../escape")).isEmpty());
        QVERIFY(NotesStoreUtil::sanitizeFolderName(QStringLiteral("a/b")).isEmpty());
        QVERIFY(NotesStoreUtil::sanitizeFolderName(QStringLiteral("a\\b")).isEmpty());
        QVERIFY(NotesStoreUtil::sanitizeFolderName(QStringLiteral("   ")).isEmpty());

        QCOMPARE(NotesStoreUtil::slugifyTitle(QStringLiteral("Hello, World! 2026")), QStringLiteral("hello-world-2026"));
        QCOMPARE(NotesStoreUtil::slugifyTitle(QStringLiteral("!!!")), QStringLiteral("note"));
    }

    void filterAndSortOrdering()
    {
        NotesStoreUtil::NoteEntry a{QStringLiteral("a.md"), QString(), QStringLiteral("Old pinned"), QString(),
                                    QStringLiteral("alpha"), 100, true, false};
        NotesStoreUtil::NoteEntry b{QStringLiteral("b.md"), QStringLiteral("Work"), QStringLiteral("Newest"),
                                    QString(), QStringLiteral("beta"), 500, false, false};
        NotesStoreUtil::NoteEntry c{QStringLiteral("c.md"), QStringLiteral("Work"), QStringLiteral("Middle"),
                                    QString(), QStringLiteral("gamma"), 300, false, false};
        NotesStoreUtil::NoteEntry t{QStringLiteral(".Trash/d.md"), QString(), QStringLiteral("Deleted"), QString(),
                                    QStringLiteral("alpha"), 900, false, true};
        const QList<NotesStoreUtil::NoteEntry> all = {b, c, a, t};

        const auto sorted = NotesStoreUtil::filterAndSortNotes(all, QStringLiteral("__ALL__"), QString(), false);
        QCOMPARE(sorted.size(), 3);
        QCOMPARE(sorted[0].relPath, QStringLiteral("a.md"));
        QCOMPARE(sorted[1].relPath, QStringLiteral("b.md"));
        QCOMPARE(sorted[2].relPath, QStringLiteral("c.md"));

        const auto workOnly = NotesStoreUtil::filterAndSortNotes(all, QStringLiteral("Work"), QString(), false);
        QCOMPARE(workOnly.size(), 2);

        const auto rootOnly = NotesStoreUtil::filterAndSortNotes(all, QString(), QString(), false);
        QCOMPARE(rootOnly.size(), 1);
        QCOMPARE(rootOnly[0].relPath, QStringLiteral("a.md"));

        const auto trashOnly = NotesStoreUtil::filterAndSortNotes(all, QStringLiteral("__TRASH__"), QString(), true);
        QCOMPARE(trashOnly.size(), 1);
        QCOMPARE(trashOnly[0].relPath, QStringLiteral(".Trash/d.md"));

        const auto searchHit = NotesStoreUtil::filterAndSortNotes(all, QStringLiteral("__ALL__"), QStringLiteral("gamma"), false);
        QCOMPARE(searchHit.size(), 1);
        QCOMPARE(searchHit[0].relPath, QStringLiteral("c.md"));
    }

    void filesystemLifecycle()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        NotesStore store(dir.path());
        QVERIFY(store.notes().isEmpty());

        const QString rel = store.createNote(QString(), QStringLiteral("# Initial\nBody text"));
        QVERIFY(!rel.isEmpty());
        QCOMPARE(store.notes().size(), 1);
        QCOMPARE(store.notes()[0].title, QStringLiteral("Initial"));

        QVERIFY(store.saveNote(rel, QStringLiteral("# Updated\nNew body")));
        QCOMPARE(store.notes()[0].title, QStringLiteral("Updated"));

        QVERIFY(store.setPinned(rel, true));
        QVERIFY(store.notes()[0].pinned);

        QVERIFY(store.createFolder(QStringLiteral("Projects")));
        QCOMPARE(store.folders(), QStringList{QStringLiteral("Projects")});

        const QString moved = store.moveNoteToFolder(rel, QStringLiteral("Projects"));
        QVERIFY(moved.startsWith(QStringLiteral("Projects/")));

        // Reload verifies persistence of note and pinned state.
        store.reload();
        QCOMPARE(store.notes().size(), 1);
        QCOMPARE(store.notes()[0].relPath, moved);
        QCOMPARE(store.notes()[0].pinned, true);
        QCOMPARE(store.notes()[0].title, QStringLiteral("Updated"));

        QVERIFY(store.moveToTrash(moved));
        QCOMPARE(store.notes().size(), 1);
        QCOMPARE(store.notes()[0].trashed, true);
        QCOMPARE(store.notes()[0].pinned, false);

        const QString restored = store.restoreFromTrash(store.notes()[0].relPath);
        QVERIFY(!restored.isEmpty());
        QCOMPARE(store.notes()[0].trashed, false);

        QVERIFY(store.moveToTrash(restored));
        QVERIFY(store.deletePermanently(store.notes()[0].relPath));
        QVERIFY(store.notes().isEmpty());

        // Symlinks inside the notes folder must be skipped.
        const QString target = dir.filePath(QStringLiteral("outside.txt"));
        QFile tf(target);
        QVERIFY(tf.open(QIODevice::WriteOnly));
        tf.write("# Secret\nshould not appear");
        tf.close();
        QVERIFY(QFile::link(target, dir.filePath(QStringLiteral("linked.md"))));
        store.reload();
        QVERIFY(store.notes().isEmpty());

        // Symlinked subdirectory must be skipped and notes must be mode 0600.
        QTemporaryDir outsideDir;
        QVERIFY(outsideDir.isValid());
        {
            QFile of(outsideDir.filePath(QStringLiteral("outside-note.md")));
            QVERIFY(of.open(QIODevice::WriteOnly));
            of.write("# Outside\nsecret");
        }
        QVERIFY(QFile::link(outsideDir.path(), dir.filePath(QStringLiteral("symdir"))));
        store.reload();
        QVERIFY(store.notes().isEmpty());

        const QString created = store.createNote(QString(), QStringLiteral("# Private\nbody"));
        QVERIFY(!created.isEmpty());
        const QFileDevice::Permissions perms = QFileInfo(dir.filePath(created)).permissions();
        QVERIFY(!(perms & QFileDevice::ReadGroup));
        QVERIFY(!(perms & QFileDevice::ReadOther));
    }
};

QTEST_MAIN(TestNotesStore)
#include "test-notes-store.moc"
