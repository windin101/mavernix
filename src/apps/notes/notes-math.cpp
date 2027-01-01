#include "notes-math.hpp"

#include <QRegularExpression>

#include <cmath>
#include <limits>
#include <vector>

namespace
{

constexpr int kMaxTokens = 256;
constexpr int kMaxDepth = 64;

enum class UnitCategory
{
    None,
    Length,
    Mass,
    Temperature,
    Volume,
    Data,
    Time,
};

struct UnitInfo
{
    UnitCategory category = UnitCategory::None;
    QString canonicalLabel;
    double factorToBase = 1.0; // unused for Temperature
};

bool lookupUnit(const QString& raw, UnitInfo& out)
{
    const QString u = raw.trimmed().toLower();
    // Length (base: meter)
    if (u == QLatin1String("mm") || u == QLatin1String("millimeter") || u == QLatin1String("millimeters") ||
        u == QLatin1String("millimetre") || u == QLatin1String("millimetres"))
    {
        out = {UnitCategory::Length, QStringLiteral("mm"), 0.001};
        return true;
    }
    if (u == QLatin1String("cm") || u == QLatin1String("centimeter") || u == QLatin1String("centimeters") ||
        u == QLatin1String("centimetre") || u == QLatin1String("centimetres"))
    {
        out = {UnitCategory::Length, QStringLiteral("cm"), 0.01};
        return true;
    }
    if (u == QLatin1String("m") || u == QLatin1String("meter") || u == QLatin1String("meters") ||
        u == QLatin1String("metre") || u == QLatin1String("metres"))
    {
        out = {UnitCategory::Length, QStringLiteral("m"), 1.0};
        return true;
    }
    if (u == QLatin1String("km") || u == QLatin1String("kilometer") || u == QLatin1String("kilometers") ||
        u == QLatin1String("kilometre") || u == QLatin1String("kilometres"))
    {
        out = {UnitCategory::Length, QStringLiteral("km"), 1000.0};
        return true;
    }
    if (u == QLatin1String("in") || u == QLatin1String("inch") || u == QLatin1String("inches"))
    {
        out = {UnitCategory::Length, QStringLiteral("in"), 0.0254};
        return true;
    }
    if (u == QLatin1String("ft") || u == QLatin1String("foot") || u == QLatin1String("feet"))
    {
        out = {UnitCategory::Length, QStringLiteral("ft"), 0.3048};
        return true;
    }
    if (u == QLatin1String("yd") || u == QLatin1String("yard") || u == QLatin1String("yards"))
    {
        out = {UnitCategory::Length, QStringLiteral("yd"), 0.9144};
        return true;
    }
    if (u == QLatin1String("mi") || u == QLatin1String("mile") || u == QLatin1String("miles"))
    {
        out = {UnitCategory::Length, QStringLiteral("mi"), 1609.344};
        return true;
    }

    // Mass (base: kilogram)
    if (u == QLatin1String("mg"))
    {
        out = {UnitCategory::Mass, QStringLiteral("mg"), 1e-6};
        return true;
    }
    if (u == QLatin1String("g") || u == QLatin1String("gram") || u == QLatin1String("grams"))
    {
        out = {UnitCategory::Mass, QStringLiteral("g"), 0.001};
        return true;
    }
    if (u == QLatin1String("kg") || u == QLatin1String("kilogram") || u == QLatin1String("kilograms"))
    {
        out = {UnitCategory::Mass, QStringLiteral("kg"), 1.0};
        return true;
    }
    if (u == QLatin1String("oz") || u == QLatin1String("ounce") || u == QLatin1String("ounces"))
    {
        out = {UnitCategory::Mass, QStringLiteral("oz"), 0.028349523125};
        return true;
    }
    if (u == QLatin1String("lb") || u == QLatin1String("lbs") || u == QLatin1String("pound") ||
        u == QLatin1String("pounds"))
    {
        out = {UnitCategory::Mass, QStringLiteral("lb"), 0.45359237};
        return true;
    }
    if (u == QLatin1String("ton") || u == QLatin1String("tonne") || u == QLatin1String("tonnes") ||
        u == QLatin1String("tons"))
    {
        out = {UnitCategory::Mass, QStringLiteral("tonne"), 1000.0};
        return true;
    }

    // Temperature
    if (u == QLatin1String("c") || u == QLatin1String("celsius"))
    {
        out = {UnitCategory::Temperature, QStringLiteral("C"), 1.0};
        return true;
    }
    if (u == QLatin1String("f") || u == QLatin1String("fahrenheit"))
    {
        out = {UnitCategory::Temperature, QStringLiteral("F"), 1.0};
        return true;
    }
    if (u == QLatin1String("k") || u == QLatin1String("kelvin"))
    {
        out = {UnitCategory::Temperature, QStringLiteral("K"), 1.0};
        return true;
    }

    // Volume (base: liter)
    if (u == QLatin1String("ml"))
    {
        out = {UnitCategory::Volume, QStringLiteral("mL"), 0.001};
        return true;
    }
    if (u == QLatin1String("l") || u == QLatin1String("liter") || u == QLatin1String("litre") ||
        u == QLatin1String("liters") || u == QLatin1String("litres"))
    {
        out = {UnitCategory::Volume, QStringLiteral("L"), 1.0};
        return true;
    }
    if (u == QLatin1String("tsp"))
    {
        out = {UnitCategory::Volume, QStringLiteral("tsp"), 0.00492892159375};
        return true;
    }
    if (u == QLatin1String("tbsp"))
    {
        out = {UnitCategory::Volume, QStringLiteral("tbsp"), 0.01478676478125};
        return true;
    }
    if (u == QLatin1String("floz"))
    {
        out = {UnitCategory::Volume, QStringLiteral("floz"), 0.0295735295625};
        return true;
    }
    if (u == QLatin1String("cup") || u == QLatin1String("cups"))
    {
        out = {UnitCategory::Volume, QStringLiteral("cups"), 0.2365882365};
        return true;
    }
    if (u == QLatin1String("pt") || u == QLatin1String("pint") || u == QLatin1String("pints"))
    {
        out = {UnitCategory::Volume, QStringLiteral("pt"), 0.473176473};
        return true;
    }
    if (u == QLatin1String("qt") || u == QLatin1String("quart") || u == QLatin1String("quarts"))
    {
        out = {UnitCategory::Volume, QStringLiteral("qt"), 0.946352946};
        return true;
    }
    if (u == QLatin1String("gal") || u == QLatin1String("gallon") || u == QLatin1String("gallons"))
    {
        out = {UnitCategory::Volume, QStringLiteral("gal"), 3.785411784};
        return true;
    }

    // Data (base: byte, SI 1000 vs IEC 1024)
    if (u == QLatin1String("b") || u == QLatin1String("byte") || u == QLatin1String("bytes"))
    {
        out = {UnitCategory::Data, QStringLiteral("B"), 1.0};
        return true;
    }
    if (u == QLatin1String("kb"))
    {
        out = {UnitCategory::Data, QStringLiteral("KB"), 1e3};
        return true;
    }
    if (u == QLatin1String("mb"))
    {
        out = {UnitCategory::Data, QStringLiteral("MB"), 1e6};
        return true;
    }
    if (u == QLatin1String("gb"))
    {
        out = {UnitCategory::Data, QStringLiteral("GB"), 1e9};
        return true;
    }
    if (u == QLatin1String("tb"))
    {
        out = {UnitCategory::Data, QStringLiteral("TB"), 1e12};
        return true;
    }
    if (u == QLatin1String("kib"))
    {
        out = {UnitCategory::Data, QStringLiteral("KiB"), 1024.0};
        return true;
    }
    if (u == QLatin1String("mib"))
    {
        out = {UnitCategory::Data, QStringLiteral("MiB"), 1024.0 * 1024.0};
        return true;
    }
    if (u == QLatin1String("gib"))
    {
        out = {UnitCategory::Data, QStringLiteral("GiB"), 1024.0 * 1024.0 * 1024.0};
        return true;
    }
    if (u == QLatin1String("tib"))
    {
        out = {UnitCategory::Data, QStringLiteral("TiB"), 1024.0 * 1024.0 * 1024.0 * 1024.0};
        return true;
    }

    // Time (base: second)
    if (u == QLatin1String("ms"))
    {
        out = {UnitCategory::Time, QStringLiteral("ms"), 0.001};
        return true;
    }
    if (u == QLatin1String("s") || u == QLatin1String("sec") || u == QLatin1String("secs") ||
        u == QLatin1String("second") || u == QLatin1String("seconds"))
    {
        out = {UnitCategory::Time, QStringLiteral("s"), 1.0};
        return true;
    }
    if (u == QLatin1String("min") || u == QLatin1String("mins") || u == QLatin1String("minute") ||
        u == QLatin1String("minutes"))
    {
        out = {UnitCategory::Time, QStringLiteral("min"), 60.0};
        return true;
    }
    if (u == QLatin1String("h") || u == QLatin1String("hr") || u == QLatin1String("hrs") ||
        u == QLatin1String("hour") || u == QLatin1String("hours"))
    {
        out = {UnitCategory::Time, QStringLiteral("hours"), 3600.0};
        return true;
    }
    if (u == QLatin1String("d") || u == QLatin1String("day") || u == QLatin1String("days"))
    {
        out = {UnitCategory::Time, QStringLiteral("days"), 86400.0};
        return true;
    }
    if (u == QLatin1String("wk") || u == QLatin1String("week") || u == QLatin1String("weeks"))
    {
        out = {UnitCategory::Time, QStringLiteral("weeks"), 604800.0};
        return true;
    }

    return false;
}

bool convertUnits(double value, const UnitInfo& from, const UnitInfo& to, double& out)
{
    if (from.category == UnitCategory::None || from.category != to.category)
    {
        return false;
    }
    if (from.category == UnitCategory::Temperature)
    {
        double celsius = value;
        if (from.canonicalLabel == QLatin1String("F"))
        {
            celsius = (value - 32.0) * 5.0 / 9.0;
        }
        else if (from.canonicalLabel == QLatin1String("K"))
        {
            celsius = value - 273.15;
        }
        if (to.canonicalLabel == QLatin1String("F"))
        {
            out = celsius * 9.0 / 5.0 + 32.0;
        }
        else if (to.canonicalLabel == QLatin1String("K"))
        {
            out = celsius + 273.15;
        }
        else
        {
            out = celsius;
        }
        return std::isfinite(out);
    }
    out = (value * from.factorToBase) / to.factorToBase;
    return std::isfinite(out);
}

QString formatNumber(double value)
{
    if (!std::isfinite(value))
    {
        return QString();
    }
    if (std::fabs(value) < 1e-12)
    {
        value = 0.0;
    }
    if (std::fabs(value) <= 1e12 && std::fabs(value - std::llround(value)) < 1e-9)
    {
        return QString::number(static_cast<qlonglong>(std::llround(value)));
    }
    QString s = QString::number(value, 'f', 6);
    while (s.endsWith(QLatin1Char('0')))
    {
        s.chop(1);
    }
    if (s.endsWith(QLatin1Char('.')))
    {
        s.chop(1);
    }
    return s;
}

QString stripLinePrefix(const QString& line)
{
    static const QRegularExpression kPrefixRe(
        QStringLiteral("^\\s*(?:[-*]\\s+\\[[ xX]\\]\\s+|[-*\u2013]\\s+|\\d+\\.\\s+|>\\s+|#{1,6}\\s+)"));
    QString s = line;
    s.remove(kPrefixRe);
    return s.trimmed();
}

enum class TokKind
{
    Number,
    Ident,
    Plus,
    Minus,
    Star,
    Slash,
    Percent,
    Caret,
    LParen,
    RParen,
    Comma,
    End,
};

struct Token
{
    TokKind kind = TokKind::End;
    double number = 0.0;
    QString ident;
};

bool tokenize(const QString& src, std::vector<Token>& tokens, QString& err)
{
    tokens.clear();
    int i = 0;
    const int n = src.size();
    while (i < n)
    {
        if (static_cast<int>(tokens.size()) >= kMaxTokens)
        {
            err = QStringLiteral("Expression too long");
            return false;
        }
        const QChar ch = src[i];
        if (ch.isSpace() || ch == QLatin1Char(','))
        {
            // Keep comma only when likely function arg separator vs thousands separator.
            if (ch == QLatin1Char(','))
            {
                const bool prevDigit = (i > 0 && src[i - 1].isDigit());
                const bool nextThreeDigits =
                    (i + 3 < n && src[i + 1].isDigit() && src[i + 2].isDigit() && src[i + 3].isDigit() &&
                     (i + 4 >= n || !src[i + 4].isDigit()));
                if (prevDigit && nextThreeDigits && !tokens.empty() && tokens.back().kind == TokKind::Number)
                {
                    // Re-absorb as thousands separator in a plain literal? Safer: skip here by handling in number loop.
                    tokens.push_back({TokKind::Comma, 0.0, QString()});
                }
                else
                {
                    tokens.push_back({TokKind::Comma, 0.0, QString()});
                }
            }
            ++i;
            continue;
        }
        // Skip currency symbols inline if immediately followed by digit/paren
        if ((ch == QLatin1Char('$') || ch == QChar(0x00A3) || ch == QChar(0x20AC)) && i + 1 < n &&
            (src[i + 1].isDigit() || src[i + 1] == QLatin1Char('(') || src[i + 1] == QLatin1Char('.')))
        {
            ++i;
            continue;
        }
        if (ch.isDigit() || (ch == QLatin1Char('.') && i + 1 < n && src[i + 1].isDigit()))
        {
            QString numStr;
            bool seenDot = false;
            while (i < n)
            {
                const QChar nc = src[i];
                if (nc.isDigit())
                {
                    numStr.append(nc);
                    ++i;
                }
                else if (nc == QLatin1Char('.') && !seenDot)
                {
                    seenDot = true;
                    numStr.append(nc);
                    ++i;
                }
                else if (nc == QLatin1Char(',') && !seenDot && i + 3 < n && src[i + 1].isDigit() &&
                         src[i + 2].isDigit() && src[i + 3].isDigit() &&
                         (i + 4 >= n || !src[i + 4].isDigit()))
                {
                    ++i;
                }
                else
                {
                    break;
                }
            }
            bool ok = false;
            const double val = numStr.toDouble(&ok);
            if (!ok || !std::isfinite(val))
            {
                err = QStringLiteral("Invalid number");
                return false;
            }
            tokens.push_back({TokKind::Number, val, QString()});
            continue;
        }
        if (ch.isLetter() || ch == QLatin1Char('_'))
        {
            const int start = i;
            while (i < n && (src[i].isLetterOrNumber() || src[i] == QLatin1Char('_')))
            {
                ++i;
            }
            tokens.push_back({TokKind::Ident, 0.0, src.mid(start, i - start).toLower()});
            continue;
        }
        switch (ch.unicode())
        {
        case '+':
            tokens.push_back({TokKind::Plus, 0.0, QString()});
            break;
        case '-':
        case 0x2212: // Unicode minus
            tokens.push_back({TokKind::Minus, 0.0, QString()});
            break;
        case '*':
        case 0x00D7: // ×
            tokens.push_back({TokKind::Star, 0.0, QString()});
            break;
        case '/':
        case 0x00F7: // ÷
            tokens.push_back({TokKind::Slash, 0.0, QString()});
            break;
        case '%':
            tokens.push_back({TokKind::Percent, 0.0, QString()});
            break;
        case '^':
            tokens.push_back({TokKind::Caret, 0.0, QString()});
            break;
        case '(':
            tokens.push_back({TokKind::LParen, 0.0, QString()});
            break;
        case ')':
            tokens.push_back({TokKind::RParen, 0.0, QString()});
            break;
        default:
            err = QStringLiteral("Unexpected character");
            return false;
        }
        ++i;
    }
    tokens.push_back({TokKind::End, 0.0, QString()});
    return true;
}

class Parser
{
  public:
    Parser(const std::vector<Token>& tokens, const QHash<QString, double>& vars)
        : m_tokens(tokens), m_vars(vars)
    {
    }

