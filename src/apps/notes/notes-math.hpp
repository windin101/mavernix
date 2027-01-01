// Pure C++ offline Math Notes evaluator (arithmetic, variables, percentages,
// standard math functions, and offline unit conversions). No network or shell calls.

#pragma once

#include <QHash>
#include <QString>
#include <QStringList>

namespace NotesMath
{

struct EvalResult
{
    bool ok = false;
    double value = 0.0;
    QString formatted;
    QString unit;
    QString error;
};

QHash<QString, double> collectVariables(const QStringList& priorLines);
EvalResult evaluateExpression(const QString& exprRaw, const QHash<QString, double>& vars = {});
EvalResult evaluateLineBeforeEquals(const QString& lineBeforeEq, const QStringList& priorLines);

} // namespace NotesMath
