#include "calculator-engine.hpp"

#include <QChar>
#include <QtMath>
#include <cmath>
#include <limits>

namespace
{

class ExprParser
{
  public:
    ExprParser(const QString& input, CalculatorEngine::AngleUnit unit)
        : m_input(input), m_unit(unit)
    {
    }

    double parse(bool* ok, QString* error)
    {
        m_pos = 0;
        m_ok = true;
        m_error.clear();
        const double v = parseAddSub();
        skipWs();
        if (m_ok && m_pos < m_input.size())
        {
            fail(QStringLiteral("Unexpected token"));
        }
        if (m_ok && !std::isfinite(v))
        {
            fail(QStringLiteral("Not a number"));
        }
        if (ok) *ok = m_ok;
        if (error) *error = m_error;
        return m_ok ? v : 0.0;
    }

  private:
    void fail(const QString& msg)
    {
        if (m_ok)
        {
            m_ok = false;
            m_error = msg;
        }
    }

    void skipWs()
    {
        while (m_pos < m_input.size() && m_input[m_pos].isSpace())
        {
            ++m_pos;
        }
    }

    bool match(QChar c)
    {
        skipWs();
        if (m_pos < m_input.size() && m_input[m_pos] == c)
        {
            ++m_pos;
            return true;
        }
        return false;
    }

    QChar peek()
    {
        skipWs();
        return m_pos < m_input.size() ? m_input[m_pos] : QChar();
    }

    double toRad(double x) const
    {
        return m_unit == CalculatorEngine::AngleUnit::Degrees ? qDegreesToRadians(x) : x;
    }

    static double factorial(double n, bool* ok)
    {
        if (n < 0.0 || std::floor(n) != n || n > 170.0)
        {
            if (ok) *ok = false;
            return 0.0;
        }
        double acc = 1.0;
        for (int i = 2; i <= static_cast<int>(n); ++i)
        {
            acc *= static_cast<double>(i);
        }
        if (ok) *ok = true;
        return acc;
    }

    double parseAddSub()
    {
        double left = parseMulDiv();
        while (m_ok)
        {
            const QChar c = peek();
            if (c == QLatin1Char('+') || c == QLatin1Char('-'))
            {
                ++m_pos;
                const double right = parseMulDiv();
                left = (c == QLatin1Char('+')) ? (left + right) : (left - right);
            }
            else
            {
                break;
            }
        }
        return left;
    }

    double parseMulDiv()
    {
        double left = parseUnary();
        while (m_ok)
        {
            const QChar c = peek();
            if (c == QLatin1Char('*') || c == QChar(0x00D7))
            {
                ++m_pos;
                left *= parseUnary();
            }
            else if (c == QLatin1Char('/') || c == QChar(0x00F7))
            {
                ++m_pos;
                const double right = parseUnary();
                if (std::abs(right) == 0.0)
                {
                    fail(QStringLiteral("Divide by zero"));
                    return 0.0;
                }
                left /= right;
            }
            else if (c == QLatin1Char('%'))
            {
                ++m_pos;
                const double right = parseUnary();
                if (std::abs(right) == 0.0)
                {
                    fail(QStringLiteral("Divide by zero"));
                    return 0.0;
                }
                left = std::fmod(left, right);
            }
            else
            {
                break;
            }
        }
        return left;
    }

    double parseUnary()
    {
        if (match(QLatin1Char('+')))
        {
            return parseUnary();
        }
        if (match(QLatin1Char('-')) || match(QChar(0x2212)))
        {
            return -parseUnary();
        }
        return parsePower();
    }

    double parsePower()
    {
        double base = parsePostfix();
        if (match(QLatin1Char('^')))
        {
            const double exp = parseUnary();
            base = std::pow(base, exp);
        }
        return base;
    }

    double parsePostfix()
    {
        double v = parsePrimary();
        while (m_ok && match(QLatin1Char('!')))
        {
            bool fok = false;
            v = factorial(v, &fok);
            if (!fok)
            {
                fail(QStringLiteral("Invalid factorial"));
                return 0.0;
            }
        }
        return v;
    }

