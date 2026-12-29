// Stocks watchlist widget with Canvas sparkline charts (Small / Medium / Large).
// Uses Yahoo Finance chart JSON endpoint politely (20 min refresh + manual refresh).

import QtQuick
import "WidgetLayout.js" as WidgetLayout

Item {
    id: stocksRoot

    property string size: "medium"
    property bool isDark: true
    property color accentColor: "#0a84ff"
    property bool dimmed: false
    property var config: ({})
    property var fonts: ({})
    property bool previewMode: false

    readonly property bool isSmall: size === "small"
    readonly property bool isLarge: size === "large"
    readonly property string family: fonts?.interface?.family ?? "sans-serif"
    readonly property color fgPrimary: isDark ? "#f5f5f7" : "#1d1d1f"
    readonly property color fgSecondary: isDark ? "#b8b8be" : "#5e5e64"

    readonly property var symbols: {
        const list = WidgetLayout.toArray(config?.symbols)
        if (list.length > 0) {
            return list.map(s => String(s).trim().toUpperCase()).filter(Boolean).slice(0, 6)
        }
        return ["AAPL", "MSFT", "NVDA", "BTC-USD"]
    }

    readonly property string symKey: symbols.join(",")

    property var quotes: previewMode ? ({
        "AAPL": { symbol: "AAPL", price: 248.12, changePct: 1.42, points: [243, 244, 243.5, 245, 246.2, 245.8, 247, 248.1] },
        "MSFT": { symbol: "MSFT", price: 441.80, changePct: 0.65, points: [438, 439, 438.4, 440, 440.8, 441, 442.1, 441.8] },
        "NVDA": { symbol: "NVDA", price: 138.45, changePct: -1.18, points: [141, 140.5, 140, 139.2, 139.6, 138.9, 138.2, 138.45] },
        "BTC-USD": { symbol: "BTC-USD", price: 96420, changePct: 2.34, points: [94100, 94600, 94400, 95200, 95700, 96000, 96150, 96420] }
    }) : ({})
    property bool loading: false
    property string errorText: ""
    property var fetchQueue: []
    property int fetchBatchId: 0

    readonly property var visibleSymbols: symbols.slice(0, isSmall ? 1 : (isLarge ? 6 : 4))
    readonly property var primaryQuote: visibleSymbols.length > 0 ? (quotes[visibleSymbols[0]] ?? null) : null

    function formatPrice(val) {
        if (val === undefined || val === null || isNaN(Number(val))) {
            return "—"
        }
        const n = Number(val)
        if (n >= 1000) {
            return n.toFixed(0)
        }
        if (n >= 10) {
            return n.toFixed(2)
        }
        return n.toFixed(4)
    }

    function changeColor(pct) {
        if (dimmed) {
            return isDark ? "#b4b4ba" : "#6e6e73"
        }
        return Number(pct) >= 0 ? "#30d158" : "#ff453a"
    }

    function formatPct(pct) {
        if (pct === undefined || pct === null || isNaN(Number(pct))) {
            return "—"
        }
        const n = Number(pct)
        return (n >= 0 ? "+" : "") + n.toFixed(2) + "%"
    }

    function openQuote(sym) {
        if (previewMode || !sym) {
            return
        }
        Qt.openUrlExternally("https://finance.yahoo.com/quote/" + encodeURIComponent(sym))
    }

    onSymKeyChanged: {
        if (!previewMode) {
            refreshAll()
        }
    }

    Component.onCompleted: {
        if (!previewMode) {
            refreshAll()
        }
    }

    Timer {
        interval: 20 * 60 * 1000
        repeat: true
        running: !stocksRoot.previewMode
        onTriggered: stocksRoot.refreshAll()
    }

    Timer {
        id: queueTimer
        interval: 350
        repeat: false
        onTriggered: stocksRoot.fetchNextInQueue()
    }

    function refreshAll() {
        if (previewMode || symbols.length === 0) {
            return
        }
        queueTimer.stop()
        fetchBatchId += 1
        fetchQueue = symbols.slice()
        loading = true
        errorText = ""
        fetchNextInQueue()
    }

    function fetchNextInQueue() {
        if (fetchQueue.length === 0) {
            loading = false
            return
        }
        const sym = fetchQueue[0]
        fetchQueue = fetchQueue.slice(1)
        const batch = fetchBatchId
        fetchSymbol(sym, "query1.finance.yahoo.com", false, () => {
            if (batch !== stocksRoot.fetchBatchId) {
                return
            }
            if (stocksRoot.fetchQueue.length > 0) {
                queueTimer.restart()
            } else {
                stocksRoot.loading = false
            }
        })
    }

    function fetchSymbol(sym, host, retried, done) {
        const batch = fetchBatchId
        const xhr = new XMLHttpRequest()
        xhr.open("GET", "https://" + host + "/v8/finance/chart/" + encodeURIComponent(sym) + "?range=1d&interval=15m")
        xhr.onreadystatechange = function () {
            if (xhr.readyState !== XMLHttpRequest.DONE) {
                return
            }
            if (batch !== stocksRoot.fetchBatchId) {
                return
            }
            if (xhr.status === 429 && !retried) {
                fetchSymbol(sym, "query2.finance.yahoo.com", true, done)
                return
            }
            if (xhr.status === 429) {
                stocksRoot.errorText = "Rate limited"
            } else if (xhr.status === 200) {
                try {
                    const data = JSON.parse(xhr.responseText)
                    const res = data?.chart?.result?.[0]
                    if (res && res.meta) {
                        const meta = res.meta
                        const price = Number(meta.regularMarketPrice)
                        const prev = Number(meta.chartPreviousClose ?? meta.previousClose ?? price)
                        const pct = prev > 0 ? ((price - prev) / prev) * 100.0 : 0
                        const rawCloses = res?.indicators?.quote?.[0]?.close ?? []
                        const pts = []
                        for (let i = 0; i < rawCloses.length; i++) {
                            if (rawCloses[i] !== null && rawCloses[i] !== undefined) {
                                pts.push(Number(rawCloses[i]))
                            }
                        }
                        const next = Object.assign({}, stocksRoot.quotes)
                        next[sym] = {
                            symbol: sym,
                            price: price,
                            changePct: pct,
                            points: pts
                        }
                        stocksRoot.quotes = next
                        stocksRoot.errorText = ""
                    }
                } catch (e) {
                    stocksRoot.errorText = "Parse error"
                }
            } else if (xhr.status === 0) {
                stocksRoot.errorText = "Offline"
            }
            if (done) {
                done()
            }
        }
        xhr.send()
    }

    component Sparkline: Canvas {
        id: spark
        property var points: []
        property color lineColor: "#30d158"
        antialiasing: true
        onPointsChanged: requestPaint()
        onLineColorChanged: requestPaint()
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            if (!points || points.length < 2) {
                return
            }
            let minV = points[0]
            let maxV = points[0]
            for (let i = 1; i < points.length; i++) {
                if (points[i] < minV) minV = points[i]
                if (points[i] > maxV) maxV = points[i]
            }
            const span = Math.max(0.0001, maxV - minV)
            const padY = 2
            const usableH = Math.max(2, height - padY * 2)
            ctx.beginPath()
            for (let i = 0; i < points.length; i++) {
                const px = (i / (points.length - 1)) * width
                const py = padY + (1 - (points[i] - minV) / span) * usableH
                if (i === 0) ctx.moveTo(px, py)
                else ctx.lineTo(px, py)
            }
            ctx.lineWidth = 1.8
            ctx.lineCap = "round"
            ctx.lineJoin = "round"
            ctx.strokeStyle = lineColor
            ctx.stroke()
        }
    }

    // Small: single hero ticker + sparkline.
    Column {
        visible: stocksRoot.isSmall
        anchors.fill: parent
        anchors.margins: 14
        spacing: 4

        Row {
            width: parent.width
            Text {
                text: stocksRoot.visibleSymbols[0] ?? "STOCKS"
                color: stocksRoot.fgPrimary
                font.family: stocksRoot.family
                font.pixelSize: 15
                font.bold: true
            }
            Item { width: Math.max(0, parent.width - parent.children[0].implicitWidth - refreshSm.width); height: 1 }
            Rectangle {
                id: refreshSm
                visible: !stocksRoot.previewMode
                width: 20
                height: 20
                radius: 10
                color: stocksRoot.isDark ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(0, 0, 0, 0.08)
                Text { anchors.centerIn: parent; text: stocksRoot.loading ? "…" : "↻"; color: stocksRoot.fgPrimary; font.pixelSize: 11 }
                MouseArea { anchors.fill: parent; acceptedButtons: Qt.LeftButton; cursorShape: Qt.PointingHandCursor; onClicked: stocksRoot.refreshAll() }
            }
        }

        Item {
            width: parent.width
            height: smallBodyCol.implicitHeight

            Column {
                id: smallBodyCol
                width: parent.width
                spacing: 4

                Sparkline {
                    width: parent.width
                    height: 62
                    points: stocksRoot.primaryQuote?.points ?? []
                    lineColor: stocksRoot.changeColor(stocksRoot.primaryQuote?.changePct ?? 0)
                }

                Text {
                    text: stocksRoot.primaryQuote ? stocksRoot.formatPrice(stocksRoot.primaryQuote.price) : (stocksRoot.errorText || "—")
                    color: stocksRoot.fgPrimary
                    font.family: stocksRoot.family
                    font.pixelSize: 22
                    font.bold: true
                }

                Text {
                    text: stocksRoot.primaryQuote ? stocksRoot.formatPct(stocksRoot.primaryQuote.changePct) : ""
                    color: stocksRoot.changeColor(stocksRoot.primaryQuote?.changePct ?? 0)
                    font.family: stocksRoot.family
                    font.pixelSize: 12
                    font.bold: true
                }
            }

            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.LeftButton
                cursorShape: (!stocksRoot.previewMode && stocksRoot.visibleSymbols.length > 0)
                    ? Qt.PointingHandCursor : Qt.ArrowCursor
                onClicked: stocksRoot.openQuote(stocksRoot.visibleSymbols[0])
            }
        }
    }

    // Medium & Large: watchlist rows with sparklines.
    Column {
        visible: !stocksRoot.isSmall
        anchors.fill: parent
        anchors.margins: 14
        spacing: stocksRoot.isLarge ? 10 : 7

        Row {
            width: parent.width
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: stocksRoot.errorText !== "" ? ("Stocks · " + stocksRoot.errorText) : "Stocks"
                color: stocksRoot.errorText !== "" ? "#ff453a" : stocksRoot.fgPrimary
                font.family: stocksRoot.family
                font.pixelSize: 13
                font.bold: true
            }
            Item { width: Math.max(0, parent.width - parent.children[0].implicitWidth - refreshMd.width); height: 1 }
            Rectangle {
                id: refreshMd
                visible: !stocksRoot.previewMode
                width: 22
                height: 22
                radius: 11
                color: stocksRoot.isDark ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(0, 0, 0, 0.08)
                Text { anchors.centerIn: parent; text: stocksRoot.loading ? "…" : "↻"; color: stocksRoot.fgPrimary; font.pixelSize: 11 }
                MouseArea { anchors.fill: parent; acceptedButtons: Qt.LeftButton; cursorShape: Qt.PointingHandCursor; onClicked: stocksRoot.refreshAll() }
            }
        }

        // Featured chart in Large layout.
        Item {
            visible: stocksRoot.isLarge && stocksRoot.primaryQuote !== null
            width: parent.width
            height: 76

            Sparkline {
                anchors.fill: parent
                points: stocksRoot.primaryQuote?.points ?? []
                lineColor: stocksRoot.changeColor(stocksRoot.primaryQuote?.changePct ?? 0)
            }

            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.LeftButton
                cursorShape: stocksRoot.previewMode ? Qt.ArrowCursor : Qt.PointingHandCursor
                onClicked: stocksRoot.openQuote(stocksRoot.visibleSymbols[0])
            }
        }

        Repeater {
            model: stocksRoot.visibleSymbols
            Item {
                id: stockRowItem
                required property string modelData
                readonly property var q: stocksRoot.quotes[modelData] ?? null
                width: parent.width
                height: stocksRoot.isLarge ? 30 : 25

                Rectangle {
                    anchors.fill: parent
                    anchors.leftMargin: -4
                    anchors.rightMargin: -4
                    radius: 6
                    color: rowArea.containsMouse
                        ? (stocksRoot.isDark ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(0, 0, 0, 0.06))
                        : "transparent"
                }

                Row {
                    anchors.fill: parent
                    spacing: 8

                    Text {
                        width: 78
                        anchors.verticalCenter: parent.verticalCenter
                        elide: Text.ElideRight
                        text: stockRowItem.modelData
                        color: stocksRoot.fgPrimary
                        font.family: stocksRoot.family
                        font.pixelSize: 12
                        font.bold: true
                    }

                    Sparkline {
                        width: parent.width - 78 - 72 - 64 - 24
                        height: 18
                        anchors.verticalCenter: parent.verticalCenter
                        points: stockRowItem.q?.points ?? []
                        lineColor: stocksRoot.changeColor(stockRowItem.q?.changePct ?? 0)
                    }

                    Text {
                        width: 72
                        anchors.verticalCenter: parent.verticalCenter
                        horizontalAlignment: Text.AlignRight
                        text: stockRowItem.q ? stocksRoot.formatPrice(stockRowItem.q.price) : "—"
                        color: stocksRoot.fgPrimary
                        font.family: stocksRoot.family
                        font.pixelSize: 11
                        font.bold: true
                    }

                    Rectangle {
                        width: 64
                        height: 20
                        radius: 5
                        anchors.verticalCenter: parent.verticalCenter
                        color: stockRowItem.q
                            ? stocksRoot.changeColor(stockRowItem.q.changePct)
                            : (stocksRoot.isDark ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(0, 0, 0, 0.08))

                        Text {
                            anchors.centerIn: parent
                            text: stockRowItem.q ? stocksRoot.formatPct(stockRowItem.q.changePct) : "—"
                            color: "#ffffff"
                            font.family: stocksRoot.family
                            font.pixelSize: 10
                            font.bold: true
                        }
                    }
                }

                MouseArea {
                    id: rowArea
                    anchors.fill: parent
                    hoverEnabled: true
                    acceptedButtons: Qt.LeftButton
                    cursorShape: stocksRoot.previewMode ? Qt.ArrowCursor : Qt.PointingHandCursor
                    onClicked: stocksRoot.openQuote(stockRowItem.modelData)
                }
            }
        }
    }
}
