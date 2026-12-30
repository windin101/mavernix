#include "live-calendar-icon.hpp"

#include <QColor>
#include <QFont>
#include <QLinearGradient>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QRectF>
#include <QRegularExpression>

#include <algorithm>

namespace LiveCalendarIcon
{

QDate parseDateId(const QString& id)
{
    static const QRegularExpression kIsoDateRe(QStringLiteral("(\\d{4}-\\d{2}-\\d{2})"));
    const QRegularExpressionMatch match = kIsoDateRe.match(id);
    if (match.hasMatch())
    {
        const QDate parsed = QDate::fromString(match.captured(1), QStringLiteral("yyyy-MM-dd"));
        if (parsed.isValid())
        {
            return parsed;
        }
    }
    const QDate fallback = QDate::fromString(id.trimmed().left(10), QStringLiteral("yyyy-MM-dd"));
    return fallback.isValid() ? fallback : QDate::currentDate();
}

QImage render(const QDate& date, int side)
{
    const QDate effectiveDate = date.isValid() ? date : QDate::currentDate();
    const int clampedSide = (side <= 0) ? 128 : std::clamp(side, 16, 512);

    QImage img(clampedSide, clampedSide, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);

    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);

    const double s = static_cast<double>(clampedSide);
    const double inset = s * 0.08;
    const QRectF card(inset, inset, s - 2.0 * inset, s - 2.0 * inset);
    const double radius = card.width() * 0.225;

    // Subtle macOS-style drop shadow underneath the squircle.
    QPainterPath shadowPath;
    shadowPath.addRoundedRect(card.translated(0.0, s * 0.015), radius, radius);
    p.fillPath(shadowPath, QColor(0, 0, 0, 46));

    QPainterPath cardPath;
    cardPath.addRoundedRect(card, radius, radius);

    p.save();
    p.setClipPath(cardPath);

    // Crisp white paper body gradient.
    QLinearGradient bodyGrad(card.topLeft(), card.bottomLeft());
    bodyGrad.setColorAt(0.0, QColor(0xFF, 0xFF, 0xFF));
    bodyGrad.setColorAt(1.0, QColor(0xF2, 0xF3, 0xF5));
    p.fillRect(card, bodyGrad);

    // Red top header band.
    const double headerH = card.height() * 0.30;
    const QRectF headerRect(card.left(), card.top(), card.width(), headerH);
    QLinearGradient headerGrad(headerRect.topLeft(), headerRect.bottomLeft());
    headerGrad.setColorAt(0.0, QColor(0xFF, 0x45, 0x3A));
    headerGrad.setColorAt(1.0, QColor(0xE0, 0x24, 0x1A));
    p.fillRect(headerRect, headerGrad);

    // Hairline divider between red header and white body.
    p.fillRect(QRectF(card.left(), headerRect.bottom() - std::max(0.5, s / 160.0), card.width(),
                      std::max(0.75, s / 128.0)),
               QColor(0, 0, 0, 28));

    // Uppercase 3-letter weekday in header.
    const QString weekday = QLocale::c().toString(effectiveDate, QStringLiteral("ddd")).toUpper();
    QFont weekdayFont(QStringLiteral("Sans Serif"));
    weekdayFont.setPixelSize(std::max(6, qRound(headerH * 0.56)));
    weekdayFont.setWeight(QFont::Bold);
    weekdayFont.setLetterSpacing(QFont::PercentageSpacing, 106.0);
    p.setFont(weekdayFont);
    p.setPen(Qt::white);
    p.drawText(headerRect.adjusted(0.0, s * 0.008, 0.0, 0.0), Qt::AlignCenter, weekday);

    // Large day number centered in white body (optically nudged slightly upward).
    const double bodyH = card.height() - headerH;
    const QRectF bodyRect(card.left(), headerRect.bottom(), card.width(), bodyH);
    QFont dayFont(QStringLiteral("Sans Serif"));
    dayFont.setPixelSize(std::max(9, qRound(bodyH * 0.72)));
    dayFont.setWeight(QFont::Bold);
    p.setFont(dayFont);
    p.setPen(QColor(0x1D, 0x1D, 0x1F));
    p.drawText(bodyRect.adjusted(0.0, -bodyH * 0.06, 0.0, -bodyH * 0.06), Qt::AlignCenter,
               QString::number(effectiveDate.day()));

    p.restore();

    // Unclipped crisp hairline border so the white card reads on light wallpapers.
    QPen borderPen(QColor(0, 0, 0, 36));
    borderPen.setWidthF(std::max(1.0, s / 96.0));
    p.setPen(borderPen);
    p.setBrush(Qt::NoBrush);
    p.drawPath(cardPath);

    return img;
}

} // namespace LiveCalendarIcon

LiveCalendarIconProvider::LiveCalendarIconProvider() : QQuickImageProvider(QQuickImageProvider::Image)
{
}

QImage LiveCalendarIconProvider::requestImage(const QString& id, QSize* size, const QSize& requestedSize)
{
    const int side = qMax(requestedSize.width(), requestedSize.height());
    const QImage img = LiveCalendarIcon::render(LiveCalendarIcon::parseDateId(id), side > 0 ? side : 128);
    if (size != nullptr)
    {
        *size = img.size();
    }
    return img;
}
