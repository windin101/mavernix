#include <QDate>
#include <QJsonArray>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>

#include "contacts-api.hpp"
#include "contacts-store.hpp"
#include "contacts-vcard.hpp"
#include "google-token.hpp"

class TestContactsApi : public QObject
{
    Q_OBJECT

  private slots:
    void parseAndFilterContacts()
    {
        const QByteArray raw =
            "{\"connections\":["
            "{"
            "\"resourceName\":\"people/c123\","
            "\"names\":[{\"displayName\":\"Alice Smith\"}],"
            "\"emailAddresses\":[{\"value\":\"alice@example.com\"}],"
            "\"phoneNumbers\":[{\"value\":\"+64 21 123 4567\"}],"
            "\"organizations\":[{\"name\":\"Acme\",\"title\":\"Engineer\"}],"
            "\"addresses\":[{\"formattedValue\":\"123 Main St, Auckland\"}],"
            "\"biographies\":[{\"value\":\"Team lead\"}],"
            "\"birthdays\":[{\"date\":{\"year\":1990,\"month\":4,\"day\":12}}],"
            "\"memberships\":[{\"contactGroupMembership\":{\"contactGroupId\":\"starred\"}}],"
            "\"photos\":[{\"url\":\"https://example.com/default.png\",\"default\":true},"
            "{\"url\":\"https://example.com/alice.png\",\"default\":false}]"
            "},"
            "{"
            "\"resourceName\":\"people/c456\","
            "\"names\":[{\"displayName\":\"Bob Jones\"}],"
            "\"emailAddresses\":[{\"value\":\"bob@work.nz\"}],"
            "\"phoneNumbers\":[{\"value\":\"09 555 0100\"}],"
            "\"birthdays\":[{\"date\":{\"month\":11,\"day\":3}}],"
            "\"photos\":[{\"url\":\"https://example.com/def.png\",\"default\":true}]"
            "}"
            "]}";

        const auto contacts = ContactsApiUtil::parseContactsJson(raw);
        QCOMPARE(contacts.size(), 2);

        const auto& alice = contacts[0];
        QCOMPARE(alice.resourceId, QStringLiteral("c123"));
        QCOMPARE(alice.name, QStringLiteral("Alice Smith"));
        QCOMPARE(alice.initials, QStringLiteral("AS"));
        QCOMPARE(alice.organization, QStringLiteral("Acme"));
        QCOMPARE(alice.jobTitle, QStringLiteral("Engineer"));
        QCOMPARE(alice.emails, QStringList{QStringLiteral("alice@example.com")});
        QCOMPARE(alice.phones, QStringList{QStringLiteral("+64 21 123 4567")});
        QCOMPARE(alice.addresses, QStringList{QStringLiteral("123 Main St, Auckland")});
        QCOMPARE(alice.notes, QStringLiteral("Team lead"));
        QCOMPARE(alice.birthday, QStringLiteral("Apr 12, 1990"));
        QCOMPARE(alice.starred, true);
        QCOMPARE(alice.photoUrl, QStringLiteral("https://example.com/alice.png"));
        QCOMPARE(alice.webUrl, QStringLiteral("https://contacts.google.com/person/c123"));

        const auto& bob = contacts[1];
        QCOMPARE(bob.starred, false);
        QCOMPARE(bob.birthday, QStringLiteral("Nov 3"));
        QVERIFY(bob.photoUrl.isEmpty());

        QCOMPARE(ContactsApiUtil::filterContacts(contacts, QString(), false).size(), 2);
        QCOMPARE(ContactsApiUtil::filterContacts(contacts, QString(), true).size(), 1);
        QCOMPARE(ContactsApiUtil::filterContacts(contacts, QStringLiteral("acme"), false).size(), 1);
        QCOMPARE(ContactsApiUtil::filterContacts(contacts, QStringLiteral("work.nz"), false).size(), 1);
        QCOMPARE(ContactsApiUtil::filterContacts(contacts, QStringLiteral("0100"), true).size(), 0);
        QCOMPARE(ContactsApiUtil::filterContacts(contacts, QStringLiteral("team lead"), true).size(), 1);
    }

