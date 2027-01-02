// Optional Liquid Glass specular bevel rim and top refraction sheen driven by
// [materials.glass] in theme.toml and user appearance preferences. Renders
// nothing on classic/flat eras or when Reduce Transparency is enabled.

import QtQuick
import "ThemeValues.js" as ThemeValues

Item {
    id: rim

    required property var settings
    property var choices: null
    property real radius: 12
    property bool active: true

    readonly property var glass: settings?.theme?.materials?.glass ?? null
    readonly property bool reduced: choices?.value("appearance", "reduce_transparency") === true
    readonly property var glassPref: choices?.value("appearance", "glass_opacity")
    readonly property bool hasGlassPref: typeof glassPref === "number" && !isNaN(glassPref)
    readonly property real refractionBoost: hasGlassPref ? (1.0 + (1.0 - Math.max(0.15, Math.min(1.0, glassPref))) * 0.45) : 1.0

    visible: active && (glass?.enabled === true) && !reduced
    enabled: false

    readonly property real rimWidth: Math.max(1, Math.min(3, glass?.specular_rim_width ?? 1))
    readonly property color rimColor: ThemeValues.color(glass?.specular_rim_color ?? "#ffffff66")
    readonly property color topHighlight: ThemeValues.color(glass?.top_highlight_color ?? "#ffffff55")
    readonly property color bottomColor: ThemeValues.color(glass?.bottom_rim_color ?? "#00000022")
    readonly property color refractionColor: ThemeValues.color(glass?.refraction_tint ?? "#ffffff18")
    readonly property real refractionAlpha: Math.max(0, Math.min(0.6, (glass?.refraction_opacity ?? 0) * refractionBoost))

    // Subtle vertical refraction sheen across the upper 42%.
    Rectangle {
        visible: rim.refractionAlpha > 0.005
        anchors.fill: parent
        radius: rim.radius
        gradient: Gradient {
            GradientStop {
                position: 0.0
                color: Qt.rgba(rim.refractionColor.r, rim.refractionColor.g, rim.refractionColor.b, rim.refractionAlpha)
            }
            GradientStop {
                position: 0.42
                color: Qt.rgba(rim.refractionColor.r, rim.refractionColor.g, rim.refractionColor.b, 0.0)
            }
            GradientStop {
                position: 1.0
                color: "transparent"
            }
        }
    }

    // Specular outer rim bevel.
    Rectangle {
        anchors.fill: parent
        radius: rim.radius
        color: "transparent"
        border.width: rim.rimWidth
        border.color: rim.rimColor
    }

    // Crisp top specular hairline.
    Rectangle {
        visible: rim.width > 2 * rim.radius + 4
        x: rim.radius
        y: 0
        width: Math.max(0, rim.width - 2 * rim.radius)
        height: 1
        color: rim.topHighlight
    }

    // Soft bottom edge shadow line.
    Rectangle {
        visible: rim.width > 2 * rim.radius + 4
        x: rim.radius
        y: Math.max(0, rim.height - 1)
        width: Math.max(0, rim.width - 2 * rim.radius)
        height: 1
        color: rim.bottomColor
    }
}
