#include "app-menu-builder.hpp"

#include <QAction>
#include <QKeySequence>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QWidget>

namespace AppMenuBuilder
{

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
