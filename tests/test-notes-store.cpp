#include <QFile>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPrinter>
#include <QTemporaryDir>
#include <QTest>
#include <QTextDocument>
#include <QTimeZone>

#include <archive.h>
#include <archive_entry.h>

#include "notes-attachments.hpp"
#include "notes-crypto.hpp"
#include "notes-format.hpp"
#include "notes-keep-import.hpp"
#include "notes-math.hpp"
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
        auto mkEntry = [](const QString& rel, const QString& folder, const QString& title,
                          const QString& content, qint64 mod, bool pinned, bool trashed) {
            NotesStoreUtil::NoteEntry e;
            e.relPath = rel;
            e.folder = folder;
            e.title = title;
            e.content = content;
            e.modifiedEpoch = mod;
            e.pinned = pinned;
            e.trashed = trashed;
            return e;
        };
        const NotesStoreUtil::NoteEntry a = mkEntry(QStringLiteral("a.md"), QString(), QStringLiteral("Old pinned"),
                                                    QStringLiteral("alpha"), 100, true, false);
        const NotesStoreUtil::NoteEntry b = mkEntry(QStringLiteral("b.md"), QStringLiteral("Work"),
                                                    QStringLiteral("Newest"), QStringLiteral("beta"), 500, false, false);
        const NotesStoreUtil::NoteEntry c = mkEntry(QStringLiteral("c.md"), QStringLiteral("Work"),
                                                    QStringLiteral("Middle"), QStringLiteral("gamma"), 300, false, false);
        const NotesStoreUtil::NoteEntry t = mkEntry(QStringLiteral(".Trash/d.md"), QString(), QStringLiteral("Deleted"),
                                                    QStringLiteral("alpha"), 900, false, true);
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

    void nestedFoldersRenameAndDelete()
    {
        QCOMPARE(NotesStoreUtil::sanitizeFolderPath(QStringLiteral("Work/Q1/Sub")), QStringLiteral("Work/Q1/Sub"));
        QCOMPARE(NotesStoreUtil::sanitizeFolderPath(QStringLiteral("a/b/c/d")), QStringLiteral("a/b/c/d"));
        QVERIFY(NotesStoreUtil::sanitizeFolderPath(QStringLiteral("a/b/c/d/e")).isEmpty());
        QVERIFY(NotesStoreUtil::sanitizeFolderPath(QStringLiteral("/abs")).isEmpty());
        QVERIFY(NotesStoreUtil::sanitizeFolderPath(QStringLiteral("a/.hidden")).isEmpty());
        QVERIFY(NotesStoreUtil::sanitizeFolderPath(QStringLiteral("a/../b")).isEmpty());
        QVERIFY(NotesStoreUtil::sanitizeFolderPath(QStringLiteral("a/")).isEmpty());

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        NotesStore store(dir.path());

        QVERIFY(store.createFolderPath(QStringLiteral("Work/Q1/Sub")));
        QVERIFY(store.folders().contains(QStringLiteral("Work")));
        QVERIFY(store.folders().contains(QStringLiteral("Work/Q1")));
        QVERIFY(store.folders().contains(QStringLiteral("Work/Q1/Sub")));

        const QString rel = store.createNote(QStringLiteral("Work/Q1/Sub"), QStringLiteral("# Nested\nHello"));
        QVERIFY(rel.startsWith(QStringLiteral("Work/Q1/Sub/")));
        QVERIFY(store.setPinned(rel, true));

        // Renaming into a descendant must fail.
        QVERIFY(!store.renameFolder(QStringLiteral("Work/Q1"), QStringLiteral("Work/Q1/Inside")));

        QVERIFY(store.renameFolder(QStringLiteral("Work/Q1"), QStringLiteral("Work/Q2")));
        const QString expectedRel = QStringLiteral("Work/Q2/Sub/") + QFileInfo(rel).fileName();
        bool foundMoved = false;
        for (const auto& n : store.notes())
        {
            if (n.relPath == expectedRel)
            {
                foundMoved = true;
                QVERIFY(n.pinned);
                QCOMPARE(n.folder, QStringLiteral("Work/Q2/Sub"));
            }
        }
        QVERIFY(foundMoved);

        QVERIFY(store.deleteFolder(QStringLiteral("Work")));
        QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral("Work"))));
        QCOMPARE(store.notes().size(), 1);
        QVERIFY(store.notes()[0].trashed);
        QCOMPARE(store.notes()[0].originalFolder, QStringLiteral("Work/Q2/Sub"));
    }

    void tagsExtractionAndSmartFolders()
    {
        const QString sample = QStringLiteral(
            "# HeadingShouldBeSkipped\n"
            "Regular line with #work and #Project-Alpha plus #WORK duplicate.\n"
            "See https://example.com/page#notATag and `#inlineCodeTag`.\n"
            "```\n"
            "#fencedCodeTag\n"
            "```\n"
            "~~~\n"
            "#tildeCodeTag\n"
            "~~~\n"
            "#StartOfLineTag after code fence\n"
            "- [ ] buy milk\n"
            "![pic](.attachments/abc/img.png)\n");

        const QStringList tags = NotesStoreUtil::extractTags(sample);
        QCOMPARE(tags, (QStringList{QStringLiteral("work"), QStringLiteral("Project-Alpha"),
                                    QStringLiteral("StartOfLineTag")}));
        QVERIFY(NotesStoreUtil::contentHasChecklist(sample));
        QVERIFY(NotesStoreUtil::contentHasAttachments(sample));
        QCOMPARE(NotesStoreUtil::extractFirstImageRelPath(sample), QStringLiteral(".attachments/abc/img.png"));
        QVERIFY(NotesStoreUtil::extractFirstImageRelPath(QStringLiteral("![x](../evil.png)")).isEmpty());

        const qint64 now = 1798750000;
        NotesStoreUtil::NoteEntry note;
        note.relPath = QStringLiteral("a.md");
        note.title = QStringLiteral("Sprint Plan");
        note.content = sample;
        note.modifiedEpoch = now - 2 * 86400;
        note.pinned = true;
        note.tags = tags;
        note.hasChecklist = true;
        note.hasAttachments = true;

        NotesStoreUtil::SmartFolder sfAll;
        sfAll.id = QStringLiteral("sf1");
        sfAll.name = QStringLiteral("Active Work");
        sfAll.matchAll = true;
        sfAll.requiredTags = {QStringLiteral("work")};
        sfAll.textContains = QStringLiteral("sprint");
        sfAll.checklistFilter = 1;
        sfAll.attachmentFilter = 1;
        sfAll.pinnedFilter = 1;
        sfAll.modifiedWithinDays = 7;
        QVERIFY(NotesStoreUtil::noteMatchesSmartFolder(note, sfAll, now));

        sfAll.modifiedWithinDays = 1;
        QVERIFY(!NotesStoreUtil::noteMatchesSmartFolder(note, sfAll, now));

        // OR mode succeeds when another rule matches.
        sfAll.matchAll = false;
        QVERIFY(NotesStoreUtil::noteMatchesSmartFolder(note, sfAll, now));

        // Trashed notes never match Smart Folders.
        note.trashed = true;
        QVERIFY(!NotesStoreUtil::noteMatchesSmartFolder(note, sfAll, now));
    }

    void trashRetentionAndRestoreToOriginalFolder()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        NotesStore store(dir.path());

        QVERIFY(store.createFolderPath(QStringLiteral("Archive/2026")));
        const QString rel = store.createNote(QStringLiteral("Archive/2026"), QStringLiteral("# Kept\nBody"));
        QVERIFY(store.moveToTrash(rel));
        QCOMPARE(store.notes().size(), 1);
        QVERIFY(store.notes()[0].trashed);
        QVERIFY(store.notes()[0].trashedEpoch > 0);
        QCOMPARE(store.notes()[0].originalFolder, QStringLiteral("Archive/2026"));

        const QString trashRel = store.notes()[0].relPath;
        const QString restored = store.restoreFromTrash(trashRel);
        QVERIFY(restored.startsWith(QStringLiteral("Archive/2026/")));
        QVERIFY(!store.notes()[0].trashed);

        // Move back to trash and test purgeExpiredTrash using future nowEpoch.
        QVERIFY(store.moveToTrash(restored));
        const qint64 now = store.notes()[0].trashedEpoch;
        QCOMPARE(store.purgeExpiredTrash(30, now + 10 * 86400), 0);
        QCOMPARE(store.notes().size(), 1);
        QCOMPARE(store.purgeExpiredTrash(30, now + 31 * 86400), 1);
        QVERIFY(store.notes().isEmpty());

        // Test emptyTrash().
        const QString r2 = store.createNote(QString(), QStringLiteral("# Temp 1"));
        const QString r3 = store.createNote(QString(), QStringLiteral("# Temp 2"));
        QVERIFY(store.moveToTrash(r2));
        QVERIFY(store.moveToTrash(r3));
        QCOMPARE(store.emptyTrash(), 2);
        QVERIFY(store.notes().isEmpty());
    }

    void sortModesAndDateGroups()
    {
        const qint64 base = QDateTime(QDate(2027, 1, 15), QTime(12, 0), QTimeZone::utc()).toSecsSinceEpoch();

        NotesStoreUtil::NoteEntry a;
        a.relPath = QStringLiteral("a.md");
        a.title = QStringLiteral("Bravo");
        a.modifiedEpoch = base - 100;
        a.createdEpoch = base - 5000;
        a.pinned = false;

        NotesStoreUtil::NoteEntry b;
        b.relPath = QStringLiteral("b.md");
        b.title = QStringLiteral("Alpha");
        b.modifiedEpoch = base - 200;
        b.createdEpoch = base - 1000;
        b.pinned = false;

        NotesStoreUtil::NoteEntry c;
        c.relPath = QStringLiteral("c.md");
        c.title = QStringLiteral("Zulu");
        c.modifiedEpoch = base - 9999;
        c.createdEpoch = base - 9999;
        c.pinned = true;

        const QList<NotesStoreUtil::NoteEntry> all = {a, b, c};

        const auto byEditedDesc = NotesStoreUtil::filterAndSortNotesEx(
            all, QStringLiteral("__ALL__"), QString(), false, NotesStoreUtil::NoteSortBy::DateEdited, false, {});
        QCOMPARE(byEditedDesc[0].relPath, QStringLiteral("c.md")); // pinned first
        QCOMPARE(byEditedDesc[1].relPath, QStringLiteral("a.md"));
        QCOMPARE(byEditedDesc[2].relPath, QStringLiteral("b.md"));

        const auto byCreatedDesc = NotesStoreUtil::filterAndSortNotesEx(
            all, QStringLiteral("__ALL__"), QString(), false, NotesStoreUtil::NoteSortBy::DateCreated, false, {});
        QCOMPARE(byCreatedDesc[0].relPath, QStringLiteral("c.md"));
        QCOMPARE(byCreatedDesc[1].relPath, QStringLiteral("b.md"));
        QCOMPARE(byCreatedDesc[2].relPath, QStringLiteral("a.md"));

        const auto byTitleAsc = NotesStoreUtil::filterAndSortNotesEx(
            all, QStringLiteral("__ALL__"), QString(), false, NotesStoreUtil::NoteSortBy::Title, true, {});
        QCOMPARE(byTitleAsc[0].relPath, QStringLiteral("c.md"));
        QCOMPARE(byTitleAsc[1].relPath, QStringLiteral("b.md")); // Alpha
        QCOMPARE(byTitleAsc[2].relPath, QStringLiteral("a.md")); // Bravo

        const auto byTitleDesc = NotesStoreUtil::filterAndSortNotesEx(
            all, QStringLiteral("__ALL__"), QString(), false, NotesStoreUtil::NoteSortBy::Title, false, {});
        QCOMPARE(byTitleDesc[0].relPath, QStringLiteral("c.md"));
        QCOMPARE(byTitleDesc[1].relPath, QStringLiteral("a.md")); // Bravo
        QCOMPARE(byTitleDesc[2].relPath, QStringLiteral("b.md")); // Alpha

        const qint64 nowLocal = QDateTime(QDate(2027, 1, 15), QTime(12, 0)).toSecsSinceEpoch();
        QCOMPARE(NotesStoreUtil::dateGroupLabel(nowLocal - 3600, nowLocal), QStringLiteral("Today"));
        QCOMPARE(NotesStoreUtil::dateGroupLabel(nowLocal - 86400, nowLocal), QStringLiteral("Yesterday"));
        QCOMPARE(NotesStoreUtil::dateGroupLabel(nowLocal - 3 * 86400, nowLocal), QStringLiteral("Previous 7 Days"));
        QCOMPARE(NotesStoreUtil::dateGroupLabel(nowLocal - 15 * 86400, nowLocal), QStringLiteral("Previous 30 Days"));
        QCOMPARE(NotesStoreUtil::dateGroupLabel(nowLocal - 90 * 86400, nowLocal),
                 QDate(2027, 1, 15).addDays(-90).toString(QStringLiteral("MMMM yyyy")));
    }

    void prefsRoundTrip()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("prefs.json"));

        NotesStoreUtil::NotesPrefs p;
        p.sortBy = NotesStoreUtil::NoteSortBy::Title;
        p.sortAscending = true;
        p.newNoteStartsWith = QStringLiteral("heading");
        p.defaultAccount = QStringLiteral("local");
        p.resumeLastQuickNote = false;
        p.autoSortCheckedItems = false;
        p.enableOnMyMac = true;
        p.defaultTextSize = 18;
        p.galleryView = true;
        p.sidebarVisible = false;
        p.lastQuickNoteKey = QStringLiteral("local:Quick Notes/test.md");

        NotesStoreUtil::SmartFolder sf;
        sf.id = QStringLiteral("id-1");
        sf.name = QStringLiteral("Checklists");
        sf.matchAll = false;
        sf.requiredTags = {QStringLiteral("todo"), QStringLiteral("home")};
        sf.textContains = QStringLiteral("list");
        sf.checklistFilter = 1;
        sf.attachmentFilter = 2;
        sf.pinnedFilter = 1;
        sf.modifiedWithinDays = 30;
        p.smartFolders.append(sf);
        p.folderSortOverrides.insert(QStringLiteral("cloud:Work"), 4);

        QVERIFY(NotesStoreUtil::saveNotesPrefs(p, path));
        const QFileDevice::Permissions perms = QFileInfo(path).permissions();
        QVERIFY(!(perms & QFileDevice::ReadGroup));
        QVERIFY(!(perms & QFileDevice::ReadOther));

        const NotesStoreUtil::NotesPrefs loaded = NotesStoreUtil::loadNotesPrefs(path);
        QCOMPARE(loaded.sortBy, NotesStoreUtil::NoteSortBy::Title);
        QCOMPARE(loaded.sortAscending, true);
        QCOMPARE(loaded.newNoteStartsWith, QStringLiteral("heading"));
        QCOMPARE(loaded.defaultAccount, QStringLiteral("local"));
        QCOMPARE(loaded.resumeLastQuickNote, false);
        QCOMPARE(loaded.autoSortCheckedItems, false);
        QCOMPARE(loaded.enableOnMyMac, true);
        QCOMPARE(loaded.defaultTextSize, 18);
        QCOMPARE(loaded.galleryView, true);
        QCOMPARE(loaded.sidebarVisible, false);
        QCOMPARE(loaded.lastQuickNoteKey, QStringLiteral("local:Quick Notes/test.md"));
        QCOMPARE(loaded.smartFolders.size(), 1);
        QCOMPARE(loaded.smartFolders[0].name, QStringLiteral("Checklists"));
        QCOMPARE(loaded.smartFolders[0].matchAll, false);
        QCOMPARE(loaded.smartFolders[0].requiredTags, (QStringList{QStringLiteral("todo"), QStringLiteral("home")}));
        QCOMPARE(loaded.smartFolders[0].modifiedWithinDays, 30);
        QCOMPARE(loaded.folderSortOverrides.value(QStringLiteral("cloud:Work")), 4);
    }

    void markdownFormatRoundTrip()
    {
        const QString md = QStringLiteral(
            "# Note Title\n"
            "## Section Heading\n"
            "### Sub Heading\n"
            "Plain **bold** *italic* <u>under</u> ~~strike~~ `code` end\n"
            "Highlights: <mark data-hl=\"purple\">p</mark> <mark data-hl=\"pink\">k</mark> "
            "<mark data-hl=\"orange\">o</mark> <mark data-hl=\"mint\">m</mark> <mark data-hl=\"blue\">b</mark>\n"
            "> A wise quote\n"
            "---\n"
            "```\n"
            "int x = 1;\n"
            "```\n"
            "- bullet one\n"
            "\u2013 dashed one\n"
            "1. first\n"
            "2. second\n"
            "- [ ] unchecked task\n"
            "  - [ ] nested subtask\n"
            "- [x] done task\n"
            "| Item | Qty |\n"
            "| --- | --- |\n"
            "| Apples | 4 |\n"
            "| Pears | 2 |\n"
            "See [Example](https://example.com) and [[Other Note|cloud:other.md]]");

        NotesFormat::FormatTheme theme;
        QTextDocument doc1;
        NotesFormat::loadMarkdownIntoDocument(&doc1, md, theme);
        const QString pass1 = NotesFormat::serializeDocumentToMarkdown(&doc1);

        QTextDocument doc2;
        NotesFormat::loadMarkdownIntoDocument(&doc2, pass1, theme);
        const QString pass2 = NotesFormat::serializeDocumentToMarkdown(&doc2);

        const QStringList gotLines = pass1.split(QLatin1Char('\n'));
        const QStringList expLines = md.split(QLatin1Char('\n'));
        for (int i = 0; i < qMin(gotLines.size(), expLines.size()); ++i)
        {
            QVERIFY2(gotLines[i] == expLines[i],
                     qPrintable(QStringLiteral("Line %1 mismatch:\n  got: %2\n  exp: %3")
                                    .arg(i)
                                    .arg(gotLines[i], expLines[i])));
        }
        QCOMPARE(gotLines.size(), expLines.size());
        QCOMPARE(pass1, md);
        QCOMPARE(pass2, pass1);
    }

    void mathNotesEvaluator()
    {
        // Precedence, unary minus, right-assoc power
        auto r = NotesMath::evaluateExpression(QStringLiteral("2 + 3 * 4"));
        QVERIFY(r.ok);
        QCOMPARE(r.formatted, QStringLiteral("14"));

        r = NotesMath::evaluateExpression(QStringLiteral("2^3^2"));
        QVERIFY(r.ok);
        QCOMPARE(r.formatted, QStringLiteral("512"));

        r = NotesMath::evaluateExpression(QStringLiteral("-(5 + 3) * 2"));
        QVERIFY(r.ok);
        QCOMPARE(r.formatted, QStringLiteral("-16"));

        // Percentages & currency
        r = NotesMath::evaluateExpression(QStringLiteral("15% of 200"));
        QVERIFY(r.ok);
        QCOMPARE(r.formatted, QStringLiteral("30"));

        r = NotesMath::evaluateExpression(QStringLiteral("200 + 15%"));
        QVERIFY(r.ok);
        QCOMPARE(r.formatted, QStringLiteral("230"));

        r = NotesMath::evaluateExpression(QStringLiteral("200 - 10%"));
        QVERIFY(r.ok);
        QCOMPARE(r.formatted, QStringLiteral("180"));

        r = NotesMath::evaluateExpression(QStringLiteral("$45 * 3"));
        QVERIFY(r.ok);
        QCOMPARE(r.formatted, QStringLiteral("$135"));

        // Multi-line variables
        const QStringList prior = {
            QStringLiteral("# Budget"),
            QStringLiteral("price = 45"),
            QStringLiteral("tax = price * 0.15"),
        };
        r = NotesMath::evaluateLineBeforeEquals(QStringLiteral("price + tax"), prior);
        QVERIFY(r.ok);
        QCOMPARE(r.formatted, QStringLiteral("51.75"));

        // Functions
        r = NotesMath::evaluateExpression(QStringLiteral("sqrt(144)"));
        QVERIFY(r.ok);
        QCOMPARE(r.formatted, QStringLiteral("12"));

        r = NotesMath::evaluateExpression(QStringLiteral("round(3.14159, 2)"));
        QVERIFY(r.ok);
        QCOMPARE(r.formatted, QStringLiteral("3.14"));

        // Unit conversions
        r = NotesMath::evaluateExpression(QStringLiteral("10 km to miles"));
        QVERIFY(r.ok);
        QVERIFY(std::fabs(r.value - 6.213712) < 0.001);
        QCOMPARE(r.unit, QStringLiteral("mi"));

        r = NotesMath::evaluateExpression(QStringLiteral("100 c to f"));
        QVERIFY(r.ok);
        QCOMPARE(r.formatted, QStringLiteral("212 F"));

        r = NotesMath::evaluateExpression(QStringLiteral("2.5 kg to lbs"));
        QVERIFY(r.ok);
        QVERIFY(std::fabs(r.value - 5.511557) < 0.01);
        QCOMPARE(r.unit, QStringLiteral("lb"));

        r = NotesMath::evaluateExpression(QStringLiteral("1024 mib to gib"));
        QVERIFY(r.ok);
        QCOMPARE(r.formatted, QStringLiteral("1 GiB"));

        r = NotesMath::evaluateExpression(QStringLiteral("90 min to hours"));
        QVERIFY(r.ok);
        QCOMPARE(r.formatted, QStringLiteral("1.5 hours"));

        // List-prefixed line
        r = NotesMath::evaluateLineBeforeEquals(QStringLiteral("- [ ] 12 * 4"), {});
        QVERIFY(r.ok);
        QCOMPARE(r.formatted, QStringLiteral("48"));

        // Error & non-math rejection
        QVERIFY(!NotesMath::evaluateExpression(QStringLiteral("1 / 0")).ok);
        QVERIFY(!NotesMath::evaluateExpression(QStringLiteral("(2 + 3")).ok);
        QVERIFY(!NotesMath::evaluateLineBeforeEquals(QStringLiteral("hello world"), {}).ok);
        QVERIFY(!NotesMath::evaluateLineBeforeEquals(QStringLiteral("5"), {}).ok);
    }

    void checklistAutoSort()
    {
        const QString md = QStringLiteral(
            "# Groceries\n"
            "- [x] Milk\n"
            "- [ ] Bread\n"
            "- [x] Eggs\n"
            "  - [ ] Free range note\n"
            "- [ ] Coffee\n"
            "After list");

        NotesFormat::FormatTheme theme;
        QTextDocument doc;
        NotesFormat::loadMarkdownIntoDocument(&doc, md, theme);
        QVERIFY(NotesFormat::sortCheckedChecklistRun(&doc, 1));
        const QString sorted = NotesFormat::serializeDocumentToMarkdown(&doc);
        const QString expected = QStringLiteral(
            "# Groceries\n"
            "- [ ] Bread\n"
            "- [ ] Coffee\n"
            "- [x] Milk\n"
            "- [x] Eggs\n"
            "  - [ ] Free range note\n"
            "After list");
        QCOMPARE(sorted, expected);
    }

    void prefsMathModeRoundTrip()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("prefs-math.json"));

        NotesStoreUtil::NotesPrefs p;
        p.mathNotesMode = QStringLiteral("suggest");
        QVERIFY(NotesStoreUtil::saveNotesPrefs(p, path));
        QCOMPARE(NotesStoreUtil::loadNotesPrefs(path).mathNotesMode, QStringLiteral("suggest"));

        p.mathNotesMode = QStringLiteral("off");
        QVERIFY(NotesStoreUtil::saveNotesPrefs(p, path));
        QCOMPARE(NotesStoreUtil::loadNotesPrefs(path).mathNotesMode, QStringLiteral("off"));

        // Invalid value falls back to "insert"
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("{\"mathNotesMode\": \"bogus\"}");
        f.close();
        QCOMPARE(NotesStoreUtil::loadNotesPrefs(path).mathNotesMode, QStringLiteral("insert"));
    }

    void cryptoEncryptDecryptAndTamperRejection()
    {
        const QString pw = QStringLiteral("correct-horse-battery-staple");
        const QString hash = NotesCrypto::hashPassword(pw, true);
        QVERIFY(!hash.isEmpty());
        QVERIFY(NotesCrypto::verifyPassword(pw, hash));
        QVERIFY(!NotesCrypto::verifyPassword(QStringLiteral("wrong"), hash));

        const QString pt = QStringLiteral("# Secret\nMy private content 123");
        const auto env = NotesCrypto::encryptNote(pt, QStringLiteral("Secret"), pw, true);
        QVERIFY(env.ok);
        QVERIFY(!env.jsonBytes.contains("My private content"));
        QCOMPARE(NotesCrypto::peekTitleHint(env.jsonBytes), QStringLiteral("Secret"));

        const auto okDec = NotesCrypto::decryptNote(env.jsonBytes, pw);
        QVERIFY(okDec.ok);
        QCOMPARE(okDec.plaintext, pt);

        QVERIFY(!NotesCrypto::decryptNote(env.jsonBytes, QStringLiteral("wrong")).ok);

        // Tamper with titleHint (AAD) -> must reject
        QByteArray tamperedAad = env.jsonBytes;
        tamperedAad.replace("\"Secret\"", "\"Spoofd\"");
        QVERIFY(!NotesCrypto::decryptNote(tamperedAad, pw).ok);

        // Tamper with ciphertext -> must reject
        QByteArray tamperedCt = env.jsonBytes;
        const int idx = tamperedCt.indexOf("\"ciphertext\":\"");
        QVERIFY(idx > 0);
        const int flip = idx + 16;
        tamperedCt[flip] = (tamperedCt[flip] == 'A') ? 'B' : 'A';
        QVERIFY(!NotesCrypto::decryptNote(tamperedCt, pw).ok);
    }

    void lockedNoteStoreLifecycle()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        NotesStore store(dir.path());

        const QString pw = QStringLiteral("vault-pass-42");
        const QString rel = store.createNote(QString(), QStringLiteral("# Private Plan\nTop secret body"));
        QVERIFY(!rel.isEmpty());

        const QString lockedRel = store.lockNote(rel, pw, true);
        QVERIFY(lockedRel.endsWith(QStringLiteral(".md.locked")));
        QVERIFY(!QFileInfo::exists(dir.filePath(rel)));
        QVERIFY(QFileInfo::exists(dir.filePath(lockedRel)));

        const QFileDevice::Permissions perms = QFileInfo(dir.filePath(lockedRel)).permissions();
        QVERIFY(!(perms & QFileDevice::ReadGroup));
        QVERIFY(!(perms & QFileDevice::ReadOther));

        store.reload();
        QCOMPARE(store.notes().size(), 1);
        QVERIFY(store.notes()[0].locked);
        QCOMPARE(store.notes()[0].title, QStringLiteral("Private Plan"));
        QVERIFY(store.notes()[0].content.isEmpty());

        QString decrypted;
        QVERIFY(!store.unlockNoteContent(lockedRel, QStringLiteral("nope"), &decrypted));
        QVERIFY(store.unlockNoteContent(lockedRel, pw, &decrypted));
        QVERIFY(decrypted.contains(QStringLiteral("Top secret body")));

        QVERIFY(store.saveLockedNote(lockedRel, QStringLiteral("# Private Plan v2\nUpdated secret"), pw, true));
        QString dec2;
        QVERIFY(store.unlockNoteContent(lockedRel, pw, &dec2));
        QVERIFY(dec2.contains(QStringLiteral("Updated secret")));

        const QString unlockedRel = store.removeLock(lockedRel, pw);
        QVERIFY(unlockedRel.endsWith(QStringLiteral(".md")));
        QVERIFY(!QFileInfo::exists(dir.filePath(lockedRel)));
        QVERIFY(QFileInfo::exists(dir.filePath(unlockedRel)));
        QVERIFY(!store.notes()[0].locked);
        QVERIFY(store.notes()[0].content.contains(QStringLiteral("Updated secret")));
    }

    void attachmentsImportSanitizeAndOcrSearch()
    {
        QCOMPARE(NotesAttachments::sanitizeAttachmentFileName(QStringLiteral("../../.evil*name?.png")),
                 QStringLiteral("evil_name_.png"));

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        NotesStore store(dir.path());

        QImage img(48, 32, QImage::Format_ARGB32);
        img.fill(Qt::red);
        const auto imp = NotesAttachments::importImage(dir.path(), QStringLiteral("note-1"), img, QStringLiteral("scan.png"));
        QVERIFY(imp.ok);
        QVERIFY(imp.relPath.startsWith(QStringLiteral(".attachments/note-1/")));
        QVERIFY(QFileInfo::exists(imp.absPath));
        const QFileDevice::Permissions perms = QFileInfo(imp.absPath).permissions();
        QVERIFY(!(perms & QFileDevice::ReadGroup));
        QVERIFY(!(perms & QFileDevice::ReadOther));

        QVERIFY(NotesAttachments::resolveSafeAttachmentPath(dir.path(), imp.relPath) == imp.absPath);
        QVERIFY(NotesAttachments::resolveSafeAttachmentPath(dir.path(), QStringLiteral(".attachments/../secret")).isEmpty());

        const QString rel = store.createNote(QString(), QStringLiteral("# Receipt\n![scan](%1)").arg(imp.relPath));
        QVERIFY(!rel.isEmpty());
        store.setOcrText(imp.relPath, QStringLiteral("ACME Hardware Invoice 98765"));

        // Persist across reload
        store.reload();
        const auto hits = NotesStoreUtil::filterAndSortNotesEx(
            store.notes(), QStringLiteral("__ALL__"), QStringLiteral("98765"), false,
            NotesStoreUtil::NoteSortBy::DateEdited, false, {});
        QCOMPARE(hits.size(), 1);
        QCOMPARE(hits[0].relPath, rel);
    }

    void exportPdfSmoke()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString pdfPath = dir.filePath(QStringLiteral("export.pdf"));

        QTextDocument doc;
        NotesFormat::FormatTheme theme;
        NotesFormat::loadMarkdownIntoDocument(&doc, QStringLiteral("# Export Test\nHello **PDF** world."), theme);

        QPrinter printer(QPrinter::HighResolution);
        printer.setOutputFormat(QPrinter::PdfFormat);
        printer.setOutputFileName(pdfPath);
        doc.print(&printer);

        QFile f(pdfPath);
        QVERIFY(f.exists());
        QVERIFY(f.size() > 100);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QVERIFY(f.read(5) == "%PDF-");
    }

    void googleKeepTakeoutImport()
    {
        // 1. Parse standard note with labels, annotations, pin, timestamps
        const QByteArray noteJson = QByteArrayLiteral(
            "{"
            "\"color\":\"DEFAULT\","
            "\"isTrashed\":false,"
            "\"isPinned\":true,"
            "\"isArchived\":false,"
            "\"textContent\":\"Buy oat milk and coffee beans.\","
            "\"title\":\"Weekend Groceries\","
            "\"userEditedTimestampUsec\":1700000100000000,"
            "\"createdTimestampUsec\":1700000000000000,"
            "\"labels\":[{\"name\":\"Errands\"},{\"name\":\"Home Life\"}],"
            "\"annotations\":[{\"url\":\"https://example.com/list\",\"title\":\"Store List\"}],"
            "\"attachments\":[{\"filePath\":\"receipt.png\",\"mimetype\":\"image/png\"}]"
            "}");
        NotesKeepImport::KeepParsedNote parsed;
        QVERIFY(NotesKeepImport::parseKeepNoteJson(noteJson, &parsed));
        QCOMPARE(parsed.title, QStringLiteral("Weekend Groceries"));
        QVERIFY(parsed.pinned);
        QVERIFY(!parsed.archived);
        QVERIFY(!parsed.trashed);
        QCOMPARE(parsed.createdEpoch, 1700000000LL);
        QCOMPARE(parsed.modifiedEpoch, 1700000100LL);
        QCOMPARE(parsed.primaryLabel, QStringLiteral("Errands"));
        QVERIFY(parsed.tags.contains(QStringLiteral("Errands")));
        QVERIFY(parsed.tags.contains(QStringLiteral("Home-Life")));
        QVERIFY(parsed.markdown.contains(QStringLiteral("[Store List](https://example.com/list)")));
        QCOMPARE(parsed.attachmentFileNames, QStringList{QStringLiteral("receipt.png")});

        // 2. Parse checklist note
        const QByteArray listJson = QByteArrayLiteral(
            "{"
            "\"title\":\"Packing List\","
            "\"isArchived\":true,"
            "\"listContent\":["
            "{\"text\":\"Passport\",\"isChecked\":true},"
            "{\"text\":\"Charger\",\"isChecked\":false}"
            "],"
            "\"userEditedTimestampUsec\":1700000200000000,"
            "\"createdTimestampUsec\":1700000150000000"
            "}");
        NotesKeepImport::KeepParsedNote parsedList;
        QVERIFY(NotesKeepImport::parseKeepNoteJson(listJson, &parsedList));
        QVERIFY(parsedList.archived);
        QVERIFY(parsedList.markdown.contains(QStringLiteral("- [x] Passport")));
        QVERIFY(parsedList.markdown.contains(QStringLiteral("- [ ] Charger")));

        // 3. Import directory with attachment + dedupe on re-import
        QTemporaryDir keepDir;
        QTemporaryDir storeDir;
        QVERIFY(keepDir.isValid() && storeDir.isValid());
        {
            QFile f1(keepDir.filePath(QStringLiteral("groceries.json")));
            QVERIFY(f1.open(QIODevice::WriteOnly));
            f1.write(noteJson);
            QFile f2(keepDir.filePath(QStringLiteral("packing.json")));
            QVERIFY(f2.open(QIODevice::WriteOnly));
            f2.write(listJson);
            QFile f3(keepDir.filePath(QStringLiteral("trashed.json")));
            QVERIFY(f3.open(QIODevice::WriteOnly));
            f3.write(QByteArrayLiteral("{\"title\":\"Old\",\"textContent\":\"Trash\",\"isTrashed\":true}"));
            QImage img(24, 24, QImage::Format_ARGB32);
            img.fill(Qt::blue);
            QVERIFY(img.save(keepDir.filePath(QStringLiteral("receipt.png")), "PNG"));
        }

        NotesStore store(storeDir.path());
        NotesKeepImport::KeepImportOptions opts;
        opts.importArchived = true;
        opts.importTrashed = false;
        opts.skipDuplicates = true;
        const auto res1 = NotesKeepImport::importFromDirectory(keepDir.path(), &store, opts);
        QVERIFY(res1.ok);
        QCOMPARE(res1.imported, 2);
        QCOMPARE(res1.attachmentsImported, 1);
        QCOMPARE(res1.archivedCount, 1);
        QCOMPARE(res1.skippedTrashed, 1);

        bool foundGroceries = false;
        bool foundArchived = false;
        for (const auto& n : store.notes())
        {
            if (n.title == QStringLiteral("Weekend Groceries"))
            {
                foundGroceries = true;
                QVERIFY(n.pinned);
                QCOMPARE(n.createdEpoch, 1700000000LL);
                QCOMPARE(n.modifiedEpoch, 1700000100LL);
                QVERIFY(n.content.contains(QStringLiteral(".attachments/")));
            }
            if (n.title == QStringLiteral("Packing List"))
            {
                foundArchived = true;
                QCOMPARE(n.folder, QStringLiteral("Archived"));
            }
        }
        QVERIFY(foundGroceries && foundArchived);

        // Re-import skips duplicates
        const auto res2 = NotesKeepImport::importFromDirectory(keepDir.path(), &store, opts);
        QVERIFY(res2.ok);
        QCOMPARE(res2.imported, 0);
        QCOMPARE(res2.skippedDuplicates, 2);

        // 4. Validate zip listings
        QString err;
        const QString goodZip = QStringLiteral(
            "-rw-r--r--  2.0 unx      120 b- defN 24-Jan-01 12:00 Takeout/Keep/Note1.json\n"
            "-rw-r--r--  2.0 unx     2048 b- defN 24-Jan-01 12:00 Takeout/Keep/photo.jpg\n");
        QVERIFY2(NotesKeepImport::validateTakeoutZipListing(goodZip, &err), qPrintable(err));

        const QString traversalZip = QStringLiteral(
            "-rw-r--r--  2.0 unx      120 b- defN 24-Jan-01 12:00 ../evil.json\n");
        QVERIFY(!NotesKeepImport::validateTakeoutZipListing(traversalZip, &err));

        const QString absZip = QStringLiteral(
            "-rw-r--r--  2.0 unx      120 b- defN 24-Jan-01 12:00 /etc/passwd\n");
        QVERIFY(!NotesKeepImport::validateTakeoutZipListing(absZip, &err));

        const QString symlinkZip = QStringLiteral(
            "lrwxrwxrwx  2.0 unx       12 b- defN 24-Jan-01 12:00 Takeout/Keep/link.json\n");
        QVERIFY(!NotesKeepImport::validateTakeoutZipListing(symlinkZip, &err));
    }

    void oneDriveMountDetection()
    {
        const QByteArray procMounts =
            "mavernix-onedrive: /home/leeo/OneDrive fuse.rclone rw,nosuid,nodev 0 0\n"
            "mavernix-gdrive: /home/leeo/Google\\040Drive fuse.rclone rw,nosuid,nodev 0 0\n";
        QVERIFY(NotesStoreUtil::isMountPointActive(QStringLiteral("/home/leeo/OneDrive"), procMounts));
        QVERIFY(NotesStoreUtil::isMountPointActive(QStringLiteral("/home/leeo/Google Drive"), procMounts));
        QVERIFY(!NotesStoreUtil::isMountPointActive(QStringLiteral("/home/leeo/Dropbox"), procMounts));
    }

    void phase50dSecurityHardening()
    {
        // 1. NotesStore::saveNote refuses to overwrite .md.locked with cleartext
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        NotesStore store(dir.path());
        const QString pw = QStringLiteral("strong-passphrase-123");
        const QString rel = store.createNote(QString(), QStringLiteral("# Secret\nBody ![img](.attachments/s1/a.png)"));
        QVERIFY(!rel.isEmpty());
        store.setOcrText(QStringLiteral(".attachments/s1/a.png"), QStringLiteral("sensitive ocr text"));
        const QString lockedRel = store.lockNote(rel, pw, true);
        QVERIFY(!lockedRel.isEmpty());
        QVERIFY(!store.saveNote(lockedRel, QStringLiteral("CLEARTEXT OVERWRITE")));
        // OCR entry purged on lockNote
        QVERIFY(store.ocrTextFor(QStringLiteral(".attachments/s1/a.png")).isEmpty());
        // Still decrypts cleanly
        QString decrypted;
        QVERIFY(store.unlockNoteContent(lockedRel, pw, &decrypted));
        QVERIFY(decrypted.contains(QStringLiteral("Body")));

        // 2. NotesCrypto: min length, v2 header AAD tamper, negative/huge memlimit, legacy v1 compat
        QVERIFY(NotesCrypto::hashPassword(QStringLiteral("short"), true).isEmpty());
        QVERIFY(!NotesCrypto::encryptNote(QStringLiteral("pt"), QStringLiteral("t"), QStringLiteral("short"), true).ok);
        const auto env = NotesCrypto::encryptNote(QStringLiteral("hello secret"), QStringLiteral("Title"), pw, true);
        QVERIFY(env.ok);
        QJsonObject envObj = QJsonDocument::fromJson(env.jsonBytes).object();
        QCOMPARE(envObj.value(QStringLiteral("format")).toString(), QStringLiteral("mavernix-note-enc-v2"));
        // Tamper memlimit / opslimit -> must reject
        QJsonObject badMem = envObj;
        badMem.insert(QStringLiteral("memlimit"), -1);
        QVERIFY(!NotesCrypto::decryptNote(QJsonDocument(badMem).toJson(QJsonDocument::Compact), pw).ok);
        badMem.insert(QStringLiteral("memlimit"), 512LL * 1024 * 1024);
        QVERIFY(!NotesCrypto::decryptNote(QJsonDocument(badMem).toJson(QJsonDocument::Compact), pw).ok);
        QJsonObject badOps = envObj;
        badOps.insert(QStringLiteral("opslimit"), envObj.value(QStringLiteral("opslimit")).toInteger() + 1);
        QVERIFY(!NotesCrypto::decryptNote(QJsonDocument(badOps).toJson(QJsonDocument::Compact), pw).ok);

        // 3. sanitizeFolderName rejects control characters
        QVERIFY(NotesStoreUtil::sanitizeFolderName(QStringLiteral("bad\nfolder")).isEmpty());
        QVERIFY(NotesStoreUtil::sanitizeFolderName(QStringLiteral("bad\rfolder")).isEmpty());

        // 4. Symlinked parent folder and leaf file rejected by NotesStore mutations
        QTemporaryDir outsideDir;
        QVERIFY(outsideDir.isValid());
        const QString outsideFile = outsideDir.filePath(QStringLiteral("victim.md"));
        {
            QFile of(outsideFile);
            QVERIFY(of.open(QIODevice::WriteOnly));
            of.write("DO NOT TOUCH");
        }
        QVERIFY(QFile::link(outsideDir.path(), dir.filePath(QStringLiteral("symdir"))));
        QVERIFY(!store.saveNote(QStringLiteral("symdir/victim.md"), QStringLiteral("pwned")));
        QVERIFY(!store.moveToTrash(QStringLiteral("symdir/victim.md")));
        QVERIFY(store.lockNote(QStringLiteral("symdir/victim.md"), pw, true).isEmpty());
        QVERIFY(QFile::link(outsideFile, dir.filePath(QStringLiteral("symnote.md"))));
        QVERIFY(!store.saveNote(QStringLiteral("symnote.md"), QStringLiteral("pwned")));
        QVERIFY(store.lockNote(QStringLiteral("symnote.md"), pw, true).isEmpty());

        // 5. validateTakeoutZipListing fail-closed on unknown/unrecognized lines, ? mode, and 9-col traversal
        QString err;
        const QString good9ColZip = QStringLiteral(
            "-rw-r--r--  2.0 unx      120 b-       80 defN 24-Jan-01 12:00 Takeout/Keep/Note1.json\n");
        QVERIFY2(NotesKeepImport::validateTakeoutZipListing(good9ColZip, &err), qPrintable(err));
        const QString trav9ColZip = QStringLiteral(
            "-rw-r--r--  2.0 unx      120 b-       80 defN 24-Jan-01 12:00 ../evil.json\n");
        QVERIFY(!NotesKeepImport::validateTakeoutZipListing(trav9ColZip, &err));
        const QString qModeZip = QStringLiteral(
            "?rw-------  2.0 unx      120 b- defN 24-Jan-01 12:00 Takeout/Keep/Note1.json\n");
        QVERIFY(!NotesKeepImport::validateTakeoutZipListing(qModeZip, &err));
        const QString bogusZip = QStringLiteral("TOTALLY UNRECOGNIZED LINE\n");
        QVERIFY(!NotesKeepImport::validateTakeoutZipListing(bogusZip, &err));

        // 6. importFromZip via libarchive: valid zip succeeds, symlink / traversal zips rejected
        auto writeZip = [](const QString& path, const QList<std::pair<QString, QByteArray>>& files,
                           bool addSymlink) {
            struct archive* a = archive_write_new();
            archive_write_set_format_zip(a);
            if (archive_write_open_filename(a, QFile::encodeName(path).constData()) != ARCHIVE_OK)
            {
                archive_write_free(a);
                return false;
            }
            for (const auto& pair : files)
            {
                struct archive_entry* e = archive_entry_new();
                archive_entry_set_pathname(e, pair.first.toUtf8().constData());
                archive_entry_set_filetype(e, AE_IFREG);
                archive_entry_set_perm(e, 0644);
                archive_entry_set_size(e, pair.second.size());
                archive_write_header(a, e);
                archive_write_data(a, pair.second.constData(), static_cast<size_t>(pair.second.size()));
                archive_entry_free(e);
            }
            if (addSymlink)
            {
                struct archive_entry* e = archive_entry_new();
                archive_entry_set_pathname(e, "Takeout/Keep/evil-link.json");
                archive_entry_set_filetype(e, AE_IFLNK);
                archive_entry_set_perm(e, 0777);
                archive_entry_set_symlink(e, "/etc/passwd");
                archive_write_header(a, e);
                archive_entry_free(e);
            }
            archive_write_close(a);
            archive_write_free(a);
            return true;
        };

        const QByteArray keepNoteJson =
            "{\"title\":\"Zip Imported\",\"textContent\":\"From libarchive\",\"userEditedTimestampUsec\":1700000000000000}";
        const QString goodZipPath = outsideDir.filePath(QStringLiteral("good.zip"));
        QVERIFY(writeZip(goodZipPath, {{QStringLiteral("Takeout/Keep/n1.json"), keepNoteJson}}, false));
        QTemporaryDir zipStoreDir;
        QVERIFY(zipStoreDir.isValid());
        NotesStore zipStore(zipStoreDir.path());
        const auto goodRes = NotesKeepImport::importFromZip(goodZipPath, &zipStore);
        QVERIFY2(goodRes.ok, qPrintable(goodRes.errorMessage));
        QCOMPARE(goodRes.imported, 1);

        const QString travZipPath = outsideDir.filePath(QStringLiteral("trav.zip"));
        QVERIFY(writeZip(travZipPath, {{QStringLiteral("../escape.json"), keepNoteJson}}, false));
        const auto travRes = NotesKeepImport::importFromZip(travZipPath, &zipStore);
        QVERIFY(!travRes.ok);

        const QString symZipPath = outsideDir.filePath(QStringLiteral("sym.zip"));
        QVERIFY(writeZip(symZipPath, {{QStringLiteral("Takeout/Keep/n2.json"), keepNoteJson}}, true));
        const auto symRes = NotesKeepImport::importFromZip(symZipPath, &zipStore);
        QVERIFY(!symRes.ok);

        // 7. NotesMath caps (length > 2048 & conversion depth > 4)
        QHash<QString, double> vars;
        QVERIFY(!NotesMath::evaluateExpression(QString(2100, QLatin1Char('1')), vars).ok);
        QVERIFY(!NotesMath::evaluateExpression(
                    QStringLiteral("1 km to m m to cm cm to mm mm to in in to ft ft to yd"), vars)
                     .ok);
    }
};

QTEST_MAIN(TestNotesStore)
#include "test-notes-store.moc"
