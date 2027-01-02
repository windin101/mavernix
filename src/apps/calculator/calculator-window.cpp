#include "calculator-window.hpp"

#include "app-menu-builder.hpp"
#include "unified-chrome.hpp"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QPushButton>
#include <QVBoxLayout>

CalculatorWindow::CalculatorWindow(AppThemeEngine* themeEngine, QWidget* parent)
    : QMainWindow(parent), m_themeEngine(themeEngine)
{
    m_spec = themeEngine ? themeEngine->spec() : AppThemeSpec{};
    setWindowTitle(QStringLiteral("Calculator"));
    buildMenus();
    buildUi();
    applyTheme(m_spec);
    if (m_themeEngine)
    {
        connect(m_themeEngine, &AppThemeEngine::themeChanged, this, &CalculatorWindow::applyTheme);
    }
    setMode(CalculatorEngine::Mode::Basic);
}

void CalculatorWindow::buildMenus()
{
    auto* bar = AppMenuBuilder::obtainMenuBar(this);
    auto* fileMenu = bar->addMenu(QStringLiteral("&File"));
    fileMenu->addAction(QStringLiteral("Close"), QKeySequence::Close, this, &QWidget::close);

    auto* editMenu = bar->addMenu(QStringLiteral("&Edit"));
    editMenu->addAction(QStringLiteral("Copy"), QKeySequence::Copy, this, [this]() {
        QApplication::clipboard()->setText(m_engine.display());
    });
    editMenu->addAction(QStringLiteral("Paste"), QKeySequence::Paste, this, [this]() {
        const QString clip = QApplication::clipboard()->text().trimmed();
        if (!clip.isEmpty())
        {
            m_engine.setExpression(clip);
            refreshDisplay();
        }
    });
    editMenu->addSeparator();
    editMenu->addAction(QStringLiteral("Clear History"), this, [this]() {
        m_engine.clearHistory();
        refreshDisplay();
    });

    auto* viewMenu = bar->addMenu(QStringLiteral("&View"));
    auto* modeGroup = new QActionGroup(this);
    auto* basicAct = viewMenu->addAction(QStringLiteral("Basic"), QKeySequence(QStringLiteral("Ctrl+1")), this, [this]() {
        setMode(CalculatorEngine::Mode::Basic);
    });
    basicAct->setCheckable(true);
    basicAct->setChecked(true);
    modeGroup->addAction(basicAct);

    auto* sciAct = viewMenu->addAction(QStringLiteral("Scientific"), QKeySequence(QStringLiteral("Ctrl+2")), this, [this]() {
        setMode(CalculatorEngine::Mode::Scientific);
    });
    sciAct->setCheckable(true);
    modeGroup->addAction(sciAct);

    auto* progAct = viewMenu->addAction(QStringLiteral("Programmer"), QKeySequence(QStringLiteral("Ctrl+3")), this, [this]() {
        setMode(CalculatorEngine::Mode::Programmer);
    });
    progAct->setCheckable(true);
    modeGroup->addAction(progAct);

    viewMenu->addSeparator();
    auto* histAct = viewMenu->addAction(QStringLiteral("Show Paper Tape"), QKeySequence(QStringLiteral("Ctrl+T")));
    histAct->setCheckable(true);
    connect(histAct, &QAction::toggled, this, &CalculatorWindow::toggleHistory);

    viewMenu->addSeparator();
    auto* angleAct = viewMenu->addAction(QStringLiteral("Use Radians"));
    angleAct->setCheckable(true);
    connect(angleAct, &QAction::toggled, this, [this](bool rad) {
        m_engine.setAngleUnit(rad ? CalculatorEngine::AngleUnit::Radians : CalculatorEngine::AngleUnit::Degrees);
        refreshDisplay();
    });
}