    bool parse(double& out, QString& err)
    {
        if (!parseAddSub(out, 0, err))
        {
            return false;
        }
        if (peek().kind != TokKind::End)
        {
            err = QStringLiteral("Unexpected token");
            return false;
        }
        if (!std::isfinite(out))
        {
            err = QStringLiteral("Result out of range");
            return false;
        }
        return true;
    }

  private:
    const Token& peek() const { return m_tokens[m_pos]; }
    const Token& advance() { return m_tokens[m_pos++]; }

    bool parseAddSub(double& out, int depth, QString& err)
    {
        if (depth > kMaxDepth)
        {
            err = QStringLiteral("Expression too deep");
            return false;
        }
        if (!parseMulDiv(out, depth + 1, err))
        {
            return false;
        }
        while (peek().kind == TokKind::Plus || peek().kind == TokKind::Minus)
        {
            const TokKind op = advance().kind;
            double rhs = 0.0;
            if (!parseMulDiv(rhs, depth + 1, err))
            {
                return false;
            }
            // Handle trailing percentage like `200 + 15%` -> `200 * 1.15`
            if (peek().kind == TokKind::Percent)
            {
                advance();
                rhs = out * (rhs / 100.0);
            }
            out = (op == TokKind::Plus) ? (out + rhs) : (out - rhs);
        }
        return true;
    }

