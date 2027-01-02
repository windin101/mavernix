#pragma once

#include "app-theme.hpp"

#include <QColor>
#include <QObject>
#include <QPixmap>
#include <QPoint>
#include <QRectF>
#include <QWidget>

namespace UnifiedChrome
{

class TrafficLightsWidget : public QWidget
{
    Q_OBJECT

  public:
    explicit TrafficLightsWidget(QWidget* parent = nullptr);

    void setTheme(const AppThemeSpec& spec);
    void setActiveWindowState(bool active);
    bool isUnifiedVisible() const { return m_spec.unifiedChrome; }

  protected:
    void paintEvent(QPaintEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    bool eventFilter(QObject* obj, QEvent* event) override;
    void showEvent(QShowEvent* event) override;

  private:
    int buttonIndexAt(const QPoint& pos) const;
    QRectF buttonRectAt(int index) const;
    void ensureWindowFilter();
    void updateSizeForOrder();

    AppThemeSpec m_spec;
    bool m_hovered = false;
    bool m_windowActive = true;
    bool m_altHeld = false;
    int m_pressedIdx = -1;
    QWidget* m_watchedWindow = nullptr;
};

class UnifiedTitleDragFilter : public QObject
{
    Q_OBJECT

  public:
    explicit UnifiedTitleDragFilter(QWidget* target, QObject* parent = nullptr);

    void setEnabled(bool enabled);
    void setDoubleClickAction(const QString& action);

  protected:
    bool eventFilter(QObject* obj, QEvent* event) override;

  private:
    static bool isInteractiveWidget(QWidget* w);

    QWidget* m_target = nullptr;
    bool m_enabled = false;
    QString m_doubleClickAction = QStringLiteral("maximize");
    bool m_pressPending = false;
    QPoint m_pressGlobalPos;
};

void configureUnifiedSurface(QWidget* window, const AppThemeSpec& spec);
void paintGlassRim(QPainter& p, const QRectF& rect, qreal radius, const AppThemeSpec& spec);
QPixmap tintFolderPixmap(const QPixmap& source, const QColor& tint, double strength);

} // namespace UnifiedChrome