void CalculatorWindow::buildUi()
{
    auto* central = new QWidget(this);
    auto* outer = new QHBoxLayout(central);
    outer->setContentsMargins(10, 10, 10, 10);
    outer->setSpacing(10);

    auto* mainCol = new QVBoxLayout;
    mainCol->setSpacing(8);

    // Display panel
    m_displayBox = new QWidget(central);
    auto* dispLay = new QVBoxLayout(m_displayBox);
    dispLay->setContentsMargins(12, 8, 12, 10);
    dispLay->setSpacing(2);

    auto* topMeta = new QHBoxLayout;
    m_memBadge = new QLabel(QStringLiteral(""), m_displayBox);
    QFont mf = m_memBadge->font();
    mf.setPixelSize(11);
    mf.setBold(true);
    m_memBadge->setFont(mf);
    topMeta->addWidget(m_memBadge);
    topMeta->addStretch(1);

    m_exprLabel = new QLabel(QStringLiteral(""), m_displayBox);
    m_exprLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    QFont ef = m_exprLabel->font();
    ef.setPixelSize(12);
    m_exprLabel->setFont(ef);
    topMeta->addWidget(m_exprLabel);
    dispLay->addLayout(topMeta);

    m_displayLabel = new QLabel(QStringLiteral("0"), m_displayBox);
    m_displayLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_displayLabel->setMinimumHeight(46);
    QFont df = m_displayLabel->font();
    df.setPixelSize(34);
    df.setWeight(QFont::Light);
    m_displayLabel->setFont(df);
    dispLay->addWidget(m_displayLabel);

    m_baseSummary = new QLabel(m_displayBox);
    m_baseSummary->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    QFont bf = m_baseSummary->font();
    bf.setFamily(QStringLiteral("monospace"));
    bf.setPixelSize(11);
    m_baseSummary->setFont(bf);
    m_baseSummary->setVisible(false);
    dispLay->addWidget(m_baseSummary);

    mainCol->addWidget(m_displayBox);

    m_keypadHost = new QWidget(central);
    mainCol->addWidget(m_keypadHost, 1);

    outer->addLayout(mainCol, 1);

    m_historyPane = new QWidget(central);
    m_historyPane->setFixedWidth(210);
    auto* hLay = new QVBoxLayout(m_historyPane);
    hLay->setContentsMargins(0, 0, 0, 0);
    hLay->setSpacing(6);
    auto* hTitle = new QLabel(QStringLiteral("Paper Tape"), m_historyPane);
    QFont hf = hTitle->font();
    hf.setBold(true);
    hTitle->setFont(hf);
    hLay->addWidget(hTitle);
    m_historyList = new QListWidget(m_historyPane);
    connect(m_historyList, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) {
        if (!item) return;
        const QString rhs = item->text().section(QLatin1Char('='), -1).trimmed();
        if (!rhs.isEmpty())
        {
            m_engine.setExpression(rhs);
            refreshDisplay();
        }
    });
    hLay->addWidget(m_historyList, 1);
    m_historyPane->setVisible(false);
    outer->addWidget(m_historyPane);

    setCentralWidget(central);
}

QPushButton* CalculatorWindow::makeKey(const QString& text, const QString& role, std::function<void()> onClick)
{
    auto* btn = new QPushButton(text, m_keypadHost);
    btn->setProperty("calcRole", role);
    btn->setMinimumSize(54, 44);
    btn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    QFont f = btn->font();
    f.setPixelSize(role == QLatin1String("op") ? 19 : 15);
    f.setWeight(role == QLatin1String("digit") ? QFont::Normal : QFont::Medium);
    btn->setFont(f);
    connect(btn, &QPushButton::clicked, this, std::move(onClick));
    return btn;
}

void CalculatorWindow::handleBitwiseOp(const QString& op)
{
    if (!m_pendingBitOp.isEmpty())
    {
        const uint64_t rhs = m_engine.integerValue();
        m_engine.setExpression(QString::number(m_pendingBitLhs, static_cast<int>(m_engine.base())));
        m_engine.applyBitwiseBinary(m_pendingBitOp, rhs);
    }
    m_pendingBitLhs = m_engine.integerValue();
    m_pendingBitOp = op;
    m_engine.clearEntry();
    refreshDisplay();
}