    double parsePrimary()
    {
        skipWs();
        if (match(QLatin1Char('(')))
        {
            const double v = parseAddSub();
            if (!match(QLatin1Char(')')))
            {
                fail(QStringLiteral("Missing ')'"));
            }
            return v;
        }

        if (m_pos < m_input.size() && (m_input[m_pos].isDigit() || m_input[m_pos] == QLatin1Char('.')))
        {
            const int start = m_pos;
            while (m_pos < m_input.size() && (m_input[m_pos].isDigit() || m_input[m_pos] == QLatin1Char('.')))
            {
                ++m_pos;
            }
            if (m_pos < m_input.size() && (m_input[m_pos] == QLatin1Char('e') || m_input[m_pos] == QLatin1Char('E')))
            {
                const int expStart = m_pos;
                ++m_pos;
                if (m_pos < m_input.size() && (m_input[m_pos] == QLatin1Char('+') || m_input[m_pos] == QLatin1Char('-')))
                {
                    ++m_pos;
                }
                const int digitsStart = m_pos;
                while (m_pos < m_input.size() && m_input[m_pos].isDigit())
                {
                    ++m_pos;
                }
                if (m_pos == digitsStart)
                {
                    m_pos = expStart;
                }
            }
            bool numOk = false;
            const double v = m_input.mid(start, m_pos - start).toDouble(&numOk);
            if (!numOk)
            {
                fail(QStringLiteral("Invalid number"));
                return 0.0;
            }
            return v;
        }

        if (m_pos < m_input.size() && (m_input[m_pos].isLetter() || m_input[m_pos] == QChar(0x03C0)))
        {
            const int start = m_pos;
            while (m_pos < m_input.size() && (m_input[m_pos].isLetterOrNumber() || m_input[m_pos] == QChar(0x03C0)))
            {
                ++m_pos;
            }
            const QString ident = m_input.mid(start, m_pos - start).toLower();
            if (ident == QLatin1String("pi") || ident == QString(QChar(0x03C0)))
            {
                return M_PI;
            }
            if (ident == QLatin1String("e"))
            {
                return M_E;
            }
            if (!match(QLatin1Char('(')))
            {
                fail(QStringLiteral("Expected '(' after ") + ident);
                return 0.0;
            }
            const double arg = parseAddSub();
            if (!match(QLatin1Char(')')))
            {
                fail(QStringLiteral("Missing ')'"));
                return 0.0;
            }
            if (ident == QLatin1String("sin")) return std::sin(toRad(arg));
            if (ident == QLatin1String("cos")) return std::cos(toRad(arg));
            if (ident == QLatin1String("tan")) return std::tan(toRad(arg));
            if (ident == QLatin1String("log") || ident == QLatin1String("log10"))
            {
                if (arg <= 0.0) { fail(QStringLiteral("Domain error")); return 0.0; }
                return std::log10(arg);
            }
            if (ident == QLatin1String("ln"))
            {
                if (arg <= 0.0) { fail(QStringLiteral("Domain error")); return 0.0; }
                return std::log(arg);
            }
            if (ident == QLatin1String("sqrt"))
            {
                if (arg < 0.0) { fail(QStringLiteral("Domain error")); return 0.0; }
                return std::sqrt(arg);
            }
            if (ident == QLatin1String("abs")) return std::abs(arg);
            if (ident == QLatin1String("exp")) return std::exp(arg);
            if (ident == QLatin1String("fact"))
            {
                bool fok = false;
                const double r = factorial(arg, &fok);
                if (!fok) { fail(QStringLiteral("Invalid factorial")); return 0.0; }
                return r;
            }
            fail(QStringLiteral("Unknown function ") + ident);
            return 0.0;
        }

        fail(QStringLiteral("Expected value"));
        return 0.0;
    }

