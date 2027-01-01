#pragma once

#include <QSize>
#include <QString>

class QWidget;

namespace MavernixWindowState
{

struct WindowGeometryState
{
    int width = 0;
    int height = 0;
    bool maximized = false;
    bool found = false;
};

QString defaultWindowStatePath();

WindowGeometryState loadWindowState(const QString& appKey, const QString& pathOverride = {});

bool saveWindowState(const QString& appKey, int width, int height, bool maximized,
                     const QString& pathOverride = {});

QSize clampWindowSize(QSize desired, QSize minimum, QSize available);

// Must be called after setMinimumSize(...) and before show().
// Restores saved size (clamped to screen available geometry) and maximized state,
// then attaches a child event filter that debounces saves on resize/state change
// and flushes immediately on close.
void restoreAndAttachWindowState(QWidget* window, const QString& appKey, QSize defaultSize,
                                 const QString& pathOverride = {});

} // namespace MavernixWindowState
