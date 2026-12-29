// Pure geometry math for macOS Sequoia-style window tiling presets.

#pragma once

#include <QRect>
#include <QString>

// Computes the target frame geometry for `preset` inside `workarea`, using
// `currentGeo` for "center" and clamping `marginPx` to [0, 48].
// Returns an invalid QRect for an unknown preset or empty workarea.
QRect compute_tile_rect(const QString& preset, const QRect& workarea, const QRect& currentGeo, int marginPx);
