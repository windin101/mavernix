// Pure C++17 helpers for IPv4/IPv6 validation, subnet mask conversion,
// MAC address validation, and nmcli terse output parsing.

#pragma once

#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>

namespace NetworkIpUtils
{

struct StaticRoute
{
    QString destination;
    QString gateway;
    QString metric;
};

// Converts a CIDR prefix length (0..32) to dotted decimal mask, or "" if invalid.
QString prefixToSubnetMask(int prefix);

// Parses a CIDR prefix ("24" or "/24") or contiguous dotted IPv4 mask
// ("255.255.255.0") into 0..32, or -1 if invalid or non-contiguous.
int subnetMaskToPrefix(const QString& input);

// Strict dotted-quad IPv4 validation.
bool isValidIpv4(const QString& text);

// IPv6 address validation via QHostAddress.
bool isValidIpv6(const QString& text);

// IPv4 CIDR validation ("a.b.c.d/n" with n in 0..32).
bool isValidIpv4Cidr(const QString& cidr);

// Accepts empty (unset), NetworkManager keywords (permanent, preserve, random,
// stable), or 6 hex-byte pairs separated by ':'.
bool isValidMacAddress(const QString& text);

// Unescapes nmcli terse escaping (\:, \\, \,).
QString unescapeNmcliValue(const QString& raw);

// Parses `nmcli -t` key:value output, splitting on the first unescaped colon,
// stripping trailing [N] array suffixes, unescaping values, and skipping empty
// or "--" values.
QMap<QString, QStringList> parseNmcliTerseFields(const QString& output);

// Parses NetworkManager routes in either structured "{ ip = ..., nh = ..., mt = ... }"
// form or terse "dest gw [metric]" form.
QList<StaticRoute> parseNmcliRoutes(const QStringList& rawEntries);

// Formats routes for `nmcli connection modify <uuid> ipv4.routes <arg>`.
QString formatNmcliRoutesArg(const QList<StaticRoute>& routes);

// Human-readable IPv4 configuration method label matching macOS wording.
QString formatIpv4MethodLabel(const QString& method, bool hasManualAddress);

// Splits a comma-separated (or whitespace/comma-separated) value, trims entries,
// and drops empty strings and "--".
QStringList splitCsvTrimmed(const QString& value);

} // namespace NetworkIpUtils
