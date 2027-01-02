#pragma once

#include <QString>
#include <functional>

#include "app-theme.hpp"

class QMainWindow;
class QMenu;
class QMenuBar;
class QWidget;

struct AppMenuConfig
{
    QString appName;
    QString aboutSummary;
    FinderEra era = FinderEra::BigSur;
    std::function<void()> onSettings;
    std::function<void()> onAbout;
    QString settingsMenuTitle;
};

namespace AppMenuBuilder
{
QMenuBar* obtainMenuBar(QMainWindow* window);
QString settingsActionText(FinderEra era);
QMenu* addAppMenu(QMenuBar* bar, QWidget* parent, const AppMenuConfig& cfg);
QMenu* addHelpMenu(QMenuBar* bar, QWidget* parent, const QString& appName, const QString& helpSummary);
} // namespace AppMenuBuilder