void CalculatorWindow::rebuildKeypad()
{
    if (QLayout* old = m_keypadHost->layout())
    {
        QLayoutItem* item = nullptr;
        while ((item = old->takeAt(0)) != nullptr)
        {
            if (QWidget* w = item->widget()) delete w;
            delete item;
        }
        delete old;
    }

    auto* grid = new QGridLayout(m_keypadHost);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setSpacing(6);

    const auto mode = m_engine.mode();
    int colOffset = 0;

    if (mode == CalculatorEngine::Mode::Scientific)
    {
        colOffset = 4;
        const struct { int r, c; const char* lbl; const char* role; } sci[] = {
            {0, 0, "(", "fn"}, {0, 1, ")", "fn"}, {0, 2, "mc", "fn"}, {0, 3, "m+", "fn"},
            {1, 0, "sin", "fn"}, {1, 1, "cos", "fn"}, {1, 2, "tan", "fn"}, {1, 3, "m-", "fn"},
            {2, 0, "ln", "fn"}, {2, 1, "log10", "fn"}, {2, 2, "x²", "fn"}, {2, 3, "mr", "fn"},
            {3, 0, "√x", "fn"}, {3, 1, "1/x", "fn"}, {3, 2, "x^y", "fn"}, {3, 3, "x!", "fn"},
            {4, 0, "π", "fn"}, {4, 1, "e", "fn"}, {4, 2, "DEG/RAD", "fn"}, {4, 3, "⌫", "fn"},
        };
        for (const auto& k : sci)
        {
            const QString lbl = QString::fromUtf8(k.lbl);
            auto* b = makeKey(lbl, QString::fromLatin1(k.role), [this, lbl]() {
                if (lbl == QLatin1String("mc")) m_engine.memoryClear();
                else if (lbl == QLatin1String("m+")) m_engine.memoryAdd();
                else if (lbl == QLatin1String("m-")) m_engine.memorySubtract();
                else if (lbl == QLatin1String("mr")) m_engine.memoryRecall();
                else if (lbl == QLatin1String("sin")) m_engine.applyUnary(QStringLiteral("sin"));
                else if (lbl == QLatin1String("cos")) m_engine.applyUnary(QStringLiteral("cos"));
                else if (lbl == QLatin1String("tan")) m_engine.applyUnary(QStringLiteral("tan"));
                else if (lbl == QLatin1String("ln")) m_engine.applyUnary(QStringLiteral("ln"));
                else if (lbl == QLatin1String("log10")) m_engine.applyUnary(QStringLiteral("log10"));
                else if (lbl == QStringLiteral("x²")) m_engine.applyUnary(QStringLiteral("sq"));
                else if (lbl == QStringLiteral("√x")) m_engine.applyUnary(QStringLiteral("sqrt"));
                else if (lbl == QLatin1String("1/x")) m_engine.applyUnary(QStringLiteral("inv"));
                else if (lbl == QLatin1String("x!")) m_engine.applyUnary(QStringLiteral("fact"));
                else if (lbl == QLatin1String("x^y")) m_engine.appendToken(QStringLiteral("^"));
                else if (lbl == QStringLiteral("π")) m_engine.appendToken(QStringLiteral("pi"));
                else if (lbl == QLatin1String("e")) m_engine.appendToken(QStringLiteral("e"));
                else if (lbl == QLatin1String("DEG/RAD"))
                    m_engine.setAngleUnit(m_engine.angleUnit() == CalculatorEngine::AngleUnit::Degrees
                                              ? CalculatorEngine::AngleUnit::Radians
                                              : CalculatorEngine::AngleUnit::Degrees);
                else if (lbl == QStringLiteral("⌫")) m_engine.backspace();
                else m_engine.appendToken(lbl);
                refreshDisplay();
            });
            grid->addWidget(b, k.r, k.c);
        }
    }
    else if (mode == CalculatorEngine::Mode::Programmer)
    {
        colOffset = 3;
        const struct { int r, c; const char* lbl; CalculatorEngine::Base b; } bases[] = {
            {0, 0, "HEX", CalculatorEngine::Base::Hex},
            {0, 1, "DEC", CalculatorEngine::Base::Dec},
            {0, 2, "OCT", CalculatorEngine::Base::Oct},
        };
        for (const auto& bi : bases)
        {
            const auto base = bi.b;
            grid->addWidget(makeKey(QString::fromLatin1(bi.lbl), QStringLiteral("fn"), [this, base]() {
                m_engine.setBase(base);
                rebuildKeypad();
                refreshDisplay();
            }), bi.r, bi.c);
        }
        grid->addWidget(makeKey(QStringLiteral("BIN"), QStringLiteral("fn"), [this]() {
            m_engine.setBase(CalculatorEngine::Base::Bin);
            rebuildKeypad();
            refreshDisplay();
        }), 1, 0);
        grid->addWidget(makeKey(QStringLiteral("AND"), QStringLiteral("fn"), [this]() { handleBitwiseOp(QStringLiteral("AND")); }), 1, 1);
        grid->addWidget(makeKey(QStringLiteral("OR"), QStringLiteral("fn"), [this]() { handleBitwiseOp(QStringLiteral("OR")); }), 1, 2);
        grid->addWidget(makeKey(QStringLiteral("XOR"), QStringLiteral("fn"), [this]() { handleBitwiseOp(QStringLiteral("XOR")); }), 2, 0);
        grid->addWidget(makeKey(QStringLiteral("NOT"), QStringLiteral("fn"), [this]() { m_engine.applyBitwiseNot(); refreshDisplay(); }), 2, 1);
        grid->addWidget(makeKey(QStringLiteral("<<"), QStringLiteral("fn"), [this]() { handleBitwiseOp(QStringLiteral("<<")); }), 2, 2);
        grid->addWidget(makeKey(QStringLiteral(">>"), QStringLiteral("fn"), [this]() { handleBitwiseOp(QStringLiteral(">>")); }), 3, 0);
        grid->addWidget(makeKey(QStringLiteral("A"), QStringLiteral("digit"), [this]() { m_engine.appendToken(QStringLiteral("A")); refreshDisplay(); }), 3, 1);
        grid->addWidget(makeKey(QStringLiteral("B"), QStringLiteral("digit"), [this]() { m_engine.appendToken(QStringLiteral("B")); refreshDisplay(); }), 3, 2);
        grid->addWidget(makeKey(QStringLiteral("C"), QStringLiteral("digit"), [this]() { m_engine.appendToken(QStringLiteral("C")); refreshDisplay(); }), 4, 0);
        grid->addWidget(makeKey(QStringLiteral("D"), QStringLiteral("digit"), [this]() { m_engine.appendToken(QStringLiteral("D")); refreshDisplay(); }), 4, 1);
        grid->addWidget(makeKey(QStringLiteral("E"), QStringLiteral("digit"), [this]() { m_engine.appendToken(QStringLiteral("E")); refreshDisplay(); }), 4, 2);
    }

    // Core 5x4 keypad
    auto addBasic = [&](int r, int c, const QString& lbl, const QString& role, std::function<void()> fn, int colSpan = 1) {
        grid->addWidget(makeKey(lbl, role, std::move(fn)), r, colOffset + c, 1, colSpan);
    };

    addBasic(0, 0, QStringLiteral("AC"), QStringLiteral("fn"), [this]() {
        m_pendingBitOp.clear();
        m_engine.clearAll();
        refreshDisplay();
    });
    addBasic(0, 1, QStringLiteral("±"), QStringLiteral("fn"), [this]() { m_engine.toggleSign(); refreshDisplay(); });
    addBasic(0, 2, QStringLiteral("%"), QStringLiteral("fn"), [this]() { m_engine.percent(); refreshDisplay(); });
    addBasic(0, 3, QStringLiteral("÷"), QStringLiteral("op"), [this]() {
        if (m_engine.mode() == CalculatorEngine::Mode::Programmer) handleBitwiseOp(QStringLiteral("/"));
        else { m_engine.appendToken(QStringLiteral("/")); refreshDisplay(); }
    });

    const char* digits[3][3] = {{"7", "8", "9"}, {"4", "5", "6"}, {"1", "2", "3"}};
    const QString rowOps[3] = {QStringLiteral("×"), QStringLiteral("−"), QStringLiteral("+")};
    const QString rowTok[3] = {QStringLiteral("*"), QStringLiteral("-"), QStringLiteral("+")};
    for (int r = 0; r < 3; ++r)
    {
        for (int c = 0; c < 3; ++c)
        {
            const QString d = QString::fromLatin1(digits[r][c]);
            addBasic(r + 1, c, d, QStringLiteral("digit"), [this, d]() {
                m_engine.appendToken(d);
                refreshDisplay();
            });
        }
        const QString tok = rowTok[r];
        addBasic(r + 1, 3, rowOps[r], QStringLiteral("op"), [this, tok]() {
            if (m_engine.mode() == CalculatorEngine::Mode::Programmer) handleBitwiseOp(tok);
            else { m_engine.appendToken(tok); refreshDisplay(); }
        });
    }

    if (mode == CalculatorEngine::Mode::Programmer)
    {
        addBasic(4, 0, QStringLiteral("0"), QStringLiteral("digit"), [this]() { m_engine.appendToken(QStringLiteral("0")); refreshDisplay(); });
        addBasic(4, 1, QStringLiteral("F"), QStringLiteral("digit"), [this]() { m_engine.appendToken(QStringLiteral("F")); refreshDisplay(); });
        addBasic(4, 2, QStringLiteral("⌫"), QStringLiteral("fn"), [this]() { m_engine.backspace(); refreshDisplay(); });
    }
    else
    {
        addBasic(4, 0, QStringLiteral("0"), QStringLiteral("digit"), [this]() { m_engine.appendToken(QStringLiteral("0")); refreshDisplay(); }, 2);
        addBasic(4, 2, QStringLiteral("."), QStringLiteral("digit"), [this]() { m_engine.appendToken(QStringLiteral(".")); refreshDisplay(); });
    }
    addBasic(4, 3, QStringLiteral("="), QStringLiteral("op"), [this]() {
        if (m_engine.mode() == CalculatorEngine::Mode::Programmer && !m_pendingBitOp.isEmpty())
        {
            const uint64_t rhs = m_engine.integerValue();
            m_engine.setExpression(QString::number(m_pendingBitLhs, static_cast<int>(m_engine.base())));
            m_engine.applyBitwiseBinary(m_pendingBitOp, rhs);
            m_pendingBitOp.clear();
        }
        else
        {
            m_engine.evaluate();
        }
        refreshDisplay();
    });

    applyTheme(m_spec);
}

