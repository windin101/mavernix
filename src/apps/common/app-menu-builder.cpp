#include "app-menu-builder.hpp"

#include <QAction>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QKeySequence>
#include <QMainWindow>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QThread>
#include <QWidget>

namespace AppMenuBuilder
{

QMenuBar* obtainMenuBar(QMainWindow* window)
{
    if (!window)
    {
        return nullptr;
    }
    if (!qEnvironmentVariableIsEmpty("DESKTOP_SHELL_SETTINGS") &&
        QGuiApplication::platformName() != QLatin1String("offscreen"))
    {
        QDBusConnection bus = QDBusConnection::sessionBus();
        if (auto* iface = bus.interface())
        {
            const QString registrar = QStringLiteral("com.canonical.AppMenu.Registrar");
            if (!iface->isServiceRegistered(registrar))
            {
                QElapsedTimer timer;
                timer.start();
                while (timer.elapsed() < 2000)
                {
                    QThread::msleep(50);
                    if (iface->isServiceRegistered(registrar))
                    {
                        break;
                    }
                }
            }
        }
    }
    return window->menuBar();
}

QString settingsActionText(FinderEra era)
{
    if (era == FinderEra::BigSur || era == FinderEra::LiquidGlass)
    {
        return QStringLiteral("Settings…");
    }
    return QStringLiteral("Preferences…");
}

QMenu* addAppMenu(QMenuBar* bar, QWidget* parent, const AppMenuConfig& cfg)
{
    if (!bar)
    {
        return nullptr;
    }
    QMenu* menu = bar->addMenu(cfg.appName);
    QAction* aboutAct = menu->addAction(QStringLiteral("About %1").arg(cfg.appName));
    QObject::connect(aboutAct, &QAction::triggered, parent, [parent, cfg]() {
        if (cfg.onAbout)
        {
            cfg.onAbout();
        }
        else
        {
            QMessageBox::about(parent,
                               QStringLiteral("About %1").arg(cfg.appName),
                               cfg.aboutSummary.isEmpty()
                                   ? QStringLiteral("%1 — Mavernix native desktop application.").arg(cfg.appName)
                                   : cfg.aboutSummary);
        }
    });

    if (cfg.onSettings)
    {
        menu->addSeparator();
        const QString title = cfg.settingsMenuTitle.isEmpty() ? settingsActionText(cfg.era) : cfg.settingsMenuTitle;
        QAction* settingsAct = menu->addAction(title);
        settingsAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+,")));
        QObject::connect(settingsAct, &QAction::triggered, parent, [fn = cfg.onSettings]() { fn(); });
    }
    return menu;
}

QMenu* addHelpMenu(QMenuBar* bar, QWidget* parent, const QString& appName, const QString& helpSummary)
{
    if (!bar)
    {
        return nullptr;
    }
    QMenu* helpMenu = bar->addMenu(QStringLiteral("&Help"));
    QAction* helpAct = helpMenu->addAction(QStringLiteral("%1 Help").arg(appName));
    QObject::connect(helpAct, &QAction::triggered, parent, [parent, appName, helpSummary]() {
        QMessageBox::information(parent,
                                 QStringLiteral("%1 Help").arg(appName),
                                 helpSummary.isEmpty()
                                     ? QStringLiteral("Use the menu bar or keyboard shortcuts to navigate %1.").arg(appName)
                                     : helpSummary);
    });
    return helpMenu;
}

} // namespace AppMenuBuilder
