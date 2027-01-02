#include "calculator-engine.hpp"

#include <QtTest>
#include <cmath>

class TestCalculatorEngine : public QObject
{
    Q_OBJECT

  private slots:
    void basicPrecedenceAndParens()
    {
        bool ok = false;
        QCOMPARE(CalculatorEngine::evaluateExpression(QStringLiteral("2 + 3 * 4"), CalculatorEngine::AngleUnit::Degrees, &ok), 14.0);
        QVERIFY(ok);
        QCOMPARE(CalculatorEngine::evaluateExpression(QStringLiteral("(2 + 3) * 4"), CalculatorEngine::AngleUnit::Degrees, &ok), 20.0);
        QVERIFY(ok);
        QCOMPARE(CalculatorEngine::evaluateExpression(QStringLiteral("10 - 3 - 2"), CalculatorEngine::AngleUnit::Degrees, &ok), 5.0);
        QVERIFY(ok);
        QCOMPARE(CalculatorEngine::evaluateExpression(QStringLiteral("2^3^2"), CalculatorEngine::AngleUnit::Degrees, &ok), 512.0);
        QVERIFY(ok);
    }

    void divideByZeroErrors()
    {
        bool ok = true;
        QString err;
        CalculatorEngine::evaluateExpression(QStringLiteral("5 / 0"), CalculatorEngine::AngleUnit::Degrees, &ok, &err);
        QVERIFY(!ok);
        QVERIFY(!err.isEmpty());
    }

    void scientificFunctions()
    {
        bool ok = false;
        QVERIFY(std::abs(CalculatorEngine::evaluateExpression(QStringLiteral("sin(30)"), CalculatorEngine::AngleUnit::Degrees, &ok) - 0.5) < 1e-9);
        QVERIFY(ok);
        QVERIFY(std::abs(CalculatorEngine::evaluateExpression(QStringLiteral("cos(pi)"), CalculatorEngine::AngleUnit::Radians, &ok) + 1.0) < 1e-9);
        QVERIFY(ok);
        QVERIFY(std::abs(CalculatorEngine::evaluateExpression(QStringLiteral("log10(1000)"), CalculatorEngine::AngleUnit::Degrees, &ok) - 3.0) < 1e-9);
        QVERIFY(ok);
        QVERIFY(std::abs(CalculatorEngine::evaluateExpression(QStringLiteral("sqrt(81)"), CalculatorEngine::AngleUnit::Degrees, &ok) - 9.0) < 1e-9);
        QVERIFY(ok);
        QCOMPARE(CalculatorEngine::evaluateExpression(QStringLiteral("5!"), CalculatorEngine::AngleUnit::Degrees, &ok), 120.0);
        QVERIFY(ok);
    }

    void memoryAndHistory()
    {
        CalculatorEngine eng;
        eng.setExpression(QStringLiteral("12 + 8"));
        eng.evaluate();
        QCOMPARE(eng.display(), QStringLiteral("20"));
        QCOMPARE(eng.history().size(), 1);
        eng.memoryAdd();
        QVERIFY(eng.hasMemory());
        eng.setExpression(QStringLiteral("5"));
        eng.memorySubtract();
        eng.memoryRecall();
        QCOMPARE(eng.display(), QStringLiteral("15"));
        eng.memoryClear();
        QVERIFY(!eng.hasMemory());
    }

    void programmerBitwiseAndBases()
    {
        bool ok = false;
        QCOMPARE(CalculatorEngine::evaluateBitwise(QStringLiteral("AND"), 0b1100, 0b1010, &ok), uint64_t(0b1000));
        QVERIFY(ok);
        QCOMPARE(CalculatorEngine::evaluateBitwise(QStringLiteral("OR"), 0b1100, 0b1010, &ok), uint64_t(0b1110));
        QCOMPARE(CalculatorEngine::evaluateBitwise(QStringLiteral("XOR"), 0b1100, 0b1010, &ok), uint64_t(0b0110));
        QCOMPARE(CalculatorEngine::evaluateBitwise(QStringLiteral("<<"), 1, 8, &ok), uint64_t(256));
        QCOMPARE(CalculatorEngine::evaluateBitwise(QStringLiteral(">>"), 256, 4, &ok), uint64_t(16));

        CalculatorEngine eng;
        eng.setMode(CalculatorEngine::Mode::Programmer);
        eng.setBase(CalculatorEngine::Base::Hex);
        eng.setExpression(QStringLiteral("FF"));
        QCOMPARE(eng.formatBase(CalculatorEngine::Base::Dec), QStringLiteral("255"));
        QCOMPARE(eng.formatBase(CalculatorEngine::Base::Oct), QStringLiteral("377"));
        QCOMPARE(eng.formatBase(CalculatorEngine::Base::Bin), QStringLiteral("11111111"));
    }
};

QTEST_MAIN(TestCalculatorEngine)
#include "test-calculator-engine.moc"