void CalculatorWindow::applyTheme(const AppThemeSpec& spec)
{
    m_spec = spec;
    const QString winBg = finderCssColor(spec.windowBg);
    const QString dispBg = finderCssColor(spec.calcDisplayBg);
    const QString dispFg = finderCssColor(spec.calcDisplayText);
    const QString digitBg = finderCssColor(spec.calcDigitBg);
    const QString digitFg = finderCssColor(spec.calcDigitText);
    const QString opBg = finderCssColor(spec.calcOpBg);
    const QString opFg = finderCssColor(spec.calcOpText);
    const QString fnBg = finderCssColor(spec.calcFnBg);
    const QString fnFg = finderCssColor(spec.calcFnText);
    const int rad = spec.calcButtonRadius;

    setStyleSheet(QStringLiteral(
                      "QMainWindow { background: %1; }"
                      "QListWidget { background: %2; color: %3; border: 1px solid %4; border-radius: 6px; }"
                      "QLabel { color: %3; }"
                      "QPushButton[calcRole=\"digit\"] { background: %5; color: %6; border: none; border-radius: %7px; }"
                      "QPushButton[calcRole=\"digit\"]:hover { background: %8; }"
                      "QPushButton[calcRole=\"op\"] { background: %9; color: %10; border: none; border-radius: %7px; }"
                      "QPushButton[calcRole=\"op\"]:hover { background: %11; }"
                      "QPushButton[calcRole=\"fn\"] { background: %12; color: %13; border: none; border-radius: %7px; }"
                      "QPushButton[calcRole=\"fn\"]:hover { background: %14; }")
                      .arg(winBg,
                           finderCssColor(spec.contentBg),
                           finderCssColor(spec.textColor),
                           finderCssColor(spec.divider),
                           digitBg, digitFg, QString::number(rad),
                           finderCssColor(spec.calcDigitBg.lighter(118)),
                           opBg, opFg,
                           finderCssColor(spec.calcOpBg.lighter(115)),
                           fnBg, fnFg,
                           finderCssColor(spec.calcFnBg.lighter(115))));
    menuBar()->setStyleSheet(finderMenuStylesheet(spec));
    m_displayBox->setStyleSheet(QStringLiteral("background: %1; border-radius: %2px;").arg(dispBg).arg(qMax(6, rad)));
    m_displayLabel->setStyleSheet(QStringLiteral("color: %1; background: transparent;").arg(dispFg));
    m_exprLabel->setStyleSheet(QStringLiteral("color: %1; background: transparent;").arg(finderCssColor(finderScaledAlpha(spec.calcDisplayText, 0.65))));
    m_memBadge->setStyleSheet(QStringLiteral("color: %1; background: transparent;").arg(opBg));
    m_baseSummary->setStyleSheet(QStringLiteral("color: %1; background: transparent;").arg(finderCssColor(finderScaledAlpha(spec.calcDisplayText, 0.78))));
}

