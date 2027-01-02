#include "active-window.hpp"

#include <QJsonArray>

#include "menu-registrar.hpp"
#include "window-tile-math.hpp"

namespace
{
// Undocumented property names of Wayfire's kde-appmenu plugin (0.11.0).
const QString SERVICE_PROPERTY = QStringLiteral("kde-appmenu-service-name");
const QString PATH_PROPERTY = QStringLiteral("kde-appmenu-object-path");

// Qt applications announce their menu within a few hundred milliseconds;
// the later tries are for slow starts.
const int ASK_AGAIN_DELAYS_MS[] = {150, 400, 1000, 3000};
const int ASK_AGAIN_TRIES = sizeof(ASK_AGAIN_DELAYS_MS) / sizeof(ASK_AGAIN_DELAYS_MS[0]);
} // namespace

ActiveWindow::ActiveWindow(QObject* parent) : QObject(parent)
{
    askAgain.setSingleShot(true);
    connect(&askAgain, &QTimer::timeout, this, &ActiveWindow::askForMenuAddress);

    connect(&compositor, &CompositorSocket::connected, this, &ActiveWindow::startWatching);
    connect(&compositor, &CompositorSocket::eventReceived, this, [this](const QJsonObject& event) {
        if (event.value("event").toString() == "view-focused")
        {
            takeWindow(event.value("view"));
        }
    });

    // An X11 application registers its menu when it likes.
    connect(&X11Menus::instance(), &X11Menus::changed, this, &ActiveWindow::askForMenuAddress);

    compositor.open();
}

QString ActiveWindow::appId() const
{
    return currentAppId;
}

QString ActiveWindow::menuService() const
{
    return currentMenuService;
}

QString ActiveWindow::menuPath() const
{
    return currentMenuPath;
}

QStringList ActiveWindow::windowRects() const
{
    return cachedWindowRects;
}

void ActiveWindow::refreshWindowRects()
{
    if (!compositor.isConnected())
    {
        cachedWindowRects.clear();
        emit windowRectsChanged();
        return;
    }

    compositor.request("window-rules/list-views", {}, [this](const QJsonObject& answer) {
        QStringList rects;
        const QJsonArray views = answer.value("list").toArray();
        for (const QJsonValue& val : views)
        {
            const QJsonObject view = val.toObject();
            if (view.value("role").toString() != "toplevel")
            {
                continue;
            }
            if (!view.value("mapped").toBool() || view.value("minimized").toBool())
            {
                continue;
            }
            const QJsonObject geo = view.value("geometry").toObject();
            const int x = qRound(geo.value("x").toDouble());
            const int y = qRound(geo.value("y").toDouble());
            const int w = qRound(geo.value("width").toDouble());
            const int h = qRound(geo.value("height").toDouble());
            if (w > 0 && h > 0)
            {
                rects.append(QStringLiteral("%1,%2 %3x%4").arg(x).arg(y).arg(w).arg(h));
            }
        }
        cachedWindowRects = rects;
        emit windowRectsChanged();
    });
}

void ActiveWindow::tile(const QString& preset, int marginPx)
{
    if (windowId < 0 || !compositor.isConnected())
    {
        return;
    }

    const int targetId = windowId;

    if (preset == QLatin1String("restore"))
    {
        if (savedGeometries.contains(targetId))
        {
            const QRect r = savedGeometries.take(targetId);
            const QJsonObject geo{{"x", r.x()}, {"y", r.y()}, {"width", r.width()}, {"height", r.height()}};
            compositor.request("window-rules/configure-view", {{"id", targetId}, {"geometry", geo}},
                [](const QJsonObject&) {});
            return;
        }
        compositor.request("grid/restore", {{"view_id", targetId}}, [](const QJsonObject&) {});
        return;
    }

    static const QMap<QString, QString> gridMethods = {
        {QStringLiteral("left"), QStringLiteral("grid/slot_l")},
        {QStringLiteral("right"), QStringLiteral("grid/slot_r")},
        {QStringLiteral("top"), QStringLiteral("grid/slot_t")},
        {QStringLiteral("bottom"), QStringLiteral("grid/slot_b")},
        {QStringLiteral("top_left"), QStringLiteral("grid/slot_tl")},
        {QStringLiteral("top_right"), QStringLiteral("grid/slot_tr")},
        {QStringLiteral("bottom_left"), QStringLiteral("grid/slot_bl")},
        {QStringLiteral("bottom_right"), QStringLiteral("grid/slot_br")},
        {QStringLiteral("fill"), QStringLiteral("grid/slot_c")},
    };

    if (marginPx <= 0 && gridMethods.contains(preset))
    {
        savedGeometries.remove(targetId);
        compositor.request(gridMethods.value(preset), {{"view_id", targetId}}, [](const QJsonObject&) {});
        return;
    }

    compositor.request("window-rules/view-info", {{"id", targetId}},
        [this, targetId, preset, marginPx](const QJsonObject& viewAnswer) {
        const QJsonObject info = viewAnswer.value("info").toObject();
        const QJsonObject geoObj = info.value("geometry").toObject();
        const int outputId = info.value("output-id").toInt(-1);
        if (outputId < 0)
        {
            return;
        }
        const QRect currentGeo(qRound(geoObj.value("x").toDouble()), qRound(geoObj.value("y").toDouble()),
            qRound(geoObj.value("width").toDouble()), qRound(geoObj.value("height").toDouble()));

        compositor.request("window-rules/output-info", {{"id", outputId}},
            [this, targetId, preset, marginPx, currentGeo](const QJsonObject& outAnswer) {
            const QJsonObject outInfo = outAnswer.value("info").toObject();
            const QJsonObject workObj =
                outInfo.contains("workarea") ? outInfo.value("workarea").toObject()
                                             : outInfo.value("geometry").toObject();
            const QRect workarea(qRound(workObj.value("x").toDouble()), qRound(workObj.value("y").toDouble()),
                qRound(workObj.value("width").toDouble()), qRound(workObj.value("height").toDouble()));
            const QRect target = compute_tile_rect(preset, workarea, currentGeo, marginPx);
            if (!target.isValid())
            {
                return;
            }
            if (!savedGeometries.contains(targetId) && currentGeo.isValid())
            {
                savedGeometries.insert(targetId, currentGeo);
            }
            const QJsonObject geo{
                {"x", target.x()}, {"y", target.y()}, {"width", target.width()}, {"height", target.height()}};
            compositor.request("window-rules/configure-view", {{"id", targetId}, {"geometry", geo}},
                [](const QJsonObject&) {});
        });
    });
}

