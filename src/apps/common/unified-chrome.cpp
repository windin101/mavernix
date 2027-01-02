#include "unified-chrome.hpp"

#include <QAbstractButton>
#include <QAbstractSlider>
#include <QAbstractSpinBox>
#include <QApplication>
#include <QComboBox>
#include <QEvent>
#include <QImage>
#include <QKeyEvent>
#include <QLinearGradient>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>
#include <QTabBar>
#include <QWindow>

#include <algorithm>
#include <cmath>

namespace UnifiedChrome
{

namespace
{

constexpr int kBtnDiameter = 12;
constexpr int kBtnSpacing = 8;
constexpr int kPadH = 4;
constexpr int kPadV = 4;

QColor darkerRing(const QColor& c)
{
    return c.darker(122);
}

void drawCloseGlyph(QPainter& p, const QRectF& r, const QColor& ink)
{
    p.save();
    p.setPen(QPen(ink, 1.25, Qt::SolidLine, Qt::RoundCap));
    const QPointF c = r.center();
    const qreal d = 2.6;
    p.drawLine(QPointF(c.x() - d, c.y() - d), QPointF(c.x() + d, c.y() + d));
    p.drawLine(QPointF(c.x() + d, c.y() - d), QPointF(c.x() - d, c.y() + d));
    p.restore();
}

void drawMinimizeGlyph(QPainter& p, const QRectF& r, const QColor& ink)
{
    p.save();
    p.setPen(QPen(ink, 1.35, Qt::SolidLine, Qt::RoundCap));
    const QPointF c = r.center();
    const qreal d = 3.0;
    p.drawLine(QPointF(c.x() - d, c.y()), QPointF(c.x() + d, c.y()));
    p.restore();
}

void drawZoomGlyph(QPainter& p, const QRectF& r, const QColor& ink)
{
    p.save();
    p.setPen(QPen(ink, 1.25, Qt::SolidLine, Qt::RoundCap));
    const QPointF c = r.center();
    const qreal d = 2.9;
    p.drawLine(QPointF(c.x() - d, c.y()), QPointF(c.x() + d, c.y()));
    p.drawLine(QPointF(c.x(), c.y() - d), QPointF(c.x(), c.y() + d));
    p.restore();
}

void drawFullscreenGlyph(QPainter& p, const QRectF& r, const QColor& ink)
{
    p.save();
    p.setPen(Qt::NoPen);
    p.setBrush(ink);
    const QPointF c = r.center();
    QPainterPath tri1;
    tri1.moveTo(c.x() - 3.0, c.y() - 0.6);
    tri1.lineTo(c.x() - 3.0, c.y() - 3.0);
    tri1.lineTo(c.x() - 0.6, c.y() - 3.0);
    tri1.closeSubpath();
    QPainterPath tri2;
    tri2.moveTo(c.x() + 3.0, c.y() + 0.6);
    tri2.lineTo(c.x() + 3.0, c.y() + 3.0);
    tri2.lineTo(c.x() + 0.6, c.y() + 3.0);
    tri2.closeSubpath();
    p.drawPath(tri1);
    p.drawPath(tri2);
    p.restore();
}

} // namespace

TrafficLightsWidget::TrafficLightsWidget(QWidget* parent)
    : QWidget(parent)
{
    setMouseTracking(true);
    setAttribute(Qt::WA_Hover, true);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    updateSizeForOrder();
    setVisible(false);
}

void TrafficLightsWidget::updateSizeForOrder()
{
    const int count = qMax(1, static_cast<int>(m_spec.buttonOrder.size()));
    const int w = count * kBtnDiameter + (count - 1) * kBtnSpacing + 2 * kPadH;
    const int h = kBtnDiameter + 2 * kPadV;
    setFixedSize(w, h);
}

void TrafficLightsWidget::setTheme(const AppThemeSpec& spec)
{
    m_spec = spec;
    if (m_spec.buttonOrder.isEmpty())
    {
        m_spec.buttonOrder = {QStringLiteral("close"), QStringLiteral("minimize"), QStringLiteral("maximize")};
    }
    updateSizeForOrder();
    setVisible(spec.unifiedChrome);
    ensureWindowFilter();
    update();
}

void TrafficLightsWidget::setActiveWindowState(bool active)
{
    if (m_windowActive != active)
    {
        m_windowActive = active;
        update();
    }
}

void TrafficLightsWidget::ensureWindowFilter()
{
    QWidget* win = window();
    if (win == m_watchedWindow)
    {
        return;
    }
    if (m_watchedWindow)
    {
        m_watchedWindow->removeEventFilter(this);
    }
    m_watchedWindow = win;
    if (m_watchedWindow)
    {
        m_watchedWindow->installEventFilter(this);
        m_windowActive = m_watchedWindow->isActiveWindow();
    }
}

void TrafficLightsWidget::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    ensureWindowFilter();
}

