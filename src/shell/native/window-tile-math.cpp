#include "window-tile-math.hpp"

QRect compute_tile_rect(const QString& preset, const QRect& workarea, const QRect& currentGeo, int marginPx)
{
    if (!workarea.isValid() || workarea.width() <= 0 || workarea.height() <= 0)
    {
        return QRect();
    }

    const int m = qBound(0, marginPx, 48);
    const int wx = workarea.x();
    const int wy = workarea.y();
    const int ww = workarea.width();
    const int wh = workarea.height();

    const int fullW = qMax(1, ww - 2 * m);
    const int fullH = qMax(1, wh - 2 * m);
    const int halfW = qMax(1, (ww - 3 * m) / 2);
    const int rightW = qMax(1, ww - 3 * m - halfW);
    const int halfH = qMax(1, (wh - 3 * m) / 2);
    const int bottomH = qMax(1, wh - 3 * m - halfH);

    if (preset == QLatin1String("fill"))
    {
        return QRect(wx + m, wy + m, fullW, fullH);
    }
    if (preset == QLatin1String("center"))
    {
        const int cw = currentGeo.isValid() ? qBound(1, currentGeo.width(), fullW) : qMax(1, fullW * 2 / 3);
        const int ch = currentGeo.isValid() ? qBound(1, currentGeo.height(), fullH) : qMax(1, fullH * 2 / 3);
        return QRect(wx + (ww - cw) / 2, wy + (wh - ch) / 2, cw, ch);
    }
    if (preset == QLatin1String("left"))
    {
        return QRect(wx + m, wy + m, halfW, fullH);
    }
    if (preset == QLatin1String("right"))
    {
        return QRect(wx + 2 * m + halfW, wy + m, rightW, fullH);
    }
    if (preset == QLatin1String("top"))
    {
        return QRect(wx + m, wy + m, fullW, halfH);
    }
    if (preset == QLatin1String("bottom"))
    {
        return QRect(wx + m, wy + 2 * m + halfH, fullW, bottomH);
    }
    if (preset == QLatin1String("top_left"))
    {
        return QRect(wx + m, wy + m, halfW, halfH);
    }
    if (preset == QLatin1String("top_right"))
    {
        return QRect(wx + 2 * m + halfW, wy + m, rightW, halfH);
    }
    if (preset == QLatin1String("bottom_left"))
    {
        return QRect(wx + m, wy + 2 * m + halfH, halfW, bottomH);
    }
    if (preset == QLatin1String("bottom_right"))
    {
        return QRect(wx + 2 * m + halfW, wy + 2 * m + halfH, rightW, bottomH);
    }

    return QRect();
}