    QString m_input;
    CalculatorEngine::AngleUnit m_unit;
    int m_pos = 0;
    bool m_ok = true;
    QString m_error;
};

bool isOperatorChar(QChar c)
{
    return c == QLatin1Char('+') || c == QLatin1Char('-') ||
           c == QLatin1Char('*') || c == QLatin1Char('/') ||
           c == QLatin1Char('^');
}

} // namespace

void CalculatorEngine::setMode(Mode mode)
{
    m_mode = mode;
    m_error.clear();
    if (mode == Mode::Programmer)
    {
        bool ok = false;
        const double v = currentValue(&ok);
        if (ok && std::isfinite(v))
        {
            m_intValue = static_cast<uint64_t>(static_cast<int64_t>(std::llround(v)));
        }
        m_display = formatBase(m_base);
        m_expression = m_display;
    }
    else
    {
        if (m_base != Base::Dec)
        {
            m_base = Base::Dec;
            m_display = QString::number(static_cast<qint64>(m_intValue));
            m_expression = m_display;
        }
    }
}

void CalculatorEngine::setBase(Base base)
{
    m_base = base;
    if (m_mode == Mode::Programmer)
    {
        m_display = formatBase(m_base);
        m_expression = m_display;
    }
}

QString CalculatorEngine::formatBase(Base b) const
{
    const int radix = static_cast<int>(b);
    return QString::number(m_intValue, radix).toUpper();
}

QString CalculatorEngine::formatNumber(double value)
{
    if (!std::isfinite(value))
    {
        return QStringLiteral("Error");
    }
    if (std::abs(value) < 1e-12)
    {
        return QStringLiteral("0");
    }
    if (std::abs(value) >= 1e-7 && std::abs(value) < 1e12 && std::abs(value - std::round(value)) < 1e-10)
    {
        return QString::number(static_cast<qint64>(std::llround(value)));
    }
    QString s = QString::number(value, 'g', 12);
    if (s.contains(QLatin1Char('.')) && !s.contains(QLatin1Char('e')) && !s.contains(QLatin1Char('E')))
    {
        while (s.endsWith(QLatin1Char('0'))) s.chop(1);
        if (s.endsWith(QLatin1Char('.'))) s.chop(1);
    }
    return s;
}

double CalculatorEngine::evaluateExpression(const QString& expr, AngleUnit unit, bool* ok, QString* error)
{
    const QString trimmed = expr.trimmed();
    if (trimmed.isEmpty())
    {
        if (ok) *ok = true;
        if (error) error->clear();
        return 0.0;
    }
    ExprParser parser(trimmed, unit);
    return parser.parse(ok, error);
}

uint64_t CalculatorEngine::evaluateBitwise(const QString& op, uint64_t a, uint64_t b, bool* ok)
{
    if (ok) *ok = true;
    const QString lower = op.toLower();
    if (lower == QLatin1String("and")) return a & b;
    if (lower == QLatin1String("or")) return a | b;
    if (lower == QLatin1String("xor")) return a ^ b;
    if (lower == QLatin1String("<<") || lower == QLatin1String("shl")) return b < 64 ? (a << b) : 0;
    if (lower == QLatin1String(">>") || lower == QLatin1String("shr")) return b < 64 ? (a >> b) : 0;
    if (lower == QLatin1String("+")) return a + b;
    if (lower == QLatin1String("-")) return a - b;
    if (lower == QLatin1String("*")) return a * b;
    if (lower == QLatin1String("/"))
    {
        if (b == 0)
        {
            if (ok) *ok = false;
            return 0;
        }
        return a / b;
    }
    if (ok) *ok = false;
    return 0;
}

double CalculatorEngine::currentValue(bool* ok) const
{
    if (m_mode == Mode::Programmer)
    {
        if (ok) *ok = true;
        return static_cast<double>(m_intValue);
    }
    QString err;
    return evaluateExpression(m_expression.isEmpty() ? m_display : m_expression, m_angleUnit, ok, &err);
}

void CalculatorEngine::setError(const QString& msg)
{
    m_error = msg;
    m_display = msg.isEmpty() ? QStringLiteral("Error") : msg;
    m_justEvaluated = true;
}