    bool parseMulDiv(double& out, int depth, QString& err)
    {
        if (depth > kMaxDepth)
        {
            err = QStringLiteral("Expression too deep");
            return false;
        }
        if (!parsePower(out, depth + 1, err))
        {
            return false;
        }
        while (peek().kind == TokKind::Star || peek().kind == TokKind::Slash || peek().kind == TokKind::Percent)
        {
            const TokKind op = peek().kind;
            if (op == TokKind::Percent)
            {
                // Stop if '%' belongs to outer add/sub trailing percent (e.g. 200 + 15%).
                // Inside mul/div only treat '%' as modulo if followed by a primary-starting token.
                const TokKind next = (m_pos + 1 < m_tokens.size()) ? m_tokens[m_pos + 1].kind : TokKind::End;
                const bool hasRhs = (next == TokKind::Number || next == TokKind::Ident || next == TokKind::LParen ||
                                     next == TokKind::Plus || next == TokKind::Minus);
                if (!hasRhs)
                {
                    break;
                }
            }
            advance();
            double rhs = 0.0;
            if (!parsePower(rhs, depth + 1, err))
            {
                return false;
            }
            if (op == TokKind::Star)
            {
                out *= rhs;
            }
            else if (op == TokKind::Slash)
            {
                if (std::fabs(rhs) < 1e-15)
                {
                    err = QStringLiteral("Division by zero");
                    return false;
                }
                out /= rhs;
            }
            else
            {
                if (std::fabs(rhs) < 1e-15)
                {
                    err = QStringLiteral("Modulo by zero");
                    return false;
                }
                out = std::fmod(out, rhs);
            }
        }
        return true;
    }