    void urlAndMailtoSafetyAndEncoding()
    {
        QVERIFY(isSafeHttpUrl(QUrl(QStringLiteral("http://homeassistant.local:8123"))));
        QVERIFY(isSafeHttpUrl(QUrl(QStringLiteral("https://example.com/a"))));
        QVERIFY(!isSafeHttpUrl(QUrl(QStringLiteral("file:///etc/passwd"))));
        QVERIFY(!isSafeHttpUrl(QUrl(QStringLiteral("javascript:alert(1)"))));
        QVERIFY(!isSafeHttpUrl(QUrl(QStringLiteral("https://"))));

        QVERIFY(isSafeHttpsUrl(QUrl(QStringLiteral("https://lh3.googleusercontent.com/pic"))));
        QVERIFY(!isSafeHttpsUrl(QUrl(QStringLiteral("http://example.com/pic"))));

        const QUrl okMail = buildSafeMailtoUrl(QStringLiteral("alice@example.com"));
        QVERIFY(okMail.isValid());
        QCOMPARE(okMail.scheme(), QStringLiteral("mailto"));
        QCOMPARE(okMail.path(), QStringLiteral("alice@example.com"));

        QVERIFY(!buildSafeMailtoUrl(QStringLiteral("alice@example.com?attach=/etc/passwd")).isValid());
        QVERIFY(!buildSafeMailtoUrl(QStringLiteral("alice@example.com&subject=hi")).isValid());
        QVERIFY(!buildSafeMailtoUrl(QStringLiteral("alice@example.com\nBcc:evil")).isValid());
        QVERIFY(!buildSafeMailtoUrl(QStringLiteral("not-an-email")).isValid());
        QVERIFY(!buildSafeMailtoUrl(QStringLiteral("a@b@c.com")).isValid());

        const QByteArray weirdId =
            "{\"connections\":[{\"resourceName\":\"people/c1?x=1#y\","
            "\"names\":[{\"displayName\":\"Test\"}]}]}";
        const auto parsed = ContactsApiUtil::parseContactsJson(weirdId);
        QCOMPARE(parsed.size(), 1);
        QCOMPARE(parsed[0].webUrl, QStringLiteral("https://contacts.google.com/person/c1%3Fx%3D1%23y"));
    }

    void parseExtendedFieldsGroupsAndPagination()
    {
        const QByteArray raw =
            "{"
            "\"nextPageToken\":\"tok123\","
            "\"connections\":[{"
            "\"resourceName\":\"people/c77\","
            "\"etag\":\"%Etag1\","
            "\"names\":[{\"displayName\":\"Dawn Ramirez\",\"givenName\":\"Dawn\",\"familyName\":\"Ramirez\",\"middleName\":\"M\"}],"
            "\"nicknames\":[{\"value\":\"Dawnie\"}],"
            "\"phoneNumbers\":[{\"value\":\"(415) 555-2665\",\"formattedType\":\"Mobile\"}],"
            "\"emailAddresses\":[{\"value\":\"dawn@example.com\",\"type\":\"work\"}],"
            "\"urls\":[{\"value\":\"https://dawn.example.com\",\"type\":\"homePage\"}],"
            "\"relations\":[{\"person\":\"Danny Ramirez\",\"type\":\"spouse\"}],"
            "\"imClients\":[{\"username\":\"dawnr\",\"protocol\":\"jabber\",\"type\":\"home\"}],"
            "\"organizations\":[{\"name\":\"Studio\",\"title\":\"Designer\",\"department\":\"Brand\"}],"
            "\"addresses\":[{\"type\":\"home\",\"streetAddress\":\"4027 Park St\",\"city\":\"SF\",\"region\":\"CA\",\"postalCode\":\"94110\",\"country\":\"USA\"}],"
            "\"birthdays\":[{\"date\":{\"year\":1980,\"month\":5,\"day\":1}}],"
            "\"memberships\":[{\"contactGroupMembership\":{\"contactGroupId\":\"grp1\"}},{\"contactGroupMembership\":{\"contactGroupId\":\"starred\"}}]"
            "}]"
            "}";

        QCOMPARE(ContactsApiUtil::extractNextPageToken(raw), QStringLiteral("tok123"));
        const auto contacts = ContactsApiUtil::parseContactsJson(raw);
        QCOMPARE(contacts.size(), 1);
        const auto& c = contacts[0];
        QCOMPARE(c.etag, QStringLiteral("%Etag1"));
        QCOMPARE(c.givenName, QStringLiteral("Dawn"));
        QCOMPARE(c.familyName, QStringLiteral("Ramirez"));
        QCOMPARE(c.middleName, QStringLiteral("M"));
        QCOMPARE(c.nickname, QStringLiteral("Dawnie"));
        QCOMPARE(c.department, QStringLiteral("Brand"));
        QCOMPARE(c.birthdayYear, 1980);
        QCOMPARE(c.birthdayMonth, 5);
        QCOMPARE(c.birthdayDay, 1);
        QCOMPARE(c.typedPhones.size(), 1);
        QCOMPARE(c.typedPhones[0].label, QStringLiteral("mobile"));
        QCOMPARE(c.typedEmails[0].label, QStringLiteral("work"));
        QCOMPARE(c.urls.size(), 1);
        QCOMPARE(c.relatedNames.size(), 1);
        QCOMPARE(c.imHandles.size(), 1);
        QCOMPARE(c.typedAddresses.size(), 1);
        QVERIFY(c.groupIds.contains(QStringLiteral("grp1")));
        QCOMPARE(c.starred, true);

        const QByteArray payload = ContactsApiUtil::buildPersonPayload(c, true);
        const QJsonObject pObj = QJsonDocument::fromJson(payload).object();
        QCOMPARE(pObj.value(QStringLiteral("etag")).toString(), QStringLiteral("%Etag1"));
        QVERIFY(pObj.contains(QStringLiteral("nicknames")));
        QVERIFY(pObj.contains(QStringLiteral("urls")));
        QVERIFY(pObj.contains(QStringLiteral("relations")));
        QVERIFY(pObj.contains(QStringLiteral("imClients")));

        const QByteArray groupsRaw =
            "{\"contactGroups\":["
            "{\"resourceName\":\"contactGroups/starred\",\"name\":\"starred\",\"groupType\":\"SYSTEM_CONTACT_GROUP\"},"
            "{\"resourceName\":\"contactGroups/g2\",\"formattedName\":\"Run Club\",\"groupType\":\"USER_CONTACT_GROUP\",\"memberCount\":3},"
            "{\"resourceName\":\"contactGroups/g1\",\"name\":\"Family\",\"groupType\":\"USER_CONTACT_GROUP\",\"memberCount\":5}"
            "]}";
        const auto groups = ContactsApiUtil::parseContactGroupsJson(groupsRaw);
        QCOMPARE(groups.size(), 2);
        QCOMPARE(groups[0].name, QStringLiteral("Family"));
        QCOMPARE(groups[0].groupId, QStringLiteral("g1"));
        QCOMPARE(groups[1].name, QStringLiteral("Run Club"));
    }