bool TrafficLightsWidget::eventFilter(QObject* obj, QEvent* event)
{
    if (obj == m_watchedWindow)
    {
        switch (event->type())
        {
          case QEvent::WindowActivate:
            m_windowActive = true;
            update();
            break;
          case QEvent::WindowDeactivate:
            m_windowActive = false;
            m_hovered = false;
            m_pressedIdx = -1;
            update();
            break;
          case QEvent::KeyPress:
          case QEvent::KeyRelease:
          {
              const bool altNow = (QApplication::keyboardModifiers() & Qt::AltModifier) != 0;
              if (altNow != m_altHeld)
              {
                  m_altHeld = altNow;
                  if (m_hovered)
                  {
                      update();
                  }
              }
              break;
          }
          default:
            break;
        }
    }
    return QWidget::eventFilter(obj, event);
}

QRectF TrafficLightsWidget::buttonRectAt(int index) const
{
    const qreal x = kPadH + index * (kBtnDiameter + kBtnSpacing);
    const qreal y = (height() - kBtnDiameter) / 2.0;
    return QRectF(x, y, kBtnDiameter, kBtnDiameter);
}

int TrafficLightsWidget::buttonIndexAt(const QPoint& pos) const
{
    for (int i = 0; i < m_spec.buttonOrder.size(); ++i)
    {
        if (buttonRectAt(i).adjusted(-2, -2, 2, 2).contains(pos))
        {
            return i;
        }
    }
    return -1;
}

void TrafficLightsWidget::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const bool activeAppearance = m_windowActive || m_hovered;
    const bool altHeld = (QApplication::keyboardModifiers() & Qt::AltModifier) != 0 || m_altHeld;
    const bool wantFullscreen = (m_spec.greenButtonMode == QLatin1String("fullscreen")) != altHeld;

    for (int i = 0; i < m_spec.buttonOrder.size(); ++i)
    {
        const QString& kind = m_spec.buttonOrder[i];
        QColor fill = m_spec.inactiveBtnColor;
        if (activeAppearance)
        {
            if (kind == QLatin1String("close"))
            {
                fill = m_spec.closeBtnColor;
            }
            else if (kind == QLatin1String("minimize"))
            {
                fill = m_spec.minBtnColor;
            }
            else
            {
                fill = m_spec.maxBtnColor;
            }
        }
        if (i == m_pressedIdx)
        {
            fill = fill.darker(118);
        }

        const QRectF r = buttonRectAt(i);
        p.setBrush(fill);
        p.setPen(QPen(darkerRing(fill), 0.75));
        p.drawEllipse(r.adjusted(0.4, 0.4, -0.4, -0.4));

        if (m_hovered)
        {
            const QColor ink = QColor(0, 0, 0, 160);
            if (kind == QLatin1String("close"))
            {
                drawCloseGlyph(p, r, ink);
            }
            else if (kind == QLatin1String("minimize"))
            {
                drawMinimizeGlyph(p, r, ink);
            }
            else if (wantFullscreen)
            {
                drawFullscreenGlyph(p, r, ink);
            }
            else
            {
                drawZoomGlyph(p, r, ink);
            }
        }
    }
}

void TrafficLightsWidget::mouseMoveEvent(QMouseEvent*)
{
    if (!m_hovered)
    {
        m_hovered = true;
        update();
    }
}

void TrafficLightsWidget::leaveEvent(QEvent*)
{
    m_hovered = false;
    m_pressedIdx = -1;
    update();
}

