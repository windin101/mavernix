#include "clock-format.hpp"

#include <QRegularExpression>
#include <QStringList>

ClockFormatOptions parse_clock_format(const QString& format)
{
    // Strip single-quoted literal text so letters like 'd' or 's' aren't misread.
    QString unquoted = format;
    unquoted.remove(QRegularExpression(QStringLiteral("'[^']*'")));

    ClockFormatOptions options;
    options.use24Hour = !unquoted.contains(QLatin1String("AP"), Qt::CaseInsensitive);
    options.showSeconds = unquoted.contains(QRegularExpression(QStringLiteral(":ss?\\b")));
    options.showDayOfWeek = unquoted.contains(QRegularExpression(QStringLiteral("\\bddd{1,2}\\b")));

    // Remove day-of-week tokens before checking for numeric day-of-month ("d" / "dd").
    QString withoutDayOfWeek = unquoted;
    withoutDayOfWeek.remove(QRegularExpression(QStringLiteral("\\bddd{1,2}\\b")));
    options.showDate = withoutDayOfWeek.contains(QRegularExpression(QStringLiteral("\\bMMM{0,2}\\b"))) ||
                       withoutDayOfWeek.contains(QRegularExpression(QStringLiteral("\\bd{1,2}\\b")));
    return options;
}

QString build_clock_format(const ClockFormatOptions& options)
{
    QStringList parts;
    if (options.showDayOfWeek)
    {
        parts << QStringLiteral("ddd");
    }
    if (options.showDate)
    {
        parts << QStringLiteral("d MMM");
    }

    QString time = options.use24Hour ? QStringLiteral("HH:mm") : QStringLiteral("h:mm");
    if (options.showSeconds)
    {
        time += QStringLiteral(":ss");
    }
    if (!options.use24Hour)
    {
        time += QStringLiteral(" AP");
    }
    parts << time;

    return parts.join(QLatin1Char(' '));
}