void CalculatorWindow::refreshDisplay()
{
    m_displayLabel->setText(m_engine.display());
    QString meta;
    if (m_engine.mode() == CalculatorEngine::Mode::Scientific)
    {
        meta = m_engine.angleUnit() == CalculatorEngine::AngleUnit::Degrees ? QStringLiteral("DEG") : QStringLiteral("RAD");
    }
    else if (m_engine.mode() == CalculatorEngine::Mode::Programmer)
    {
        const auto b = m_engine.base();
        meta = b == CalculatorEngine::Base::Hex ? QStringLiteral("HEX")
               : (b == CalculatorEngine::Base::Oct ? QStringLiteral("OCT")
                  : (b == CalculatorEngine::Base::Bin ? QStringLiteral("BIN") : QStringLiteral("DEC")));
        if (!m_pendingBitOp.isEmpty())
        {
            meta += QStringLiteral("  %1 %2").arg(QString::number(m_pendingBitLhs, static_cast<int>(b)).toUpper(), m_pendingBitOp);
        }
    }
    m_exprLabel->setText(meta);
    m_memBadge->setText(m_engine.hasMemory() ? QStringLiteral("M") : QString());

    const bool prog = (m_engine.mode() == CalculatorEngine::Mode::Programmer);
    m_baseSummary->setVisible(prog);
    if (prog)
    {
        m_baseSummary->setText(QStringLiteral("H:%1  D:%2  O:%3")
                                   .arg(m_engine.formatBase(CalculatorEngine::Base::Hex),
                                        m_engine.formatBase(CalculatorEngine::Base::Dec),
                                        m_engine.formatBase(CalculatorEngine::Base::Oct)));
    }

    m_historyList->clear();
    m_historyList->addItems(m_engine.history());
}

