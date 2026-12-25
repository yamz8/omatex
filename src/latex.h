#pragma once

#include <QString>
#include <QStringList>

// Rewrites the LaTeX that MiTeX gets wrong, or doesn't know, into LaTeX it
// reads right. What has no such form becomes an array whose column text is a
// code that latex.typ, beside this file, draws by.
namespace Latex {

struct Prepared {
    QString source;
    // What can't be drawn and is dropped, as the user wrote it.
    QStringList leftOut;
};

Prepared prepare(const QString &source);

} // namespace Latex