void TrafficLightsWidget::mousePressEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton)
    {
        QWidget::mousePressEvent(event);
        return;
    }
    const int idx = buttonIndexAt(event->pos());
    if (idx >= 0)
    {
        m_pressedIdx = idx;
        update();
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

void TrafficLightsWidget::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton || m_pressedIdx < 0)
    {
        QWidget::mouseReleaseEvent(event);
        return;
    }
    const int pressed = m_pressedIdx;
    m_pressedIdx = -1;
    update();

    const int released = buttonIndexAt(event->pos());
    if (released != pressed || pressed < 0 || pressed >= m_spec.buttonOrder.size())
    {
        event->accept();
        return;
    }

    QWidget* win = window();
    if (!win)
    {
        return;
    }
    const QString& kind = m_spec.buttonOrder[pressed];
    if (kind == QLatin1String("close"))
    {
        win->close();
    }
    else if (kind == QLatin1String("minimize"))
    {
        win->showMinimized();
    }
    else
    {
        const bool altHeld = (event->modifiers() & Qt::AltModifier) != 0;
        const bool wantFullscreen = (m_spec.greenButtonMode == QLatin1String("fullscreen")) != altHeld;
        if (wantFullscreen)
        {
            if (win->isFullScreen()) win->showNormal();
            else win->showFullScreen();
        }
        else
        {
            if (win->isMaximized()) win->showNormal();
            else win->showMaximized();
        }
    }
    event->accept();
}

UnifiedTitleDragFilter::UnifiedTitleDragFilter(QWidget* target, QObject* parent)
    : QObject(parent ? parent : target),
      m_target(target)
{
    if (m_target)
    {
        m_target->installEventFilter(this);
    }
}

void UnifiedTitleDragFilter::setEnabled(bool enabled)
{
    m_enabled = enabled;
    if (!m_enabled)
    {
        m_pressPending = false;
    }
}

void UnifiedTitleDragFilter::setDoubleClickAction(const QString& action)
{
    m_doubleClickAction = action;
}

bool UnifiedTitleDragFilter::isInteractiveWidget(QWidget* w)
{
    for (QWidget* cur = w; cur != nullptr; cur = cur->parentWidget())
    {
        if (qobject_cast<QAbstractButton*>(cur) ||
            qobject_cast<QLineEdit*>(cur) ||
            qobject_cast<QComboBox*>(cur) ||
            qobject_cast<QAbstractSlider*>(cur) ||
            qobject_cast<QTabBar*>(cur) ||
            qobject_cast<QAbstractSpinBox*>(cur) ||
            qobject_cast<QScrollBar*>(cur) ||
            qobject_cast<TrafficLightsWidget*>(cur))
        {
            return true;
        }
    }
    return false;
}

bool UnifiedTitleDragFilter::eventFilter(QObject* obj, QEvent* event)
{
    if (!m_enabled || obj != m_target || !m_target)
    {
        return QObject::eventFilter(obj, event);
    }

    switch (event->type())
    {
      case QEvent::MouseButtonPress:
      {
          auto* me = static_cast<QMouseEvent*>(event);
          if (me->button() == Qt::LeftButton)
          {
              QWidget* child = m_target->childAt(me->pos());
              if (!isInteractiveWidget(child))
              {
                  m_pressPending = true;
                  m_pressGlobalPos = me->globalPosition().toPoint();
              }
          }
          break;
      }
      case QEvent::MouseMove:
      {
          if (m_pressPending)
          {
              auto* me = static_cast<QMouseEvent*>(event);
              if ((me->buttons() & Qt::LeftButton) &&
                  (me->globalPosition().toPoint() - m_pressGlobalPos).manhattanLength() >= QApplication::startDragDistance())
              {
                  m_pressPending = false;
                  if (QWidget* win = m_target->window())
                  {
                      if (QWindow* wh = win->windowHandle())
                      {
                          wh->startSystemMove();
                          return true;
                      }
                  }
              }
          }
          break;
      }
      case QEvent::MouseButtonRelease:
        m_pressPending = false;
        break;
      case QEvent::MouseButtonDblClick:
      {
          auto* me = static_cast<QMouseEvent*>(event);
          if (me->button() == Qt::LeftButton)
          {
              QWidget* child = m_target->childAt(me->pos());
              if (!isInteractiveWidget(child))
              {
                  m_pressPending = false;
                  if (QWidget* win = m_target->window())
                  {
                      if (m_doubleClickAction == QLatin1String("minimize"))
                      {
                          win->showMinimized();
                          return true;
                      }
                      if (m_doubleClickAction == QLatin1String("maximize"))
                      {
                          if (win->isMaximized()) win->showNormal();
                          else win->showMaximized();
                          return true;
                      }
                  }
              }
          }
          break;
      }
      default:
        break;
    }

    return QObject::eventFilter(obj, event);
}

