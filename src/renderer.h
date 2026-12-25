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
    enum class Failure { None, MissingTypst, TimedOut, Rejected };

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
        // What Typst said, in its own words, when it rejected the equation.
        QString message;
    };

    using Callback = std::function<void(const Result &)>;

    // Tests pass their own command and a shorter timeout.
    explicit Renderer(QObject *parent = nullptr, const QString &typst = {}, int timeout = 10000);
    ~Renderer() override;

    // Runs in the background and answers once, from the event loop.
    void render(const Equation &equation, Format format, const Callback &done);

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
