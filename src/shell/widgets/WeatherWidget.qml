// Weather widget backed by Open-Meteo (Small / Medium / Large).
// Never hardcodes a location; shows a "Set Location…" prompt until configured.

import QtQuick
import "WeatherCodes.js" as WeatherCodes
import "WidgetLayout.js" as WidgetLayout

Item {
    id: weatherRoot

    property string size: "medium"
    property bool isDark: true
    property color accentColor: "#0a84ff"
    property bool dimmed: false
    property var config: ({})
    property var fonts: ({})
    property bool previewMode: false
    property var requestConfigure: null

    readonly property bool isSmall: size === "small"
    readonly property bool isMedium: size === "medium"
    readonly property bool isLarge: size === "large"
    readonly property string family: fonts?.interface?.family ?? "sans-serif"

    readonly property string locationName: config?.locationName ?? (previewMode ? "Cupertino" : "")
    readonly property bool hasLocation: previewMode || (
        config?.latitude !== undefined && config?.longitude !== undefined &&
        !isNaN(Number(config.latitude)) && !isNaN(Number(config.longitude))
    )
    readonly property bool useFahrenheit: (config?.unit ?? "C") === "F"
    readonly property string coordKey: hasLocation
        ? (previewMode ? "preview" : (String(config.latitude) + "," + String(config.longitude)))
        : ""

    property bool loading: false
    property string errorText: ""
    property var currentData: previewMode ? ({
        temperature: 21,
        apparent: 20,
        humidity: 54,
        windSpeed: 12,
        code: 1,
        isDay: true
    }) : null
    property var dailyForecast: previewMode ? [
        { day: "Today", code: 1, max: 22, min: 14 },
        { day: "Thu", code: 2, max: 20, min: 13 },
        { day: "Fri", code: 61, max: 17, min: 12 },
        { day: "Sat", code: 0, max: 23, min: 14 },
        { day: "Sun", code: 1, max: 24, min: 15 }
    ] : []

    readonly property var sky: currentData
        ? WeatherCodes.describeCode(currentData.code, currentData.isDay)
        : ({ label: "Weather", icon: "🌤️", tintTop: "#3a7bd5", tintBottom: "#67b2f5" })

    readonly property color fgPrimary: "#ffffff"
    readonly property color fgSecondary: Qt.rgba(1, 1, 1, 0.80)
    readonly property color unconfiguredPrimary: isDark ? "#f5f5f7" : "#1d1d1f"
    readonly property color unconfiguredSecondary: isDark ? "#b8b8be" : "#5e5e64"

    onCoordKeyChanged: {
        if (!previewMode && hasLocation) {
            fetchWeather()
        } else if (!previewMode) {
            currentData = null
            dailyForecast = []
            errorText = ""
        }
    }

    Component.onCompleted: {
        if (!previewMode && hasLocation) {
            fetchWeather()
        }
    }

    Timer {
        interval: 1200000 // 20 minutes
        repeat: true
        running: !weatherRoot.previewMode && weatherRoot.hasLocation
        onTriggered: weatherRoot.fetchWeather()
    }

    function fetchWeather() {
        if (previewMode || !hasLocation) {
            return
        }
        loading = true
        errorText = ""
        const lat = Number(config.latitude).toFixed(4)
        const lon = Number(config.longitude).toFixed(4)
        const url = "https://api.open-meteo.com/v1/forecast"
            + "?latitude=" + lat
            + "&longitude=" + lon
            + "&current=temperature_2m,apparent_temperature,relative_humidity_2m,weather_code,wind_speed_10m,is_day"
            + "&daily=weather_code,temperature_2m_max,temperature_2m_min"
            + "&timezone=auto&forecast_days=5"

        const xhr = new XMLHttpRequest()
        xhr.open("GET", url)
        xhr.onreadystatechange = function () {
            if (xhr.readyState !== XMLHttpRequest.DONE) {
                return
            }
            weatherRoot.loading = false
            if (xhr.status !== 200) {
                weatherRoot.errorText = "Offline"
                return
            }
            try {
                const json = JSON.parse(xhr.responseText)
                const cur = json.current
                if (cur) {
                    weatherRoot.currentData = {
                        temperature: cur.temperature_2m,
                        apparent: cur.apparent_temperature,
                        humidity: cur.relative_humidity_2m,
                        windSpeed: cur.wind_speed_10m,
                        code: cur.weather_code,
                        isDay: cur.is_day !== 0
                    }
                }
                const daily = json.daily
                const list = []
                if (daily && Array.isArray(daily.time)) {
                    for (let i = 0; i < Math.min(5, daily.time.length); i++) {
                        list.push({
                            day: i === 0 ? "Today" : WeatherCodes.shortDayName(daily.time[i]),
                            code: daily.weather_code ? daily.weather_code[i] : 0,
                            max: daily.temperature_2m_max ? daily.temperature_2m_max[i] : null,
                            min: daily.temperature_2m_min ? daily.temperature_2m_min[i] : null
                        })
                    }
                }
                weatherRoot.dailyForecast = list
            } catch (e) {
                weatherRoot.errorText = "Parse error"
            }
        }
        xhr.send()
    }

    // Subtle sky gradient wash matching current conditions.
    Rectangle {
        visible: weatherRoot.hasLocation
        anchors.fill: parent
        radius: WidgetLayout.CORNER_RADIUS
        opacity: weatherRoot.dimmed ? 0.16 : 0.62
        Behavior on opacity { NumberAnimation { duration: 220 } }
        gradient: Gradient {
            GradientStop { position: 0.0; color: weatherRoot.sky.tintTop }
            GradientStop { position: 1.0; color: weatherRoot.sky.tintBottom }
        }
    }

    // Unconfigured prompt.
    Column {
        visible: !weatherRoot.hasLocation
        anchors.centerIn: parent
        width: parent.width - 28
        spacing: 8

        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "🌤️"
            font.pixelSize: 28
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "Weather"
            color: weatherRoot.unconfiguredPrimary
            font.family: weatherRoot.family
            font.pixelSize: 14
            font.bold: true
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            text: "Choose a city for live conditions"
            color: weatherRoot.unconfiguredSecondary
            font.family: weatherRoot.family
            font.pixelSize: 11
        }
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            width: setLocLabel.implicitWidth + 24
            height: 26
            radius: 13
            color: weatherRoot.accentColor

            Text {
                id: setLocLabel
                anchors.centerIn: parent
                text: "Set Location…"
                color: "#ffffff"
                font.family: weatherRoot.family
                font.pixelSize: 11
                font.bold: true
            }
            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.LeftButton
                cursorShape: Qt.PointingHandCursor
                onClicked: {
                    if (weatherRoot.requestConfigure) {
                        weatherRoot.requestConfigure()
                    }
                }
            }
        }
    }

    // Refresh button (top-right, subtle).
    Rectangle {
        visible: weatherRoot.hasLocation && !weatherRoot.previewMode
        anchors.top: parent.top
        anchors.right: parent.right
        anchors.topMargin: 10
        anchors.rightMargin: 10
        width: 22
        height: 22
        radius: 11
        color: refreshArea.containsMouse ? Qt.rgba(1, 1, 1, 0.24) : Qt.rgba(1, 1, 1, 0.10)
        z: 2

        Text {
            anchors.centerIn: parent
            text: weatherRoot.loading ? "…" : "↻"
            color: weatherRoot.fgPrimary
            font.family: weatherRoot.family
            font.pixelSize: 12
        }
        MouseArea {
            id: refreshArea
            anchors.fill: parent
            hoverEnabled: true
            acceptedButtons: Qt.LeftButton
            cursorShape: Qt.PointingHandCursor
            onClicked: weatherRoot.fetchWeather()
        }
    }

    // Small layout.
    Column {
        visible: weatherRoot.hasLocation && weatherRoot.isSmall
        anchors.fill: parent
        anchors.margins: 15
        spacing: 2

        Text {
            width: parent.width - 22
            elide: Text.ElideRight
            text: weatherRoot.locationName || "Weather"
            color: weatherRoot.fgPrimary
            font.family: weatherRoot.family
            font.pixelSize: 13
            font.bold: true
        }
        Text {
            text: weatherRoot.currentData
                ? WeatherCodes.formatTemp(weatherRoot.currentData.temperature, weatherRoot.useFahrenheit)
                : (weatherRoot.errorText || "—")
            color: weatherRoot.fgPrimary
            font.family: weatherRoot.family
            font.pixelSize: 40
            font.weight: Font.Light
        }
        Item { width: 1; height: 22 }
        Text {
            text: weatherRoot.sky.icon + " " + weatherRoot.sky.label
            color: weatherRoot.fgPrimary
            font.family: weatherRoot.family
            font.pixelSize: 12
            font.bold: true
            width: parent.width
            elide: Text.ElideRight
        }
        Text {
            visible: weatherRoot.dailyForecast.length > 0
            text: weatherRoot.dailyForecast.length > 0
                ? ("H:" + WeatherCodes.formatTemp(weatherRoot.dailyForecast[0].max, weatherRoot.useFahrenheit)
                   + "  L:" + WeatherCodes.formatTemp(weatherRoot.dailyForecast[0].min, weatherRoot.useFahrenheit))
                : ""
            color: weatherRoot.fgSecondary
            font.family: weatherRoot.family
            font.pixelSize: 11
        }
    }

    // Medium layout.
    Column {
        visible: weatherRoot.hasLocation && weatherRoot.isMedium
        anchors.fill: parent
        anchors.margins: 16
        spacing: 12

        Row {
            width: parent.width
            spacing: 10

            Column {
                width: Math.round(parent.width * 0.56)
                spacing: 1
                Text {
                    width: parent.width
                    elide: Text.ElideRight
                    text: weatherRoot.locationName || "Weather"
                    color: weatherRoot.fgPrimary
                    font.family: weatherRoot.family
                    font.pixelSize: 13
                    font.bold: true
                }
                Text {
                    text: weatherRoot.currentData
                        ? WeatherCodes.formatTemp(weatherRoot.currentData.temperature, weatherRoot.useFahrenheit)
                        : (weatherRoot.errorText || "—")
                    color: weatherRoot.fgPrimary
                    font.family: weatherRoot.family
                    font.pixelSize: 36
                    font.weight: Font.Light
                }
            }

            Column {
                width: Math.round(parent.width * 0.44) - 24
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Text {
                    width: parent.width
                    horizontalAlignment: Text.AlignRight
                    text: weatherRoot.sky.icon + " " + weatherRoot.sky.label
                    color: weatherRoot.fgPrimary
                    font.family: weatherRoot.family
                    font.pixelSize: 12
                    font.bold: true
                    elide: Text.ElideRight
                }
                Text {
                    visible: weatherRoot.dailyForecast.length > 0
                    width: parent.width
                    horizontalAlignment: Text.AlignRight
                    text: weatherRoot.dailyForecast.length > 0
                        ? ("H:" + WeatherCodes.formatTemp(weatherRoot.dailyForecast[0].max, weatherRoot.useFahrenheit)
                           + " L:" + WeatherCodes.formatTemp(weatherRoot.dailyForecast[0].min, weatherRoot.useFahrenheit))
                        : ""
                    color: weatherRoot.fgSecondary
                    font.family: weatherRoot.family
                    font.pixelSize: 11
                }
                Text {
                    visible: weatherRoot.currentData !== null
                    width: parent.width
                    horizontalAlignment: Text.AlignRight
                    text: weatherRoot.currentData
                        ? (Math.round(weatherRoot.currentData.humidity) + "% · " + Math.round(weatherRoot.currentData.windSpeed) + " km/h")
                        : ""
                    color: weatherRoot.fgSecondary
                    font.family: weatherRoot.family
                    font.pixelSize: 10
                }
            }
        }

        Row {
            width: parent.width
            Repeater {
                model: weatherRoot.dailyForecast
                Column {
                    required property var modelData
                    width: Math.floor(parent.width / 5)
                    spacing: 2
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: modelData.day
                        color: weatherRoot.fgSecondary
                        font.family: weatherRoot.family
                        font.pixelSize: 10
                        font.bold: true
                    }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: WeatherCodes.describeCode(modelData.code, true).icon
                        font.pixelSize: 15
                    }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: WeatherCodes.formatTemp(modelData.max, weatherRoot.useFahrenheit)
                              + " / " + WeatherCodes.formatTemp(modelData.min, weatherRoot.useFahrenheit)
                        color: weatherRoot.fgPrimary
                        font.family: weatherRoot.family
                        font.pixelSize: 10
                    }
                }
            }
        }
    }

    // Large layout.
    Column {
        visible: weatherRoot.hasLocation && weatherRoot.isLarge
        anchors.fill: parent
        anchors.margins: 20
        spacing: 14

        Row {
            width: parent.width
            Column {
                width: Math.round(parent.width * 0.58)
                spacing: 2
                Text {
                    width: parent.width
                    elide: Text.ElideRight
                    text: weatherRoot.locationName || "Weather"
                    color: weatherRoot.fgPrimary
                    font.family: weatherRoot.family
                    font.pixelSize: 16
                    font.bold: true
                }
                Text {
                    text: weatherRoot.currentData
                        ? WeatherCodes.formatTemp(weatherRoot.currentData.temperature, weatherRoot.useFahrenheit)
                        : (weatherRoot.errorText || "—")
                    color: weatherRoot.fgPrimary
                    font.family: weatherRoot.family
                    font.pixelSize: 48
                    font.weight: Font.Light
                }
            }
            Column {
                width: Math.round(parent.width * 0.42) - 20
                anchors.verticalCenter: parent.verticalCenter
                spacing: 3
                Text {
                    width: parent.width
                    horizontalAlignment: Text.AlignRight
                    text: weatherRoot.sky.icon + " " + weatherRoot.sky.label
                    color: weatherRoot.fgPrimary
                    font.family: weatherRoot.family
                    font.pixelSize: 13
                    font.bold: true
                }
                Text {
                    visible: weatherRoot.currentData !== null
                    width: parent.width
                    horizontalAlignment: Text.AlignRight
                    text: weatherRoot.currentData
                        ? ("Feels " + WeatherCodes.formatTemp(weatherRoot.currentData.apparent, weatherRoot.useFahrenheit))
                        : ""
                    color: weatherRoot.fgSecondary
                    font.family: weatherRoot.family
                    font.pixelSize: 11
                }
                Text {
                    visible: weatherRoot.currentData !== null
                    width: parent.width
                    horizontalAlignment: Text.AlignRight
                    text: weatherRoot.currentData
                        ? (Math.round(weatherRoot.currentData.humidity) + "% · " + Math.round(weatherRoot.currentData.windSpeed) + " km/h")
                        : ""
                    color: weatherRoot.fgSecondary
                    font.family: weatherRoot.family
                    font.pixelSize: 11
                }
            }
        }

        Rectangle {
            width: parent.width
            height: 1
            color: Qt.rgba(1, 1, 1, 0.22)
        }

        Column {
            width: parent.width
            spacing: 12
            Repeater {
                model: weatherRoot.dailyForecast
                Row {
                    required property var modelData
                    width: parent.width
                    spacing: 8

                    Text {
                        width: 58
                        text: modelData.day
                        color: weatherRoot.fgPrimary
                        font.family: weatherRoot.family
                        font.pixelSize: 12
                        font.bold: true
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    Text {
                        width: 26
                        text: WeatherCodes.describeCode(modelData.code, true).icon
                        font.pixelSize: 16
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    Text {
                        width: parent.width - 178
                        elide: Text.ElideRight
                        text: WeatherCodes.describeCode(modelData.code, true).label
                        color: weatherRoot.fgSecondary
                        font.family: weatherRoot.family
                        font.pixelSize: 12
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    Text {
                        width: 70
                        horizontalAlignment: Text.AlignRight
                        text: WeatherCodes.formatTemp(modelData.min, weatherRoot.useFahrenheit)
                              + "  " + WeatherCodes.formatTemp(modelData.max, weatherRoot.useFahrenheit)
                        color: weatherRoot.fgPrimary
                        font.family: weatherRoot.family
                        font.pixelSize: 12
                        font.bold: true
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }
            }
        }
    }
}
