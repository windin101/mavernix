// Parsing and building the panel's clock format string (`[panel] clock_format`).

#pragma once

#include <QString>

struct ClockFormatOptions
{
    bool use24Hour = true;
    bool showSeconds = false;
    bool showDayOfWeek = false;
    bool showDate = false;

    bool operator==(const ClockFormatOptions& other) const
    {
        return use24Hour == other.use24Hour && showSeconds == other.showSeconds &&
               showDayOfWeek == other.showDayOfWeek && showDate == other.showDate;
    }
};

ClockFormatOptions parse_clock_format(const QString& format);
QString build_clock_format(const ClockFormatOptions& options);