    bool parsePower(double& out, int depth, QString& err)
    {
        if (depth > kMaxDepth)
        {
            err = QStringLiteral("Expression too deep");
            return false;
        }
        double base = 0.0;
        if (!parseUnary(base, depth + 1, err))
        {
            return false;
        }
        if (peek().kind == TokKind::Caret)
        {
            advance();
            double exp = 0.0;
            if (!parsePower(exp, depth + 1, err))
            {
                return false;
            }
            out = std::pow(base, exp);
            return std::isfinite(out);
        }
        out = base;
        return true;
    }

    bool parseUnary(double& out, int depth, QString& err)
    {
        if (depth > kMaxDepth)
        {
            err = QStringLiteral("Expression too deep");
            return false;
        }
        if (peek().kind == TokKind::Plus)
        {
            advance();
            return parseUnary(out, depth + 1, err);
        }
        if (peek().kind == TokKind::Minus)
        {
            advance();
            if (!parseUnary(out, depth + 1, err))
            {
                return false;
            }
            out = -out;
            return true;
        }
        return parsePrimary(out, depth + 1, err);
    }

    bool parsePrimary(double& out, int depth, QString& err)
    {
        if (depth > kMaxDepth)
        {
            err = QStringLiteral("Expression too deep");
            return false;
        }
        const Token& t = peek();
        if (t.kind == TokKind::Number)
        {
            advance();
            out = t.number;
            return true;
        }
        if (t.kind == TokKind::LParen)
        {
            advance();
            if (!parseAddSub(out, depth + 1, err))
            {
                return false;
            }
            if (peek().kind != TokKind::RParen)
            {
                err = QStringLiteral("Missing closing parenthesis");
                return false;
            }
            advance();
            return true;
        }
        if (t.kind == TokKind::Ident)
        {
            const QString name = advance().ident;
            if (peek().kind == TokKind::LParen)
            {
                advance();
                std::vector<double> args;
                if (peek().kind != TokKind::RParen)
                {
                    while (true)
                    {
                        double arg = 0.0;
                        if (!parseAddSub(arg, depth + 1, err))
                        {
                            return false;
                        }
                        args.push_back(arg);
                        if (peek().kind == TokKind::Comma)
                        {
                            advance();
                            continue;
                        }
                        break;
                    }
                }
                if (peek().kind != TokKind::RParen)
                {
                    err = QStringLiteral("Missing closing parenthesis");
                    return false;
                }
                advance();
                return evalFunc(name, args, out, err);
            }
            if (name == QLatin1String("pi"))
            {
                out = 3.14159265358979323846;
                return true;
            }
            if (name == QLatin1String("e"))
            {
                out = 2.71828182845904523536;
                return true;
            }
            if (m_vars.contains(name))
            {
                out = m_vars.value(name);
                return true;
            }
            err = QStringLiteral("Unknown variable: %1").arg(name);
            return false;
        }
        err = QStringLiteral("Invalid expression");
        return false;
    }