void CalculatorWindow::setMode(CalculatorEngine::Mode mode)
{
    m_engine.setMode(mode);
    rebuildKeypad();
    refreshDisplay();
    const int baseW = mode == CalculatorEngine::Mode::Scientific ? 500
                      : (mode == CalculatorEngine::Mode::Programmer ? 460 : 280);
    resize(baseW + (m_historyPane->isVisible() ? 220 : 0), 390);
}

void CalculatorWindow::toggleHistory(bool show)
{
    m_historyPane->setVisible(show);
    resize(width() + (show ? 220 : -220), height());
}

void CalculatorWindow::keyPressEvent(QKeyEvent* event)
{
    const int k = event->key();
    if (k == Qt::Key_Return || k == Qt::Key_Enter || k == Qt::Key_Equal)
    {
        if (m_engine.mode() == CalculatorEngine::Mode::Programmer && !m_pendingBitOp.isEmpty())
        {
            const uint64_t rhs = m_engine.integerValue();
            m_engine.setExpression(QString::number(m_pendingBitLhs, static_cast<int>(m_engine.base())));
            m_engine.applyBitwiseBinary(m_pendingBitOp, rhs);
            m_pendingBitOp.clear();
        }
        else
        {
            m_engine.evaluate();
        }
        refreshDisplay();
        return;
    }
    if (k == Qt::Key_Backspace)
    {
        m_engine.backspace();
        refreshDisplay();
        return;
    }
    if (k == Qt::Key_Escape)
    {
        m_pendingBitOp.clear();
        m_engine.clearAll();
        refreshDisplay();
        return;
    }
    const QString text = event->text();
    if (!text.isEmpty() && !(event->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)))
    {
        const QChar c = text[0];
        if (c.isDigit() || c == QLatin1Char('.') || c == QLatin1Char('+') || c == QLatin1Char('-') ||
            c == QLatin1Char('*') || c == QLatin1Char('/') || c == QLatin1Char('(') || c == QLatin1Char(')') ||
            c == QLatin1Char('^') || (m_engine.mode() == CalculatorEngine::Mode::Programmer &&
                                      c.toUpper() >= QLatin1Char('A') && c.toUpper() <= QLatin1Char('F')))
        {
            m_engine.appendToken(text.toUpper());
            refreshDisplay();
            return;
        }
    }
    QMainWindow::keyPressEvent(event);
}