void CalculatorEngine::appendToken(const QString& token)
{
    m_error.clear();
    if (m_mode == Mode::Programmer)
    {
        const int radix = static_cast<int>(m_base);
        bool digitOk = false;
        const uint64_t d = token.toULongLong(&digitOk, radix);
        if (token.size() == 1 && digitOk && d < static_cast<uint64_t>(radix))
        {
            if (m_justEvaluated || m_expression == QLatin1String("0"))
            {
                m_intValue = d;
                m_justEvaluated = false;
            }
            else
            {
                m_intValue = m_intValue * static_cast<uint64_t>(radix) + d;
            }
            m_display = formatBase(m_base);
            m_expression = m_display;
        }
        return;
    }

    const bool startsOp = token.size() == 1 && isOperatorChar(token[0]);
    if (m_justEvaluated)
    {
        if (startsOp)
        {
            m_expression = m_display + token;
        }
        else
        {
            m_expression = token;
        }
        m_justEvaluated = false;
    }
    else
    {
        if (m_expression == QLatin1String("0") && token.size() == 1 && token[0].isDigit())
        {
            m_expression = token;
        }
        else
        {
            m_expression += token;
        }
    }
    m_display = m_expression.isEmpty() ? QStringLiteral("0") : m_expression;
}

void CalculatorEngine::setExpression(const QString& expr)
{
    m_error.clear();
    m_justEvaluated = false;
    if (m_mode == Mode::Programmer)
    {
        bool ok = false;
        const uint64_t v = expr.trimmed().toULongLong(&ok, static_cast<int>(m_base));
        if (ok)
        {
            m_intValue = v;
            m_display = formatBase(m_base);
            m_expression = m_display;
        }
        return;
    }
    m_expression = expr;
    m_display = expr.isEmpty() ? QStringLiteral("0") : expr;
}

void CalculatorEngine::backspace()
{
    m_error.clear();
    if (m_mode == Mode::Programmer)
    {
        m_intValue /= static_cast<uint64_t>(m_base);
        m_display = formatBase(m_base);
        m_expression = m_display;
        return;
    }
    if (!m_expression.isEmpty())
    {
        m_expression.chop(1);
    }
    m_display = m_expression.isEmpty() ? QStringLiteral("0") : m_expression;
    m_justEvaluated = false;
}

void CalculatorEngine::clearEntry()
{
    m_error.clear();
    if (m_mode == Mode::Programmer)
    {
        m_intValue = 0;
        m_display = formatBase(m_base);
        m_expression = m_display;
        return;
    }
    m_expression.clear();
    m_display = QStringLiteral("0");
    m_justEvaluated = false;
}

void CalculatorEngine::clearAll()
{
    clearEntry();
}

void CalculatorEngine::toggleSign()
{
    if (m_mode == Mode::Programmer)
    {
        m_intValue = static_cast<uint64_t>(-static_cast<int64_t>(m_intValue));
        m_display = formatBase(m_base);
        m_expression = m_display;
        return;
    }
    bool ok = false;
    const double v = currentValue(&ok);
    if (!ok)
    {
        setError(QStringLiteral("Error"));
        return;
    }
    m_display = formatNumber(-v);
    m_expression = m_display;
    m_justEvaluated = false;
}

void CalculatorEngine::percent()
{
    if (m_mode == Mode::Programmer) return;
    bool ok = false;
    const double v = currentValue(&ok);
    if (!ok)
    {
        setError(QStringLiteral("Error"));
        return;
    }
    m_display = formatNumber(v / 100.0);
    m_expression = m_display;
    m_justEvaluated = true;
}

