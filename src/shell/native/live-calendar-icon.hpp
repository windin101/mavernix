// Dynamic macOS-style Calendar Dock/Shell icon showing the live weekday and
// day number (image://live-calendar/<YYYY-MM-DD>).

#pragma once

#include <QDate>
#include <QImage>
#include <QQuickImageProvider>
#include <QString>

namespace LiveCalendarIcon
{

QDate parseDateId(const QString& id);
QImage render(const QDate& date, int side);

} // namespace LiveCalendarIcon

class LiveCalendarIconProvider : public QQuickImageProvider
{
  public:
    LiveCalendarIconProvider();
    QImage requestImage(const QString& id, QSize* size, const QSize& requestedSize) override;
};
