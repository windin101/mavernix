#pragma once

#include "app-theme.hpp"
#include "preview-doc.hpp"

#include <QMainWindow>

class QLabel;
class QListWidget;
class QScrollArea;

class PreviewWindow : public QMainWindow
{
    Q_OBJECT

  public:
    explicit PreviewWindow(AppThemeEngine* themeEngine, const QString& initialPath = QString(), QWidget* parent = nullptr);

    void openPath(const QString& path);

  private:
    void buildMenus();
    void buildUi();
    void applyTheme(const AppThemeSpec& spec);
    void populateThumbnails();
    void renderCurrentPage();
    void zoomToFit();
    void showExportDialog();
    void showResizeDialog();
    void showInspector();
    void printDocument();

    AppThemeEngine* m_themeEngine = nullptr;
    AppThemeSpec m_spec;
    PreviewDocument m_doc;
    int m_currentPage = 0;
    double m_zoom = 1.0;

    QListWidget* m_thumbs = nullptr;
    QScrollArea* m_scroll = nullptr;
    QLabel* m_canvas = nullptr;
    QLabel* m_statusLabel = nullptr;
};