void CalculatorEngine::evaluate()
{
    if (m_mode == Mode::Programmer)
    {
        m_display = formatBase(m_base);
        m_justEvaluated = true;
        return;
    }
    const QString expr = m_expression.trimmed();
    if (expr.isEmpty())
    {
        return;
    }
    bool ok = false;
    QString err;
    const double result = evaluateExpression(expr, m_angleUnit, &ok, &err);
    if (!ok)
    {
        setError(err.isEmpty() ? QStringLiteral("Error") : err);
        return;
    }
    const QString formatted = formatNumber(result);
    m_history.prepend(expr + QStringLiteral(" = ") + formatted);
    while (m_history.size() > 100) m_history.removeLast();
    m_display = formatted;
    m_expression = formatted;
    m_justEvaluated = true;
}

void CalculatorEngine::applyUnary(const QString& op)
{
    if (m_mode == Mode::Programmer) return;
    bool ok = false;
    const double v = currentValue(&ok);
    if (!ok)
    {
        setError(QStringLiteral("Error"));
        return;
    }
    double r = v;
    const double rad = (m_angleUnit == AngleUnit::Degrees) ? qDegreesToRadians(v) : v;
    if (op == QLatin1String("sin")) r = std::sin(rad);
    else if (op == QLatin1String("cos")) r = std::cos(rad);
    else if (op == QLatin1String("tan")) r = std::tan(rad);
    else if (op == QLatin1String("log10")) { if (v <= 0) { setError(QStringLiteral("Domain error")); return; } r = std::log10(v); }
    else if (op == QLatin1String("ln")) { if (v <= 0) { setError(QStringLiteral("Domain error")); return; } r = std::log(v); }
    else if (op == QLatin1String("sqrt")) { if (v < 0) { setError(QStringLiteral("Domain error")); return; } r = std::sqrt(v); }
    else if (op == QLatin1String("sq")) r = v * v;
    else if (op == QLatin1String("inv")) { if (v == 0) { setError(QStringLiteral("Divide by zero")); return; } r = 1.0 / v; }
    else if (op == QLatin1String("fact"))
    {
        bool fok = false;
        r = evaluateExpression(QStringLiteral("fact(%1)").arg(v, 0, 'g', 12), m_angleUnit, &fok);
        if (!fok) { setError(QStringLiteral("Invalid factorial")); return; }
    }
    const QString formatted = formatNumber(r);
    m_history.prepend(QStringLiteral("%1(%2) = %3").arg(op, formatNumber(v), formatted));
    m_display = formatted;
    m_expression = formatted;
    m_justEvaluated = true;
}

void CalculatorEngine::applyBitwiseNot()
{
    m_intValue = ~m_intValue;
    m_display = formatBase(m_base);
    m_expression = m_display;
    m_justEvaluated = true;
}

void CalculatorEngine::applyBitwiseBinary(const QString& op, uint64_t rhs)
{
    bool ok = false;
    const uint64_t next = evaluateBitwise(op, m_intValue, rhs, &ok);
    if (!ok)
    {
        setError(QStringLiteral("Error"));
        return;
    }
    m_history.prepend(QStringLiteral("%1 %2 %3 = %4")
                          .arg(formatBase(m_base), op, QString::number(rhs, static_cast<int>(m_base)).toUpper(),
                               QString::number(next, static_cast<int>(m_base)).toUpper()));
    m_intValue = next;
    m_display = formatBase(m_base);
    m_expression = m_display;
    m_justEvaluated = true;
}

void CalculatorEngine::memoryClear()
{
    m_memory = 0.0;
    m_hasMemory = false;
}

void CalculatorEngine::memoryRecall()
{
    if (!m_hasMemory) return;
    const QString formatted = formatNumber(m_memory);
    m_display = formatted;
    m_expression = formatted;
    m_justEvaluated = false;
}

void CalculatorEngine::memoryAdd()
{
    bool ok = false;
    const double v = currentValue(&ok);
    if (!ok) return;
    m_memory += v;
    m_hasMemory = true;
    m_justEvaluated = true;
}

void CalculatorEngine::memorySubtract()
{
    bool ok = false;
    const double v = currentValue(&ok);
    if (!ok) return;
    m_memory -= v;
    m_hasMemory = true;
    m_justEvaluated = true;
}