void configureUnifiedSurface(QWidget* window, const AppThemeSpec& spec)
{
    // Intentionally keep Qt Widgets QMainWindows opaque: Qt::WA_TranslucentBackground
    // breaks Kvantum/Wayland background fills on unstyled child panes (producing solid
    // black bars) and lingers across live theme switches.
    Q_UNUSED(window);
    Q_UNUSED(spec);
}

void paintGlassRim(QPainter& p, const QRectF& rect, qreal radius, const AppThemeSpec& spec)
{
    if (!spec.glassRimEnabled || rect.isEmpty())
    {
        return;
    }
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);

    if (spec.glassRefractionOpacity > 0.005)
    {
        QColor top = spec.glassRefractionTint;
        const double maxOpacity = spec.dark ? qMin(0.03, spec.glassRefractionOpacity * 0.25) : spec.glassRefractionOpacity;
        top.setAlphaF(qBound(0.0, maxOpacity, 0.5));
        QColor mid = top;
        mid.setAlphaF(0.0);
        QLinearGradient sheen(rect.topLeft(), QPointF(rect.left(), rect.top() + rect.height() * 0.42));
        sheen.setColorAt(0.0, top);
        sheen.setColorAt(1.0, mid);
        p.setPen(Qt::NoPen);
        p.setBrush(sheen);
        p.drawRoundedRect(rect, radius, radius);
    }

    const qreal penW = qMax(1, spec.glassRimWidth);
    const QRectF inset = rect.adjusted(penW * 0.5, penW * 0.5, -penW * 0.5, -penW * 0.5);
    QColor rimCol = spec.glassRimColor;
    QColor topHi = spec.glassTopHighlight;
    if (spec.dark)
    {
        rimCol.setAlpha(qMin(rimCol.alpha(), 30));
        topHi.setAlpha(qMin(topHi.alpha(), 30));
    }
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(rimCol, penW));
    p.drawRoundedRect(inset, radius, radius);

    if (radius > 2.0)
    {
        p.setPen(QPen(topHi, 1.0));
        p.drawLine(QPointF(inset.left() + radius, inset.top()),
                   QPointF(inset.right() - radius, inset.top()));
        p.setPen(QPen(spec.glassBottomRim, 1.0));
        p.drawLine(QPointF(inset.left() + radius, inset.bottom()),
                   QPointF(inset.right() - radius, inset.bottom()));
    }
    p.restore();
}

QPixmap tintFolderPixmap(const QPixmap& source, const QColor& tint, double strength)
{
    if (source.isNull() || !tint.isValid() || strength <= 0.01)
    {
        return source;
    }
    const double s = qBound(0.0, strength, 1.0);
    QImage img = source.toImage().convertToFormat(QImage::Format_ARGB32_Premultiplied);
    const double tr = tint.redF();
    const double tg = tint.greenF();
    const double tb = tint.blueF();

    for (int y = 0; y < img.height(); ++y)
    {
        QRgb* line = reinterpret_cast<QRgb*>(img.scanLine(y));
        for (int x = 0; x < img.width(); ++x)
        {
            const QRgb px = line[x];
            const int a = qAlpha(px);
            if (a == 0)
            {
                continue;
            }
            const double invA = 255.0 / static_cast<double>(a);
            const double r = qBound(0.0, qRed(px) * invA / 255.0, 1.0);
            const double g = qBound(0.0, qGreen(px) * invA / 255.0, 1.0);
            const double b = qBound(0.0, qBlue(px) * invA / 255.0, 1.0);
            const double lum = 0.299 * r + 0.587 * g + 0.114 * b;

            const double mr = lum * tr;
            const double mg = lum * tg;
            const double mb = lum * tb;

            const double outR = r * (1.0 - s) + mr * s;
            const double outG = g * (1.0 - s) + mg * s;
            const double outB = b * (1.0 - s) + mb * s;
            const double aF = a / 255.0;
            line[x] = qRgba(
                qBound(0, qRound(outR * aF * 255.0), a),
                qBound(0, qRound(outG * aF * 255.0), a),
                qBound(0, qRound(outB * aF * 255.0), a),
                a);
        }
    }

    QPixmap out = QPixmap::fromImage(img);
    out.setDevicePixelRatio(source.devicePixelRatio());
    return out;
}

} // namespace UnifiedChrome
