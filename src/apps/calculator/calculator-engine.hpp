#pragma once

#include <QString>
#include <QStringList>
#include <cstdint>

class CalculatorEngine
{
  public:
    enum class Mode
    {
        Basic,
        Scientific,
        Programmer,
    };

    enum class AngleUnit
    {
        Degrees,
        Radians,
    };

    enum class Base
    {
        Hex = 16,
        Dec = 10,
        Oct = 8,
        Bin = 2,
    };

    CalculatorEngine() = default;

    Mode mode() const { return m_mode; }
    void setMode(Mode mode);

    AngleUnit angleUnit() const { return m_angleUnit; }
    void setAngleUnit(AngleUnit unit) { m_angleUnit = unit; }

    Base base() const { return m_base; }
    void setBase(Base base);

    QString expression() const { return m_expression; }
    QString display() const { return m_display; }
    QString lastError() const { return m_error; }
    QStringList history() const { return m_history; }
    double memory() const { return m_memory; }
    bool hasMemory() const { return m_hasMemory; }
    uint64_t integerValue() const { return m_intValue; }

    void appendToken(const QString& token);
    void setExpression(const QString& expr);
    void backspace();
    void clearEntry();
    void clearAll();
    void toggleSign();
    void percent();
    void evaluate();

    // Scientific unary shortcuts applied to current value / result
    void applyUnary(const QString& op);

    // Programmer bitwise operations
    void applyBitwiseNot();
    void applyBitwiseBinary(const QString& op, uint64_t rhs);
    QString formatBase(Base b) const;

    // Memory
    void memoryClear();
    void memoryRecall();
    void memoryAdd();
    void memorySubtract();

    void clearHistory() { m_history.clear(); }

    // Stateless helpers usable in unit tests
    static double evaluateExpression(const QString& expr, AngleUnit unit, bool* ok = nullptr, QString* error = nullptr);
    static uint64_t evaluateBitwise(const QString& op, uint64_t a, uint64_t b, bool* ok = nullptr);
    static QString formatNumber(double value);

  private:
    double currentValue(bool* ok = nullptr) const;
    void setError(const QString& msg);

    Mode m_mode = Mode::Basic;
    AngleUnit m_angleUnit = AngleUnit::Degrees;
    Base m_base = Base::Dec;
    QString m_expression;
    QString m_display = QStringLiteral("0");
    QString m_error;
    QStringList m_history;
    double m_memory = 0.0;
    bool m_hasMemory = false;
    bool m_justEvaluated = false;
    uint64_t m_intValue = 0;
};