    static bool evalFunc(const QString& name, const std::vector<double>& args, double& out, QString& err)
    {
        if (args.size() == 1)
        {
            const double x = args[0];
            if (name == QLatin1String("sqrt"))
            {
                if (x < 0.0)
                {
                    err = QStringLiteral("sqrt domain error");
                    return false;
                }
                out = std::sqrt(x);
                return true;
            }
            if (name == QLatin1String("abs"))
            {
                out = std::fabs(x);
                return true;
            }
            if (name == QLatin1String("round"))
            {
                out = std::round(x);
                return true;
            }
            if (name == QLatin1String("floor"))
            {
                out = std::floor(x);
                return true;
            }
            if (name == QLatin1String("ceil"))
            {
                out = std::ceil(x);
                return true;
            }
            if (name == QLatin1String("sin"))
            {
                out = std::sin(x);
                return true;
            }
            if (name == QLatin1String("cos"))
            {
                out = std::cos(x);
                return true;
            }
            if (name == QLatin1String("tan"))
            {
                out = std::tan(x);
                return true;
            }
            if (name == QLatin1String("log"))
            {
                if (x <= 0.0)
                {
                    err = QStringLiteral("log domain error");
                    return false;
                }
                out = std::log10(x);
                return true;
            }
            if (name == QLatin1String("ln"))
            {
                if (x <= 0.0)
                {
                    err = QStringLiteral("ln domain error");
                    return false;
                }
                out = std::log(x);
                return true;
            }
        }
        else if (args.size() == 2)
        {
            if (name == QLatin1String("min"))
            {
                out = std::fmin(args[0], args[1]);
                return true;
            }
            if (name == QLatin1String("max"))
            {
                out = std::fmax(args[0], args[1]);
                return true;
            }
            if (name == QLatin1String("round"))
            {
                const double factor = std::pow(10.0, args[1]);
                out = std::round(args[0] * factor) / factor;
                return true;
            }
        }
        err = QStringLiteral("Unknown function: %1").arg(name);
        return false;
    }

