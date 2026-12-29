#include <QtTest>

#include "clock-format.hpp"

class TestClockFormat : public QObject
{
    Q_OBJECT

  private slots:
    void parsesPlainDefault()
    {
        const ClockFormatOptions opts = parse_clock_format(QStringLiteral("HH:mm"));
        QCOMPARE(opts.use24Hour, true);
        QCOMPARE(opts.showSeconds, false);
        QCOMPARE(opts.showDayOfWeek, false);
        QCOMPARE(opts.showDate, false);
        QCOMPARE(build_clock_format(opts), QStringLiteral("HH:mm"));
    }

    void parsesMojaveDefault()
    {
        const ClockFormatOptions opts = parse_clock_format(QStringLiteral("ddd h:mm AP"));
        QCOMPARE(opts.use24Hour, false);
        QCOMPARE(opts.showSeconds, false);
        QCOMPARE(opts.showDayOfWeek, true);
        QCOMPARE(opts.showDate, false);
        QCOMPARE(build_clock_format(opts), QStringLiteral("ddd h:mm AP"));
    }

    void roundTripsAllCombinations()
    {
        for (const bool use24 : {false, true})
        {
            for (const bool seconds : {false, true})
            {
                for (const bool dow : {false, true})
                {
                    for (const bool date : {false, true})
                    {
                        const ClockFormatOptions expected{use24, seconds, dow, date};
                        const QString built = build_clock_format(expected);
                        const ClockFormatOptions parsed = parse_clock_format(built);
                        QCOMPARE(parsed, expected);
                    }
                }
            }
        }
    }

    void buildsFullFormat()
    {
        QCOMPARE(build_clock_format({true, true, true, true}), QStringLiteral("ddd d MMM HH:mm:ss"));
        QCOMPARE(build_clock_format({false, true, false, true}), QStringLiteral("d MMM h:mm:ss AP"));
    }

    void ignoresQuotedLetters()
    {
        const ClockFormatOptions opts = parse_clock_format(QStringLiteral("HH:mm 'days'"));
        QCOMPARE(opts.showDayOfWeek, false);
        QCOMPARE(opts.showDate, false);
        QCOMPARE(opts.showSeconds, false);
        QCOMPARE(opts.use24Hour, true);
    }

    void togglesSecondsCleanly()
    {
        ClockFormatOptions opts = parse_clock_format(QStringLiteral("HH:mm"));
        opts.showSeconds = true;
        QCOMPARE(build_clock_format(opts), QStringLiteral("HH:mm:ss"));
        opts.showSeconds = false;
        QCOMPARE(build_clock_format(opts), QStringLiteral("HH:mm"));

        ClockFormatOptions mojave = parse_clock_format(QStringLiteral("ddd h:mm AP"));
        mojave.showSeconds = true;
        QCOMPARE(build_clock_format(mojave), QStringLiteral("ddd h:mm:ss AP"));
    }
};

QTEST_GUILESS_MAIN(TestClockFormat)
#include "test-clock-format.moc"
