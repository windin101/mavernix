#include "network-ip-utils.hpp"

#include <QTest>

class TestNetworkIpUtils : public QObject
{
    Q_OBJECT

  private slots:
    void prefixToSubnetMaskValid()
    {
        QCOMPARE(NetworkIpUtils::prefixToSubnetMask(0), QStringLiteral("0.0.0.0"));
        QCOMPARE(NetworkIpUtils::prefixToSubnetMask(8), QStringLiteral("255.0.0.0"));
        QCOMPARE(NetworkIpUtils::prefixToSubnetMask(16), QStringLiteral("255.255.0.0"));
        QCOMPARE(NetworkIpUtils::prefixToSubnetMask(24), QStringLiteral("255.255.255.0"));
        QCOMPARE(NetworkIpUtils::prefixToSubnetMask(25), QStringLiteral("255.255.255.128"));
        QCOMPARE(NetworkIpUtils::prefixToSubnetMask(30), QStringLiteral("255.255.255.252"));
        QCOMPARE(NetworkIpUtils::prefixToSubnetMask(32), QStringLiteral("255.255.255.255"));
    }

    void prefixToSubnetMaskInvalid()
    {
        QCOMPARE(NetworkIpUtils::prefixToSubnetMask(-1), QString());
        QCOMPARE(NetworkIpUtils::prefixToSubnetMask(33), QString());
    }

    void subnetMaskToPrefixCases()
    {
        QCOMPARE(NetworkIpUtils::subnetMaskToPrefix(QStringLiteral("255.255.255.0")), 24);
        QCOMPARE(NetworkIpUtils::subnetMaskToPrefix(QStringLiteral("0.0.0.0")), 0);
        QCOMPARE(NetworkIpUtils::subnetMaskToPrefix(QStringLiteral("255.255.255.255")), 32);
        QCOMPARE(NetworkIpUtils::subnetMaskToPrefix(QStringLiteral("255.255.255.128")), 25);
        QCOMPARE(NetworkIpUtils::subnetMaskToPrefix(QStringLiteral("24")), 24);
        QCOMPARE(NetworkIpUtils::subnetMaskToPrefix(QStringLiteral("/16")), 16);
        QCOMPARE(NetworkIpUtils::subnetMaskToPrefix(QStringLiteral(" /0 ")), 0);

        // Non-contiguous or invalid masks.
        QCOMPARE(NetworkIpUtils::subnetMaskToPrefix(QStringLiteral("255.0.255.0")), -1);
        QCOMPARE(NetworkIpUtils::subnetMaskToPrefix(QStringLiteral("255.255.255.1")), -1);
        QCOMPARE(NetworkIpUtils::subnetMaskToPrefix(QStringLiteral("/33")), -1);
        QCOMPARE(NetworkIpUtils::subnetMaskToPrefix(QStringLiteral("-1")), -1);
        QCOMPARE(NetworkIpUtils::subnetMaskToPrefix(QStringLiteral("abc")), -1);
        QCOMPARE(NetworkIpUtils::subnetMaskToPrefix(QString()), -1);
    }

    void ipAndMacValidation()
    {
        QVERIFY(NetworkIpUtils::isValidIpv4(QStringLiteral("192.168.0.229")));
        QVERIFY(NetworkIpUtils::isValidIpv4(QStringLiteral("10.0.0.1")));
        QVERIFY(!NetworkIpUtils::isValidIpv4(QStringLiteral("192.168.0.256")));
        QVERIFY(!NetworkIpUtils::isValidIpv4(QStringLiteral("192.168.1")));
        QVERIFY(!NetworkIpUtils::isValidIpv4(QStringLiteral("12345")));
        QVERIFY(!NetworkIpUtils::isValidIpv4(QStringLiteral("fd00::1")));

        QVERIFY(NetworkIpUtils::isValidIpv6(QStringLiteral("fd50:de85:4df3:43bf:a2ad:9fff:fe1c:b8a5")));
        QVERIFY(NetworkIpUtils::isValidIpv6(QStringLiteral("fe80::1")));
        QVERIFY(NetworkIpUtils::isValidIpv6(QStringLiteral("::1")));
        QVERIFY(!NetworkIpUtils::isValidIpv6(QStringLiteral("192.168.0.1")));
        QVERIFY(!NetworkIpUtils::isValidIpv6(QStringLiteral("not-an-ip")));

        QVERIFY(NetworkIpUtils::isValidIpv4Cidr(QStringLiteral("10.20.0.0/16")));
        QVERIFY(NetworkIpUtils::isValidIpv4Cidr(QStringLiteral("0.0.0.0/0")));
        QVERIFY(!NetworkIpUtils::isValidIpv4Cidr(QStringLiteral("10.20.0.0/33")));
        QVERIFY(!NetworkIpUtils::isValidIpv4Cidr(QStringLiteral("10.20.0.0")));

        QVERIFY(NetworkIpUtils::isValidMacAddress(QString()));
        QVERIFY(NetworkIpUtils::isValidMacAddress(QStringLiteral("permanent")));
        QVERIFY(NetworkIpUtils::isValidMacAddress(QStringLiteral("RANDOM")));
        QVERIFY(NetworkIpUtils::isValidMacAddress(QStringLiteral("a0:ad:9f:1c:b8:a5")));
        QVERIFY(!NetworkIpUtils::isValidMacAddress(QStringLiteral("a0:ad:9f:1c:b8")));
        QVERIFY(!NetworkIpUtils::isValidMacAddress(QStringLiteral("zz:ad:9f:1c:b8:a5")));
    }