    const std::vector<Token>& m_tokens;
    const QHash<QString, double>& m_vars;
    size_t m_pos = 0;
};

} // namespace

namespace NotesMath
{

QHash<QString, double> collectVariables(const QStringList& priorLines)
{
    QHash<QString, double> vars;
    static const QRegularExpression kAssignRe(QStringLiteral("^([A-Za-z_][A-Za-z0-9_]*)\\s*=\\s*(.+)$"));

    for (const QString& rawLine : priorLines)
    {
        const QString trimmed = rawLine.trimmed();
        if (trimmed.isEmpty() || trimmed.startsWith(QLatin1Char('#')) || trimmed.contains(QLatin1String("://")))
        {
            continue;
        }
        const QString clean = stripLinePrefix(trimmed);
        const auto m = kAssignRe.match(clean);
        if (!m.hasMatch())
        {
            continue;
        }
        const QString name = m.captured(1).toLower();
        if (name == QLatin1String("pi") || name == QLatin1String("e"))
        {
            continue;
        }
        const QString rhs = m.captured(2).trimmed();
        const EvalResult res = evaluateExpression(rhs, vars);
        if (res.ok)
        {
            vars.insert(name, res.value);
        }
    }
    return vars;
}

namespace
{
constexpr int kMaxMathInputChars = 2048;
constexpr int kMaxUnitConversionDepth = 4;

EvalResult evaluateExpressionImpl(const QString& exprRaw, const QHash<QString, double>& vars, int depth)
{
    EvalResult res;
    if (depth > kMaxUnitConversionDepth)
    {
        res.error = QStringLiteral("Conversion nesting limit exceeded");
        return res;
    }
    if (exprRaw.size() > kMaxMathInputChars)
    {
        res.error = QStringLiteral("Expression too long");
        return res;
    }
    QString expr = exprRaw.trimmed();
    if (expr.isEmpty())
    {
        res.error = QStringLiteral("Empty expression");
        return res;
    }

    // Detect unit conversion: `<expr> <fromUnit> to|in <toUnit>`
    static const QRegularExpression kConvRe(
        QStringLiteral("^(.+?)\\s+([A-Za-z]+)\\s+(?:to|in)\\s+([A-Za-z]+)$"),
        QRegularExpression::CaseInsensitiveOption);
    const auto convMatch = kConvRe.match(expr);
    if (convMatch.hasMatch())
    {
        UnitInfo fromUnit;
        UnitInfo toUnit;
        if (lookupUnit(convMatch.captured(2), fromUnit) && lookupUnit(convMatch.captured(3), toUnit))
        {
            const EvalResult baseRes = evaluateExpressionImpl(convMatch.captured(1), vars, depth + 1);
            if (!baseRes.ok)
            {
                return baseRes;
            }
            double converted = 0.0;
            if (!convertUnits(baseRes.value, fromUnit, toUnit, converted))
            {
                res.error = QStringLiteral("Incompatible units");
                return res;
            }
            res.ok = true;
            res.value = converted;
            res.unit = toUnit.canonicalLabel;
            res.formatted = formatNumber(converted) + QLatin1Char(' ') + toUnit.canonicalLabel;
            return res;
        }
    }

    // Detect optional leading currency prefix (preserve when no unit conversion).
    QString currencyPrefix;
    if (!expr.isEmpty())
    {
        const QChar c0 = expr[0];
        if (c0 == QLatin1Char('$') || c0 == QChar(0x00A3) || c0 == QChar(0x20AC))
        {
            currencyPrefix = QString(c0);
        }
    }

    // Expand `X% of Y` -> `((X) / 100.0) * (Y)`
    static const QRegularExpression kPercentOfRe(
        QStringLiteral("([0-9]+(?:\\.[0-9]+)?)\\s*%\\s+of\\s+(.+)"),
        QRegularExpression::CaseInsensitiveOption);
    const auto pctOfMatch = kPercentOfRe.match(expr);
    if (pctOfMatch.hasMatch())
    {
        const QString left = pctOfMatch.captured(1);
        const QString right = pctOfMatch.captured(2);
        expr = QStringLiteral("((%1) / 100) * (%2)").arg(left, right);
    }

    std::vector<Token> tokens;
    if (!tokenize(expr, tokens, res.error))
    {
        return res;
    }

    Parser parser(tokens, vars);
    double val = 0.0;
    if (!parser.parse(val, res.error))
    {
        return res;
    }

    res.ok = true;
    res.value = val;
    res.formatted = currencyPrefix + formatNumber(val);
    return res;
}
} // namespace

EvalResult evaluateExpression(const QString& exprRaw, const QHash<QString, double>& vars)
{
    return evaluateExpressionImpl(exprRaw, vars, 0);
}

EvalResult evaluateLineBeforeEquals(const QString& lineBeforeEq, const QStringList& priorLines)
{
    EvalResult res;
    if (lineBeforeEq.contains(QLatin1Char('=')))
    {
        return res; // Already contains an assignment or prior result.
    }
    const QString lhs = stripLinePrefix(lineBeforeEq);
    if (lhs.isEmpty())
    {
        return res;
    }

    const QHash<QString, double> vars = collectVariables(priorLines);

    static const QRegularExpression kHasOpRe(QStringLiteral("[+\\-*/%^()\u00D7\u00F7\u2212]"));
    static const QRegularExpression kHasConvRe(QStringLiteral("\\s+(?:to|in)\\s+[A-Za-z]+$"),
                                               QRegularExpression::CaseInsensitiveOption);
    const bool hasOperator = kHasOpRe.match(lhs).hasMatch();
    const bool hasConv = kHasConvRe.match(lhs).hasMatch();
    const QString lower = lhs.toLower();
    const bool isKnownVar = vars.contains(lower) || lower == QLatin1String("pi") || lower == QLatin1String("e");

    if (!hasOperator && !hasConv && !isKnownVar)
    {
        return res; // Ignore bare numbers/prose like `5 =` or `total =`
    }

    return evaluateExpression(lhs, vars);
}

} // namespace NotesMath