    void sortDisplayAndSectionLetters()
    {
        ContactsApiUtil::ContactDetail c;
        c.givenName = QStringLiteral("Elena");
        c.familyName = QStringLiteral("Lanot");
        c.name = QStringLiteral("Elena Lanot");

        QCOMPARE(ContactsApiUtil::formatDisplayName(c, true), QStringLiteral("Elena Lanot"));
        QCOMPARE(ContactsApiUtil::formatDisplayName(c, false), QStringLiteral("Lanot, Elena"));
        QCOMPARE(ContactsApiUtil::sectionLetter(c, false), QStringLiteral("E"));
        QCOMPARE(ContactsApiUtil::sectionLetter(c, true), QStringLiteral("L"));

        ContactsApiUtil::ContactDetail sym;
        sym.name = QStringLiteral("42 Studios");
        QCOMPARE(ContactsApiUtil::sectionLetter(sym, false), QStringLiteral("#"));
    }

    void storeRoundTripAndSmartListRules()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("contacts.json"));

        ContactsStoreData d;
        d.myCardResourceId = QStringLiteral("c1");
        d.lastImportIds = {QStringLiteral("c1"), QStringLiteral("c2")};
        d.sortOrder = ContactSortOrder::LastName;
        d.nameDisplay = ContactNameDisplay::LastBeforeFirst;
        d.showListsSidebar = false;
        d.smartLists.append({QStringLiteral("s1"), QStringLiteral("No Email"), ContactSmartRuleField::MissingEmail, QString()});
        d.smartLists.append({QStringLiteral("s2"), QStringLiteral("Neighbors"), ContactSmartRuleField::Notes, QStringLiteral("park st")});

        QVERIFY(ContactsStoreUtil::saveStore(d, path));
        const QFileInfo fi(path);
        QVERIFY((fi.permissions() & QFile::ReadGroup) == 0);
        QVERIFY((fi.permissions() & QFile::ReadOther) == 0);

        const ContactsStoreData loaded = ContactsStoreUtil::loadStore(path);
        QCOMPARE(loaded.myCardResourceId, QStringLiteral("c1"));
        QCOMPARE(loaded.lastImportIds.size(), 2);
        QCOMPARE(loaded.sortOrder, ContactSortOrder::LastName);
        QCOMPARE(loaded.nameDisplay, ContactNameDisplay::LastBeforeFirst);
        QCOMPARE(loaded.showListsSidebar, false);
        QCOMPARE(loaded.smartLists.size(), 2);

        ContactsApiUtil::ContactDetail c;
        c.name = QStringLiteral("Dawn");
        c.notes = QStringLiteral("Lives on Park St");
        c.birthdayMonth = 1;
        QVERIFY(ContactsStoreUtil::matchesSmartList(c, loaded.smartLists[0], QDate(2027, 1, 1)));
        QVERIFY(ContactsStoreUtil::matchesSmartList(c, loaded.smartLists[1], QDate(2027, 1, 1)));

        ContactSmartList bdayRule{QStringLiteral("b"), QStringLiteral("Birthdays"), ContactSmartRuleField::BirthdayMonth, QString()};
        QVERIFY(ContactsStoreUtil::matchesSmartList(c, bdayRule, QDate(2027, 1, 15)));
        QVERIFY(!ContactsStoreUtil::matchesSmartList(c, bdayRule, QDate(2027, 2, 15)));

        const QString mapUrl = ContactsStoreUtil::buildMapsSearchUrl(QStringLiteral("123 Main St, Auckland"));
        QVERIFY(mapUrl.startsWith(QStringLiteral("https://www.openstreetmap.org/search?query=")));
        QVERIFY(ContactsStoreUtil::buildMapsSearchUrl(QStringLiteral("   ")).isEmpty());
    }

    void fullInlineEditPayloadRoundTrip()
    {
        ContactsApiUtil::ContactDetail d;
        d.resourceId = QStringLiteral("c99");
        d.etag = QStringLiteral("%tag99");
        d.honorificPrefix = QStringLiteral("Dr.");
        d.givenName = QStringLiteral("Elena");
        d.middleName = QStringLiteral("M.");
        d.familyName = QStringLiteral("Lanot");
        d.honorificSuffix = QStringLiteral("PhD");
        d.phoneticGivenName = QStringLiteral("eh-LEH-nah");
        d.phoneticFamilyName = QStringLiteral("lah-NOT");
        d.nickname = QStringLiteral("Ellie");
        d.organization = QStringLiteral("Acme Labs");
        d.jobTitle = QStringLiteral("Principal");
        d.department = QStringLiteral("R&D");
        d.typedPhones = {{QStringLiteral("mobile"), QStringLiteral("408-555-6651")},
                         {QStringLiteral("work"), QStringLiteral("408-555-0199")}};
        d.typedEmails = {{QStringLiteral("home"), QStringLiteral("elena@home.example")},
                         {QStringLiteral("work"), QStringLiteral("elena@acme.example")}};
        d.urls = {{QStringLiteral("home page"), QStringLiteral("https://elena.example")}};
        d.relatedNames = {{QStringLiteral("partner"), QStringLiteral("Sam")}};
        d.imHandles = {{QStringLiteral("home"), QStringLiteral("jabber"), QStringLiteral("elena@jabber.example")}};
        d.typedAddresses = {{QStringLiteral("home"), QStringLiteral("412 Catalpa Ln"), QStringLiteral("Campbell"),
                             QStringLiteral("CA"), QStringLiteral("95008"), QStringLiteral("USA"), QString()}};
        d.birthdayYear = 0;
        d.birthdayMonth = 12;
        d.birthdayDay = 24;
        d.notes = QStringLiteral("Prefers email");

        const QByteArray payload = ContactsApiUtil::buildPersonPayload(d, true);
        const QByteArray wrapped = QByteArray("{\"connections\":[") + payload + "]}";
        const auto parsed = ContactsApiUtil::parseContactsJson(wrapped);
        QCOMPARE(parsed.size(), 1);
        const auto& r = parsed[0];
        QCOMPARE(r.etag, QStringLiteral("%tag99"));
        QCOMPARE(r.honorificPrefix, QStringLiteral("Dr."));
        QCOMPARE(r.givenName, QStringLiteral("Elena"));
        QCOMPARE(r.middleName, QStringLiteral("M."));
        QCOMPARE(r.familyName, QStringLiteral("Lanot"));
        QCOMPARE(r.honorificSuffix, QStringLiteral("PhD"));
        QCOMPARE(r.phoneticGivenName, QStringLiteral("eh-LEH-nah"));
        QCOMPARE(r.phoneticFamilyName, QStringLiteral("lah-NOT"));
        QCOMPARE(r.nickname, QStringLiteral("Ellie"));
        QCOMPARE(r.department, QStringLiteral("R&D"));
        QCOMPARE(r.typedPhones.size(), 2);
        QCOMPARE(r.typedEmails.size(), 2);
        QCOMPARE(r.urls.size(), 1);
        QCOMPARE(r.relatedNames.size(), 1);
        QCOMPARE(r.imHandles.size(), 1);
        QCOMPARE(r.typedAddresses.size(), 1);
        QCOMPARE(r.typedAddresses[0].city, QStringLiteral("Campbell"));
        QCOMPARE(r.birthdayYear, 0);
        QCOMPARE(r.birthdayMonth, 12);
        QCOMPARE(r.birthdayDay, 24);
        QCOMPARE(r.birthday, QStringLiteral("Dec 24"));
        QCOMPARE(r.notes, QStringLiteral("Prefers email"));
    }

    void vcardSerializeAndParseRoundTrip()
    {
        ContactsApiUtil::ContactDetail c1;
        c1.name = QStringLiteral("Alice; Smith, Jr.");
        c1.honorificPrefix = QStringLiteral("Dr.");
        c1.givenName = QStringLiteral("Alice");
        c1.middleName = QStringLiteral("M.");
        c1.familyName = QStringLiteral("Smith");
        c1.nickname = QStringLiteral("Ali");
        c1.organization = QStringLiteral("Acme, Inc.");
        c1.department = QStringLiteral("Ops");
        c1.jobTitle = QStringLiteral("Lead");
        c1.phoneticGivenName = QStringLiteral("AL-iss");
        c1.typedPhones = {{QStringLiteral("mobile"), QStringLiteral("+64 21 555 0101")}};
        c1.typedEmails = {{QStringLiteral("work"), QStringLiteral("alice@acme.example")}};
        c1.urls = {{QStringLiteral("home page"), QStringLiteral("https://alice.example")}};
        c1.typedAddresses = {{QStringLiteral("home"), QStringLiteral("12 Queen St"), QStringLiteral("Auckland"),
                              QStringLiteral("AKL"), QStringLiteral("1010"), QStringLiteral("NZ"), QString()}};
        c1.birthdayYear = 1990;
        c1.birthdayMonth = 4;
        c1.birthdayDay = 12;
        c1.relatedNames = {{QStringLiteral("spouse"), QStringLiteral("Bob")}};
        c1.imHandles = {{QStringLiteral("home"), QStringLiteral("jabber"), QStringLiteral("alice@xmpp.example")}};
        c1.notes = QStringLiteral("Line 1\nLine 2; comma, here");

        ContactsApiUtil::ContactDetail c2;
        c2.organization = QStringLiteral("Widget Corp");
        c2.isCompany = true;
        c2.birthdayYear = 0;
        c2.birthdayMonth = 12;
        c2.birthdayDay = 24;

        const QByteArray vcf = ContactsVCardUtil::serializeVCards({c1, c2});
        const auto parsed = ContactsVCardUtil::parseVCards(vcf);
        QCOMPARE(parsed.size(), 2);
        QCOMPARE(parsed[0].name, QStringLiteral("Alice; Smith, Jr."));
        QCOMPARE(parsed[0].organization, QStringLiteral("Acme, Inc."));
        QCOMPARE(parsed[0].department, QStringLiteral("Ops"));
        QCOMPARE(parsed[0].typedPhones[0].label, QStringLiteral("mobile"));
        QCOMPARE(parsed[0].typedAddresses[0].city, QStringLiteral("Auckland"));
        QCOMPARE(parsed[0].birthdayYear, 1990);
        QCOMPARE(parsed[0].birthdayMonth, 4);
        QCOMPARE(parsed[0].relatedNames[0].value, QStringLiteral("Bob"));
        QCOMPARE(parsed[0].imHandles[0].protocol, QStringLiteral("jabber"));
        QCOMPARE(parsed[0].notes, QStringLiteral("Line 1\nLine 2; comma, here"));

        QCOMPARE(parsed[1].isCompany, true);
        QCOMPARE(parsed[1].name, QStringLiteral("Widget Corp"));
        QCOMPARE(parsed[1].birthdayYear, 0);
        QCOMPARE(parsed[1].birthdayMonth, 12);
        QCOMPARE(parsed[1].birthdayDay, 24);

        // macOS grouped label + line unfolding
        const QByteArray folded =
            "BEGIN:VCARD\r\n"
            "VERSION:3.0\r\n"
            "FN:Folded User\r\n"
            "item1.EMAIL;TYPE=INTERNET:folded@example\r\n"
            " .com\r\n"
            "END:VCARD\r\n";
        const auto fp = ContactsVCardUtil::parseVCards(folded);
        QCOMPARE(fp.size(), 1);
        QCOMPARE(fp[0].emails, QStringList{QStringLiteral("folded@example.com")});
    }

    void duplicateDetectionAndMerge()
    {
        ContactsApiUtil::ContactDetail a;
        a.resourceId = QStringLiteral("a");
        a.etag = QStringLiteral("e1");
        a.name = QStringLiteral("Dawn Ramirez");
        a.givenName = QStringLiteral("Dawn");
        a.familyName = QStringLiteral("Ramirez");
        a.emails = {QStringLiteral("dawn@example.com")};
        a.typedEmails = {{QStringLiteral("home"), QStringLiteral("dawn@example.com")}};
        a.phones = {QStringLiteral("+64 21 555 1234")};
        a.typedPhones = {{QStringLiteral("mobile"), QStringLiteral("+64 21 555 1234")}};
        a.groupIds = {QStringLiteral("g1")};
        a.notes = QStringLiteral("Neighbor");

        ContactsApiUtil::ContactDetail b;
        b.resourceId = QStringLiteral("b");
        b.name = QStringLiteral("D. Ramirez");
        b.nickname = QStringLiteral("Dawnie");
        b.emails = {QStringLiteral("dawn@work.example"), QStringLiteral("DAWN@EXAMPLE.COM")};
        b.typedEmails = {{QStringLiteral("work"), QStringLiteral("dawn@work.example")},
                         {QStringLiteral("home"), QStringLiteral("DAWN@EXAMPLE.COM")}};
        b.phones = {QStringLiteral("021 555 1234")};
        b.typedPhones = {{QStringLiteral("home"), QStringLiteral("021 555 1234")}};
        b.groupIds = {QStringLiteral("g2")};
        b.starred = true;
        b.notes = QStringLiteral("Book club");

        ContactsApiUtil::ContactDetail c;
        c.resourceId = QStringLiteral("c");
        c.name = QStringLiteral("Someone Else");
        c.emails = {QStringLiteral("other@example.com")};
        c.phones = {QStringLiteral("09 111 2222")};

        const auto pairs = ContactsStoreUtil::findDuplicateContacts({a, b, c});
        QCOMPARE(pairs.size(), 1);
        QCOMPARE(pairs[0].primaryId, QStringLiteral("b")); // b is richer (2 emails vs 1)
        QCOMPARE(pairs[0].duplicateId, QStringLiteral("a"));
        QCOMPARE(pairs[0].reason, QStringLiteral("Shared email"));

        const auto merged = ContactsStoreUtil::mergeContacts(a, b);
        QCOMPARE(merged.resourceId, QStringLiteral("a"));
        QCOMPARE(merged.etag, QStringLiteral("e1"));
        QCOMPARE(merged.nickname, QStringLiteral("Dawnie"));
        QCOMPARE(merged.starred, true);
        QCOMPARE(merged.typedEmails.size(), 2);
        QCOMPARE(merged.typedPhones.size(), 1); // deduped by normalized phone digits!
        QVERIFY(merged.groupIds.contains(QStringLiteral("g1")));
        QVERIFY(merged.groupIds.contains(QStringLiteral("g2")));
        QVERIFY(merged.notes.contains(QStringLiteral("Neighbor")));
        QVERIFY(merged.notes.contains(QStringLiteral("Book club")));
    }

    void parseMicrosoftContactsAndFolders()
    {
        const QByteArray raw =
            "{\"@odata.nextLink\":\"https://graph.microsoft.com/v1.0/me/contacts?$skip=200\","
            "\"value\":[{"
            "\"id\":\"C1\",\"changeKey\":\"ck1\",\"displayName\":\"Sam Taylor\","
            "\"givenName\":\"Sam\",\"surname\":\"Taylor\",\"companyName\":\"KiwiCo\","
            "\"jobTitle\":\"Engineer\",\"department\":\"Core\","
            "\"emailAddresses\":[{\"address\":\"sam@kiwico.nz\"}],"
            "\"mobilePhone\":\"021 111 222\",\"homePhones\":[\"09 333 444\"],"
            "\"businessPhones\":[\"09 555 666\"],"
            "\"homeAddress\":{\"street\":\"10 Oak Rd\",\"city\":\"Auckland\",\"postalCode\":\"1010\",\"countryOrRegion\":\"NZ\"},"
            "\"birthday\":\"1990-05-14T00:00:00Z\",\"personalNotes\":\"Met at conf\","
            "\"categories\":[\"Work\",\"Starred\"],\"parentFolderId\":\"F1\""
            "}]}";

        const auto contacts = ContactsApiUtil::parseMicrosoftContactsJson(raw);
        QCOMPARE(contacts.size(), 1);
        const auto& c = contacts[0];
        QCOMPARE(c.resourceId, QStringLiteral("ms:C1"));
        QCOMPARE(c.provider, ContactsApiUtil::ContactProvider::Microsoft);
        QCOMPARE(c.organization, QStringLiteral("KiwiCo"));
        QCOMPARE(c.emails, QStringList{QStringLiteral("sam@kiwico.nz")});
        QCOMPARE(c.typedPhones.size(), 3);
        QCOMPARE(c.typedAddresses.size(), 1);
        QCOMPARE(c.typedAddresses[0].city, QStringLiteral("Auckland"));
        QCOMPARE(c.birthdayYear, 1990);
        QCOMPARE(c.birthdayMonth, 5);
        QCOMPARE(c.birthdayDay, 14);
        QCOMPARE(c.starred, true);
        QVERIFY(c.groupIds.contains(QStringLiteral("ms:F1")));
        QVERIFY(c.photoUrl.contains(QStringLiteral("graph.microsoft.com/v1.0/me/contacts/C1/photo/$value")));

        QVERIFY(!ContactsApiUtil::extractMicrosoftNextLink(raw).isEmpty());
        QVERIFY(ContactsApiUtil::extractMicrosoftNextLink("{\"@odata.nextLink\":\"https://evil.example/x\"}").isEmpty());
        QVERIFY(ContactsApiUtil::extractMicrosoftNextLink(
                    "{\"@odata.nextLink\":\"https://graph.microsoft.com:8443/v1.0/me/contacts?$skip=10\"}")
                    .isEmpty());
        QVERIFY(ContactsApiUtil::extractMicrosoftNextLink(
                    "{\"@odata.nextLink\":\"https://user@graph.microsoft.com/v1.0/me/contacts?$skip=10\"}")
                    .isEmpty());
        QVERIFY(ContactsApiUtil::extractMicrosoftNextLink(
                    "{\"@odata.nextLink\":\"https://graph.microsoft.com/v1.0/me/messages\"}")
                    .isEmpty());

        const auto folders = ContactsApiUtil::parseMicrosoftContactFoldersJson(
            "{\"value\":[{\"id\":\"F1\",\"displayName\":\"Work\"}]}");
        QCOMPARE(folders.size(), 1);
        QCOMPARE(folders[0].groupId, QStringLiteral("ms:F1"));
        QCOMPARE(folders[0].provider, ContactsApiUtil::ContactProvider::Microsoft);
    }

    void buildMicrosoftContactPayload()
    {
        ContactsApiUtil::ContactDetail d;
        d.provider = ContactsApiUtil::ContactProvider::Microsoft;
        d.givenName = QStringLiteral("Sam");
        d.familyName = QStringLiteral("Taylor");
        d.organization = QStringLiteral("KiwiCo");
        d.typedEmails = {{QStringLiteral("work"), QStringLiteral("sam@kiwico.nz")}};
        d.typedPhones = {{QStringLiteral("mobile"), QStringLiteral("021 111 222")},
                         {QStringLiteral("home"), QStringLiteral("09 333 444")},
                         {QStringLiteral("work"), QStringLiteral("09 555 666")}};
        d.typedAddresses = {{QStringLiteral("home"), QStringLiteral("10 Oak Rd"), QStringLiteral("Auckland"),
                             QString(), QStringLiteral("1010"), QStringLiteral("NZ"), QString()}};
        d.birthdayYear = 0;
        d.birthdayMonth = 5;
        d.birthdayDay = 14;
        d.notes = QStringLiteral("VIP");
        d.categories = {QStringLiteral("Work")};
        d.starred = true;

        const QJsonObject obj = QJsonDocument::fromJson(ContactsApiUtil::buildMicrosoftContactPayload(d)).object();
        QCOMPARE(obj.value(QStringLiteral("givenName")).toString(), QStringLiteral("Sam"));
        QCOMPARE(obj.value(QStringLiteral("surname")).toString(), QStringLiteral("Taylor"));
        QCOMPARE(obj.value(QStringLiteral("companyName")).toString(), QStringLiteral("KiwiCo"));
        QCOMPARE(obj.value(QStringLiteral("mobilePhone")).toString(), QStringLiteral("021 111 222"));
        QCOMPARE(obj.value(QStringLiteral("homePhones")).toArray().size(), 1);
        QCOMPARE(obj.value(QStringLiteral("businessPhones")).toArray().size(), 1);
        QCOMPARE(obj.value(QStringLiteral("birthday")).toString(), QStringLiteral("1604-05-14T00:00:00Z"));
        const QStringList cats = obj.value(QStringLiteral("categories")).toVariant().toStringList();
        QVERIFY(cats.contains(QStringLiteral("Work")));
        QVERIFY(cats.contains(QStringLiteral("Starred")));
    }

    void vcardSanitizationAndCaps()
    {
        ContactsApiUtil::ContactDetail c;
        c.name = QStringLiteral("Eve");
        c.typedPhones = {{QStringLiteral("mobile\r\nEMAIL:evil@x"), QStringLiteral("555-0100")}};
        c.imHandles = {{QStringLiteral("home;X=1"), QStringLiteral("xmpp\r\nNOTE:bad"), QStringLiteral("eve@example.com")}};
        const QByteArray vcf = ContactsVCardUtil::serializeVCards({c});
        QVERIFY(!vcf.contains("EMAIL:evil@x"));
        QVERIFY(!vcf.contains("NOTE:bad"));
        QVERIFY(!vcf.contains("X=1"));

        QByteArray manyCards;
        manyCards.reserve(1050 * 48);
        for (int i = 0; i < 1050; ++i)
        {
            manyCards += "BEGIN:VCARD\r\nVERSION:3.0\r\nFN:User ";
            manyCards += QByteArray::number(i);
            manyCards += "\r\nEND:VCARD\r\n";
        }
        QCOMPARE(ContactsVCardUtil::parseVCards(manyCards).size(), 1000);

        const QByteArray oversized(8 * 1024 * 1024 + 1, 'A');
        QVERIFY(ContactsVCardUtil::parseVCards(oversized).isEmpty());
    }

    void localOnMyMacCrudAndPersistence()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString storePath = dir.filePath(QStringLiteral("contacts-local.json"));

        ContactsClient c1;
        c1.setLocalStorePath(storePath);
        QVERIFY(c1.isEnabled());
        QVERIFY(c1.hasWriteScope());

        QString grpId;
        QObject::connect(&c1, &ContactsClient::groupCreated, [&grpId](const QString& id) { grpId = id; });
        c1.createGroup(QStringLiteral("Friends"), ContactsApiUtil::ContactProvider::Local);
        QVERIFY(ContactsApiUtil::isLocalId(grpId));

        ContactsApiUtil::ContactDetail d;
        d.provider = ContactsApiUtil::ContactProvider::Local;
        d.givenName = QStringLiteral("Ada");
        d.familyName = QStringLiteral("Lovelace");
        d.typedEmails = {{QStringLiteral("work"), QStringLiteral("ada@analytical.org")}};
        d.groupIds = {grpId};
        QString cid;
        c1.createContact(d, [&cid](const QString& id) { cid = id; });
        QVERIFY(ContactsApiUtil::isLocalId(cid));
        QVERIFY(c1.canWriteContact(cid));

        ContactsClient c2;
        c2.setLocalStorePath(storePath);
        QCOMPARE(c2.contacts().size(), 1);
        QCOMPARE(c2.contacts().first().name, QStringLiteral("Ada Lovelace"));

        c2.setContactStarred(cid, true);
        QVERIFY(c2.contacts().first().starred);

        ContactsApiUtil::ContactDetail updated = c2.contacts().first();
        updated.organization = QStringLiteral("Engines Ltd");
        c2.updateContact(updated);
        QCOMPARE(c2.contacts().first().organization, QStringLiteral("Engines Ltd"));

        c2.deleteContact(cid);
        QVERIFY(c2.contacts().isEmpty());
        c2.deleteGroup(grpId);
        QVERIFY(c2.groups().isEmpty());
    }
};

QTEST_MAIN(TestContactsApi)
#include "test-contacts-api.moc"
