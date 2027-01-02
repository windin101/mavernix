#pragma once

#include "app-theme.hpp"
#include "calculator-engine.hpp"

#include <QMainWindow>
#include <functional>

class QGridLayout;
class QHBoxLayout;
class QLabel;
class QListWidget;
class QPushButton;
class QStackedWidget;
class QVBoxLayout;
class QWidget;

class CalculatorWindow : public QMainWindow
{
    Q_OBJECT

  public:
    explicit CalculatorWindow(AppThemeEngine* themeEngine, QWidget* parent = nullptr);

  protected:
    void keyPressEvent(QKeyEvent* event) override;

  private:
    void buildMenus();
    void buildUi();
    void rebuildKeypad();
    void applyTheme(const AppThemeSpec& spec);
    void refreshDisplay();
    void setMode(CalculatorEngine::Mode mode);
    void toggleHistory(bool show);
    QPushButton* makeKey(const QString& text, const QString& role, std::function<void()> onClick);
    void handleBitwiseOp(const QString& op);

    AppThemeEngine* m_themeEngine = nullptr;
    AppThemeSpec m_spec;
    CalculatorEngine m_engine;

    QLabel* m_exprLabel = nullptr;
    QLabel* m_displayLabel = nullptr;
    QLabel* m_memBadge = nullptr;
    QLabel* m_baseSummary = nullptr;
    QWidget* m_displayBox = nullptr;
    QWidget* m_keypadHost = nullptr;
    QListWidget* m_historyList = nullptr;
    QWidget* m_historyPane = nullptr;

    QString m_pendingBitOp;
    uint64_t m_pendingBitLhs = 0;
};