void ActiveWindow::startWatching()
{
    const QJsonObject wanted{{"events", QJsonArray{"view-focused"}}};
    compositor.request("window-rules/events/watch", wanted, [](const QJsonObject&) {});

    compositor.request(
        "window-rules/get-focused-view", {}, [this](const QJsonObject& answer) { takeWindow(answer.value("info")); });
}

void ActiveWindow::takeWindow(const QJsonValue& window)
{
    // Panels and menus take the keyboard too; the menu bar must keep the
    // application's menu while one of its own menus is open. The desktop
    // (the background layer) leaves no window active.
    const QJsonObject description = window.toObject();
    const bool isApplicationWindow = description.value("role").toString() == "toplevel";
    const bool isDesktop = description.value("layer").toString() == "background";
    if (!window.isNull() && !isApplicationWindow && !isDesktop)
    {
        return;
    }

    const int newId = (window.isNull() || isDesktop) ? -1 : description.value("id").toInt(-1);
    if (newId == windowId)
    {
        return;
    }

    windowId = newId;
    windowPid = uint(qMax(0, description.value("pid").toInt()));
    currentAppId = description.value("app-id").toString();
    currentMenuService.clear();
    currentMenuPath.clear();
    emit changed();

    askAgain.stop();
    askAgainCount = 0;
    askForMenuAddress();
}

void ActiveWindow::askForMenuAddress()
{
    if (windowId < 0)
    {
        return;
    }

    const int askedFor = windowId;
    const QJsonObject serviceQuestion{{"id", askedFor}, {"property", SERVICE_PROPERTY}};
    const QJsonObject pathQuestion{{"id", askedFor}, {"property", PATH_PROPERTY}};

    compositor.request("window-rules/get-view-property", serviceQuestion,
        [this, askedFor, pathQuestion](const QJsonObject& serviceAnswer) {
        const QString service = serviceAnswer.value("value").toString();

        compositor.request(
            "window-rules/get-view-property", pathQuestion, [this, askedFor, service](const QJsonObject& pathAnswer) {
            if (askedFor != windowId)
            {
                return;
            }
            const QString path = pathAnswer.value("value").toString();
            if (!service.isEmpty() && !path.isEmpty())
            {
                setMenuAddress(service, path);
                return;
            }
            askForX11Menu(askedFor);
        });
    });
}

// An X11 program registers a menu for each of its windows, by the window's
// X11 ID; the compositor's x11-settings plugin tells it. A program that
// registered none for this window may have one for another of its windows.
void ActiveWindow::askForX11Menu(int askedFor)
{
    compositor.request("x11-settings/window-id", {{"id", askedFor}}, [this, askedFor](const QJsonObject& answer) {
        if (askedFor != windowId)
        {
            return;
        }
        const uint x11Window = uint(answer.value("window").toDouble());
        X11Menu menu = x11Window != 0 ? X11Menus::instance().forWindow(x11Window) : X11Menu{};
        if (menu.service.isEmpty() && windowPid > 0)
        {
            menu = X11Menus::instance().forProcess(windowPid);
        }
        setMenuAddress(menu.service, menu.path);
    });
}

void ActiveWindow::setMenuAddress(const QString& service, const QString& path)
{
    const bool found = !service.isEmpty() && !path.isEmpty();
    if (!found)
    {
        if (askAgainCount < ASK_AGAIN_TRIES)
        {
            askAgain.start(ASK_AGAIN_DELAYS_MS[askAgainCount]);
            askAgainCount++;
        }
        return;
    }

    if ((service == currentMenuService) && (path == currentMenuPath))
    {
        return;
    }

    currentMenuService = service;
    currentMenuPath = path;
    emit changed();
}