    void unescapeNmcliValueCases()
    {
        QCOMPARE(NetworkIpUtils::unescapeNmcliValue(QStringLiteral("fd50\\:de85\\::1/64")),
            QStringLiteral("fd50:de85::1/64"));
        QCOMPARE(NetworkIpUtils::unescapeNmcliValue(QStringLiteral("a\\,b\\\\c")), QStringLiteral("a,b\\c"));
        QCOMPARE(NetworkIpUtils::unescapeNmcliValue(QStringLiteral("trailing\\")), QStringLiteral("trailing\\"));
    }

    void parseNmcliTerseFieldsRealistic()
    {
        const QString sample = QStringLiteral(
            "ipv4.method:auto\n"
            "ipv4.addresses:\n"
            "ipv4.gateway:--\n"
            "IP4.ADDRESS[1]:192.168.0.229/24\n"
            "IP4.GATEWAY:192.168.0.1\n"
            "IP4.DNS[1]:192.168.0.14\n"
            "IP4.DNS[2]:192.168.0.61\n"
            "IP4.DOMAIN[1]:localdomain\n"
            "IP6.ADDRESS[1]:fd50\\:de85\\:4df3\\:43bf\\:a2ad\\:9fff\\:fe1c\\:b8a5/64\n"
            "IP6.ADDRESS[2]:fe80\\:\\:1/64\n"
            "proxy.pac-url:http\\://proxy.local/proxy.pac\n");

        const auto fields = NetworkIpUtils::parseNmcliTerseFields(sample);
        QCOMPARE(fields.value(QStringLiteral("ipv4.method")), QStringList{QStringLiteral("auto")});
        QVERIFY(!fields.contains(QStringLiteral("ipv4.addresses")));
        QVERIFY(!fields.contains(QStringLiteral("ipv4.gateway")));
        QCOMPARE(fields.value(QStringLiteral("IP4.ADDRESS")), QStringList{QStringLiteral("192.168.0.229/24")});
        QCOMPARE(fields.value(QStringLiteral("IP4.GATEWAY")), QStringList{QStringLiteral("192.168.0.1")});
        QCOMPARE(fields.value(QStringLiteral("IP4.DNS")),
            (QStringList{QStringLiteral("192.168.0.14"), QStringLiteral("192.168.0.61")}));
        QCOMPARE(fields.value(QStringLiteral("IP4.DOMAIN")), QStringList{QStringLiteral("localdomain")});
        QCOMPARE(fields.value(QStringLiteral("IP6.ADDRESS")),
            (QStringList{QStringLiteral("fd50:de85:4df3:43bf:a2ad:9fff:fe1c:b8a5/64"), QStringLiteral("fe80::1/64")}));
        QCOMPARE(fields.value(QStringLiteral("proxy.pac-url")), QStringList{QStringLiteral("http://proxy.local/proxy.pac")});
    }

    void routesParsingAndFormatting()
    {
        const QStringList structured{
            QStringLiteral("{ ip = 10.0.0.0/8, nh = 192.168.0.1, mt = 100 }, { ip = 172.16.0.0/12, nh = 192.168.0.2 }")
        };
        const auto parsedStructured = NetworkIpUtils::parseNmcliRoutes(structured);
        QCOMPARE(parsedStructured.size(), 2);
        QCOMPARE(parsedStructured[0].destination, QStringLiteral("10.0.0.0/8"));
        QCOMPARE(parsedStructured[0].gateway, QStringLiteral("192.168.0.1"));
        QCOMPARE(parsedStructured[0].metric, QStringLiteral("100"));
        QCOMPARE(parsedStructured[1].destination, QStringLiteral("172.16.0.0/12"));
        QCOMPARE(parsedStructured[1].gateway, QStringLiteral("192.168.0.2"));
        QCOMPARE(parsedStructured[1].metric, QString());

        const QStringList terse{QStringLiteral("10.20.0.0/16 192.168.0.1 200, 10.30.0.0/16 192.168.0.2")};
        const auto parsedTerse = NetworkIpUtils::parseNmcliRoutes(terse);
        QCOMPARE(parsedTerse.size(), 2);
        QCOMPARE(parsedTerse[0].destination, QStringLiteral("10.20.0.0/16"));
        QCOMPARE(parsedTerse[0].metric, QStringLiteral("200"));
        QCOMPARE(parsedTerse[1].gateway, QStringLiteral("192.168.0.2"));

        QCOMPARE(NetworkIpUtils::formatNmcliRoutesArg(parsedStructured),
            QStringLiteral("10.0.0.0/8 192.168.0.1 100, 172.16.0.0/12 192.168.0.2"));
        QCOMPARE(NetworkIpUtils::formatNmcliRoutesArg({}), QString());
    }

    void formatIpv4MethodLabels()
    {
        QCOMPARE(NetworkIpUtils::formatIpv4MethodLabel(QStringLiteral("auto"), false), QStringLiteral("Using DHCP"));
        QCOMPARE(NetworkIpUtils::formatIpv4MethodLabel(QStringLiteral("auto"), true),
            QStringLiteral("Using DHCP with Manual Address"));
        QCOMPARE(NetworkIpUtils::formatIpv4MethodLabel(QStringLiteral("manual"), true), QStringLiteral("Manually"));
        QCOMPARE(
            NetworkIpUtils::formatIpv4MethodLabel(QStringLiteral("link-local"), false), QStringLiteral("Link-Local Only"));
        QCOMPARE(NetworkIpUtils::formatIpv4MethodLabel(QStringLiteral("disabled"), false), QStringLiteral("Off"));
        QCOMPARE(NetworkIpUtils::formatIpv4MethodLabel(QStringLiteral("shared"), false),
            QStringLiteral("Shared to Other Computers"));
    }
};

QTEST_MAIN(TestNetworkIpUtils)
#include "test-network-ip-utils.moc"
