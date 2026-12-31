// Quick Look preview overlay for desktop files (Spacebar or context menu).
// Supports images, first-page PDF previews (via pdftocairo), text/code files
// (head -c 32768), and a metadata fallback card for folders/binaries.

import QtQuick
import Quickshell
import Quickshell.Io
import Quickshell.Wayland
import "ThemeValues.js" as ThemeValues

PanelWindow {
    id: preview

    IconSource {
        id: themeIcons
    }

    required property var settings
    property var entries: []
    property int currentIndex: -1

    readonly property var looks: settings.theme.menu
    readonly property var uiFont: settings.theme.fonts.interface ?? settings.theme.fonts.menu
    readonly property bool open: currentIndex >= 0 && currentIndex < entries.length
    readonly property var currentEntry: open ? entries[currentIndex] : null
    readonly property string currentPath: currentEntry?.path ?? ""
    readonly property string currentName: currentEntry?.name ?? ""
    readonly property bool isFolder: (currentEntry?.isFolder ?? false)

    function extOf(path) {
        const base = path.substring(path.lastIndexOf("/") + 1)
        const dot = base.lastIndexOf(".")
        return dot > 0 ? base.substring(dot + 1).toLowerCase() : ""
    }

    readonly property string currentExt: extOf(currentPath)
    readonly property bool isImage: !isFolder && (
        ["png", "jpg", "jpeg", "webp", "gif", "bmp", "svg", "ico", "avif", "heic", "tif", "tiff"].includes(currentExt)
        || (currentEntry?.icon ?? "").startsWith("image-"))
    readonly property bool isPdf: !isFolder && currentExt === "pdf"
    readonly property bool isText: !isFolder && !isImage && !isPdf && [
        "txt", "md", "markdown", "json", "toml", "yaml", "yml", "xml", "html", "htm",
        "css", "js", "ts", "jsx", "tsx", "py", "c", "cpp", "h", "hpp", "qml", "sh",
        "bash", "zsh", "ini", "conf", "cfg", "log", "csv", "rs", "go", "java", "cmake",
        "nix", "desktop", "meson", "build"
    ].includes(currentExt)

    function showPath(path, allEntries) {
        entries = allEntries ?? []
        const idx = entries.findIndex(e => e.path === path)
        currentIndex = idx >= 0 ? idx : -1
    }

    function close() {
        currentIndex = -1
    }

    function step(delta) {
        if (entries.length <= 1) {
            return
        }
        currentIndex = (currentIndex + delta + entries.length) % entries.length
    }

    function openCurrent() {
        if (!open) {
            return
        }
        const path = currentPath
        const openCmd = settings.config.desktop_files?.open_command ?? ["gio", "open"]
        close()
        Quickshell.execDetached(openCmd.concat([path]))
    }

    function formatBytes(bytes) {
        if (bytes < 1024) return bytes + " B"
        if (bytes < 1024 * 1024) return (bytes / 1024).toFixed(1).replace(/\.0$/, "") + " KB"
        if (bytes < 1024 * 1024 * 1024) return (bytes / (1024 * 1024)).toFixed(1).replace(/\.0$/, "") + " MB"
        return (bytes / (1024 * 1024 * 1024)).toFixed(2).replace(/\.?0+$/, "") + " GB"
    }

    // Preview loaders & temp file cleanup.
    property string textContent: ""
    property string pdfImagePath: ""
    property string lastPdfPath: ""
    property int renderGen: 0
    property string metaSize: ""
    property string metaModified: ""
    property string metaKind: ""
    property bool pdfFailed: false

    function cleanupPdf(path) {
        if (path !== "") {
            Quickshell.execDetached(["rm", "-f", path])
        }
    }

    function loadCurrent() {
        textReader.running = false
        pdfRenderer.running = false
        statReader.running = false
        textContent = ""
        metaSize = ""
        metaModified = ""
        metaKind = ""
        pdfFailed = false

        if (lastPdfPath !== "") {
            cleanupPdf(lastPdfPath)
            lastPdfPath = ""
        }
        pdfImagePath = ""

        if (!open || currentPath === "") {
            return
        }

        statReader.running = true
        if (isText) {
            textReader.running = true
        } else if (isPdf) {
            const runtimeDir = Quickshell.env("XDG_RUNTIME_DIR")
            if (!runtimeDir) {
                pdfFailed = true
                return
            }
            renderGen += 1
            const prefix = runtimeDir + "/mavernix-ql-" + renderGen
            pdfRenderer.targetPrefix = prefix
            pdfRenderer.targetPng = prefix + ".png"
            pdfRenderer.running = true
        }
    }

    onCurrentPathChanged: loadCurrent()
    onOpenChanged: {
        if (open) {
            keyCatcher.forceActiveFocus()
        } else if (lastPdfPath !== "") {
            cleanupPdf(lastPdfPath)
            lastPdfPath = ""
            pdfImagePath = ""
        }
    }

    Process {
        id: textReader
        command: ["head", "-c", "32768", "--", preview.currentPath]
        stdout: StdioCollector {
            onStreamFinished: preview.textContent = text
        }
    }

    Process {
        id: pdfRenderer
        property string targetPrefix: ""
        property string targetPng: ""
        command: ["pdftocairo", "-png", "-singlefile", "-f", "1", "-l", "1", "-scale-to", "900",
                  "--", preview.currentPath, targetPrefix]
        onExited: (exitCode, _exitStatus) => {
            if (exitCode === 0 && targetPng !== "") {
                preview.lastPdfPath = targetPng
                preview.pdfImagePath = targetPng
            } else {
                preview.pdfFailed = true
            }
        }
    }

    Process {
        id: statReader
        command: ["stat", "-c", "%s|%Y|%F", "--", preview.currentPath]
        stdout: StdioCollector {
            onStreamFinished: {
                const parts = text.trim().split("|")
                if (parts.length >= 3) {
                    const bytes = Number(parts[0])
                    const epoch = Number(parts[1])
                    preview.metaSize = isFinite(bytes) ? preview.formatBytes(bytes) : ""
                    preview.metaModified = isFinite(epoch)
                        ? new Date(epoch * 1000).toLocaleString(Qt.locale(), Locale.ShortFormat)
                        : ""
                    preview.metaKind = parts[2]
                }
            }
        }
    }

    anchors {
        left: true
        right: true
        top: true
        bottom: true
    }
    exclusionMode: ExclusionMode.Ignore
    WlrLayershell.namespace: "desktop-quicklook"
    WlrLayershell.layer: WlrLayer.Overlay
    WlrLayershell.keyboardFocus: open ? WlrKeyboardFocus.Exclusive : WlrKeyboardFocus.None
    color: "transparent"

    KeepShown {
        id: keepShown
        target: preview
    }
    visible: open && keepShown.canShow

    // Translucent backdrop; clicking outside closes.
    Rectangle {
        anchors.fill: parent
        color: "#00000055"
        MouseArea {
            anchors.fill: parent
            onClicked: preview.close()
        }
    }

    Item {
        id: keyCatcher
        focus: true
        Keys.onEscapePressed: preview.close()
        Keys.onSpacePressed: preview.close()
        Keys.onReturnPressed: preview.openCurrent()
        Keys.onEnterPressed: preview.openCurrent()
        Keys.onLeftPressed: preview.step(-1)
        Keys.onRightPressed: preview.step(1)
    }

    // Centered Quick Look card.
    Item {
        id: card
        width: Math.min(720, Math.max(360, (preview.screen?.width ?? 1024) - 120))
        height: Math.min(540, Math.max(300, (preview.screen?.height ?? 768) - 140))
        anchors.centerIn: parent

        // Block clicks inside card from dismissing backdrop.
        MouseArea {
            anchors.fill: parent
        }

        BoxFrame {
            looks: preview.looks
        }

        // Top header bar.
        Item {
            id: header
            anchors {
                top: parent.top
                left: parent.left
                right: parent.right
            }
            height: 36

            Rectangle {
                anchors.left: parent.left
                anchors.leftMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                width: 22
                height: 22
                radius: 11
                color: closeArea.containsMouse ? ThemeValues.color(preview.looks.separator_color) : "transparent"
                Text {
                    anchors.centerIn: parent
                    text: "×"
                    color: ThemeValues.color(preview.looks.text_color)
                    font.family: preview.uiFont.family
                    font.pixelSize: preview.uiFont.size + 4
                }
                MouseArea {
                    id: closeArea
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: preview.close()
                }
            }

            Text {
                textFormat: Text.PlainText
                anchors.centerIn: parent
                width: parent.width - 170
                horizontalAlignment: Text.AlignHCenter
                text: preview.currentName
                color: ThemeValues.color(preview.looks.text_color)
                font.family: preview.uiFont.family
                font.pixelSize: preview.uiFont.size
                font.bold: true
                elide: Text.ElideMiddle
            }

            Rectangle {
                anchors.right: parent.right
                anchors.rightMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                width: openLabel.implicitWidth + 18
                height: 22
                radius: 5
                color: openArea.containsMouse ? ThemeValues.color(preview.looks.separator_color) : "transparent"
                border.width: 1
                border.color: ThemeValues.color(preview.looks.separator_color)

                Text {
                    id: openLabel
                    anchors.centerIn: parent
                    text: "Open"
                    color: ThemeValues.color(preview.looks.text_color)
                    font.family: preview.uiFont.family
                    font.pixelSize: Math.max(11, preview.uiFont.size - 1)
                }
                MouseArea {
                    id: openArea
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: preview.openCurrent()
                }
            }

            Rectangle {
                anchors.bottom: parent.bottom
                width: parent.width
                height: 1
                color: ThemeValues.color(preview.looks.separator_color)
            }
        }

        // Preview body.
        Item {
            id: body
            anchors {
                top: header.bottom
                bottom: footer.top
                left: parent.left
                right: parent.right
                margins: 12
            }

            // Image preview.
            Image {
                visible: preview.isImage
                anchors.fill: parent
                fillMode: Image.PreserveAspectFit
                asynchronous: true
                cache: false
                source: preview.isImage && preview.open ? "file://" + encodeURI(preview.currentPath) : ""
            }

            // PDF first-page preview.
            Image {
                visible: preview.isPdf && preview.pdfImagePath !== ""
                anchors.fill: parent
                fillMode: Image.PreserveAspectFit
                asynchronous: true
                cache: false
                source: preview.pdfImagePath !== "" ? "file://" + encodeURI(preview.pdfImagePath) : ""
            }
            Text {
                visible: preview.isPdf && preview.pdfImagePath === "" && !preview.pdfFailed
                anchors.centerIn: parent
                text: "Rendering preview…"
                color: ThemeValues.color(preview.looks.disabled_text_color)
                font.family: preview.uiFont.family
                font.pixelSize: preview.uiFont.size
            }

            // Text/code preview.
            Flickable {
                visible: preview.isText
                anchors.fill: parent
                contentWidth: width
                contentHeight: textBlock.implicitHeight + 12
                clip: true

                Text {
                    id: textBlock
                    width: parent.width - 8
                    x: 4
                    y: 4
                    text: preview.textContent
                    textFormat: Text.PlainText
                    wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                    color: ThemeValues.color(preview.looks.text_color)
                    font.family: "monospace"
                    font.pixelSize: 12
                }
            }

            // Metadata fallback card (folders, binaries, failed PDF).
            Column {
                visible: !preview.isImage && !preview.isText && !(preview.isPdf && (preview.pdfImagePath !== "" || !preview.pdfFailed))
                anchors.centerIn: parent
                spacing: 12

                Image {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: 96
                    height: 96
                    sourceSize: Qt.size(96 * Screen.devicePixelRatio, 96 * Screen.devicePixelRatio)
                    source: preview.currentEntry
                        ? themeIcons.path(preview.currentEntry.icon, preview.currentEntry.genericIcon || "text-x-generic")
                        : ""
                }
                Text {
                    textFormat: Text.PlainText
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: preview.currentName
                    color: ThemeValues.color(preview.looks.text_color)
                    font.family: preview.uiFont.family
                    font.pixelSize: preview.uiFont.size + 3
                    font.bold: true
                }
                Text {
                    textFormat: Text.PlainText
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: preview.metaKind
                    color: ThemeValues.color(preview.looks.disabled_text_color)
                    font.family: preview.uiFont.family
                    font.pixelSize: preview.uiFont.size
                }
            }
        }

        // Bottom status bar.
        Item {
            id: footer
            anchors {
                bottom: parent.bottom
                left: parent.left
                right: parent.right
            }
            height: 28

            Rectangle {
                anchors.top: parent.top
                width: parent.width
                height: 1
                color: ThemeValues.color(preview.looks.separator_color)
            }

            Text {
                anchors.left: parent.left
                anchors.leftMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                text: {
                    const parts = []
                    if (preview.metaSize !== "" && !preview.isFolder) parts.push(preview.metaSize)
                    if (preview.metaModified !== "") parts.push("Modified " + preview.metaModified)
                    return parts.join("  ·  ")
                }
                color: ThemeValues.color(preview.looks.disabled_text_color)
                font.family: preview.uiFont.family
                font.pixelSize: Math.max(10, preview.uiFont.size - 2)
                elide: Text.ElideRight
            }

            Row {
                visible: preview.entries.length > 1
                anchors.right: parent.right
                anchors.rightMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6

                Text {
                    text: "‹"
                    color: ThemeValues.color(preview.looks.text_color)
                    font.pixelSize: preview.uiFont.size + 2
                    MouseArea {
                        anchors.fill: parent
                        anchors.margins: -4
                        onClicked: preview.step(-1)
                    }
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: (preview.currentIndex + 1) + " of " + preview.entries.length
                    color: ThemeValues.color(preview.looks.disabled_text_color)
                    font.family: preview.uiFont.family
                    font.pixelSize: Math.max(10, preview.uiFont.size - 2)
                }
                Text {
                    text: "›"
                    color: ThemeValues.color(preview.looks.text_color)
                    font.pixelSize: preview.uiFont.size + 2
                    MouseArea {
                        anchors.fill: parent
                        anchors.margins: -4
                        onClicked: preview.step(1)
                    }
                }
            }
        }
    }
}
