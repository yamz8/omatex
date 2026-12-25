#pragma once

#include <QByteArray>
#include <QColor>
#include <QObject>
#include <QString>
#include <QTemporaryDir>
#include <functional>
#include <memory>

// Turns an equation into an SVG or PNG by running Typst, which reads LaTeX
// through the bundled MiTeX package. It knows nothing about the window, so
// another app can take it as it is.
class Renderer : public QObject {
    Q_OBJECT

public:
    enum class Format { Svg, Png };
    enum class Failure { None, MissingTypst, CannotRun, TimedOut, Rejected };

    struct Equation {
        QString source;
        bool latex = true;
        QColor color = Qt::black;
        // Invalid leaves the background transparent.
        QColor background;

        bool operator==(const Equation &other) const {
            return source == other.source && latex == other.latex && color == other.color
                && background == other.background;
        }
    };

    struct Result {
        QByteArray data;
        Failure failure = Failure::None;
        // What Typst said, in its own words, when it rejected the equation, or
        // the system when Typst can't run.
        QString message;
    };

    using Callback = std::function<void(const Result &)>;

    // Tests pass their own command and a shorter timeout.
    explicit Renderer(QObject *parent = nullptr, const QString &typst = {}, int timeout = 10000);
    ~Renderer() override;

    // Large enough to stay sharp on a projected slide: 12pt type is 100 px
    // tall.
    static constexpr int copyResolution = 600;

    // Runs in the background and answers once, from the event loop.
    void render(const Equation &equation, Format format, const Callback &done, int pixelsPerInch = copyResolution);

    // The commands in a LaTeX equation that MiTeX leaves out without an error.
    static QStringList leftOut(const QString &latex);

    // The Typst document for an equation, and the equation without the
    // delimiters ($…$, \[…\]) it was pasted with.
    static QString document(const Equation &equation);
    // Whether it has letters Typst's own fonts may lack.
    static bool needsSystemFonts(const QString &source);
    static QString withoutDelimiters(const QString &source, bool latex);

private:
    bool unpackMitex();

    QString m_typst;
    int m_timeout;
    std::unique_ptr<QTemporaryDir> m_root;
};
