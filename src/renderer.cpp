#include "renderer.h"

#include "latex.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimer>
#include <QtEndian>
#include <algorithm>
#include <sys/resource.h>

namespace {

constexpr rlim_t memoryLimit = rlim_t(2) << 30;

QString typstString(const QString &text) {
    QString quoted = "\"";
    for (const QChar c : text) {
        if (c == '\\' || c == '"')
            quoted += '\\';
        if (c == '\n')
            quoted += "\\n";
        else if (c == '\t')
            quoted += ' ';
        else if (c.unicode() >= 0x20)
            quoted += c;
    }
    return quoted + '"';
}

QString typstColor(const QColor &color) {
    return color.isValid() ? "rgb(\"" + color.name() + "\")" : QString("none");
}

// The first error in Typst's short diagnostics, without its place in the
// document around the equation, which the user never sees.
QString firstError(const QString &output) {
    static const QRegularExpression error("(?:^|\\s)error: (.+)$", QRegularExpression::MultilineOption);
    const auto match = error.match(output);
    QString message = match.hasMatch() ? match.captured(1).trimmed() : output.trimmed();
    // MiTeX's own errors arrive wrapped in Typst's.
    message.remove("plugin errored with: ");
    if (message.startsWith("error: "))
        message.remove(0, 7);
    return message;
}

// Typst leaves the resolution out, and apps then take a PNG for a screen's 96
// pixels to the inch and paste it six times too large.
QByteArray withResolution(const QByteArray &png, int pixelsPerInch) {
    // The signature and the header chunk, which this one must follow.
    constexpr int start = 33;
    if (png.size() < start)
        return png;
    auto number = [](quint32 value) {
        QByteArray bytes(4, 0);
        qToBigEndian(value, bytes.data());
        return bytes;
    };
    const quint32 perMeter = qRound(pixelsPerInch / 0.0254);
    const QByteArray chunk = "pHYs" + number(perMeter) + number(perMeter) + QByteArray(1, 1);
    quint32 crc = 0xFFFFFFFF;
    for (const char byte : chunk) {
        crc ^= quint8(byte);
        for (int bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ (crc & 1 ? 0xEDB88320 : 0);
    }
    return png.left(start) + number(chunk.size() - 4) + chunk + number(~crc) + png.mid(start);
}

} // namespace

Renderer::Renderer(QObject *parent, const QString &typst, int timeout)
    : QObject(parent), m_typst(typst), m_timeout(timeout) {}

Renderer::~Renderer() {
    // Nobody is left to answer, so what still runs is stopped, not awaited.
    for (auto *process : findChildren<QProcess *>()) {
        process->disconnect();
        process->kill();
        process->waitForFinished(1000);
    }
}

QString Renderer::withoutDelimiters(const QString &source, bool latex) {
    const QString text = source.trimmed();
    QList<QPair<QString, QString>> pairs{{"$$", "$$"}, {"$", "$"}};
    if (latex)
        pairs << qMakePair(QString("\\["), QString("\\]")) << qMakePair(QString("\\("), QString("\\)"));
    for (const auto &[open, close] : pairs) {
        if (text.size() < open.size() + close.size() || !text.startsWith(open) || !text.endsWith(close))
            continue;
        const QString inner = text.mid(open.size(), text.size() - open.size() - close.size());
        // "$a$ and $b$" is two equations, not one in delimiters.
        if (!inner.contains(open) && !inner.contains(close) && !inner.endsWith('\\'))
            return inner.trimmed();
    }
    return text;
}

bool Renderer::needsSystemFonts(const QString &source) {
    for (const char32_t c : source.toUcs4()) {
        const auto script = QChar::script(c);
        if (script != QChar::Script_Common && script != QChar::Script_Inherited && script != QChar::Script_Latin
            && script != QChar::Script_Greek)
            return true;
        // Emoji and pictographs belong to no script.
        if (c >= 0x1F000 || (c >= 0x2600 && c <= 0x27BF) || (c >= 0x2B00 && c <= 0x2BFF))
            return true;
    }
    return false;
}

// The equation goes in as a string that Typst evaluates, so nothing in it can
// close the document around it.
QString Renderer::document(const Equation &equation) {
    const QString bare = withoutDelimiters(equation.source, equation.latex);
    const QString source = typstString(equation.latex ? Latex::prepare(bare).source : bare);
    QString document = "#set page(width: auto, height: auto, margin: 4pt, fill: " + typstColor(equation.background)
                     + ")\n#set text(size: 12pt, fill: " + typstColor(equation.color) + ")\n";
    // Typst's shapes are black whatever the text is, unless told otherwise.
    const QString stroke = typstColor(equation.color);
    document += "#set line(stroke: " + stroke + ")\n#set table(stroke: " + stroke + ")\n";
    for (const char *shape : {"rect", "square", "circle", "ellipse"})
        document += QString("#show %1.where(stroke: auto, fill: none): set %1(stroke: %2)\n").arg(shape, stroke);
    // Typst's own choice of a fallback font leaves Arabic letters unjoined.
    document += "#show regex(\"\\p{Arabic}+\"): set text(font: (\"Noto Naskh Arabic\", \"Noto Sans Arabic\"))\n";
    if (equation.latex)
        document += "#import \"/latex.typ\": latex\n#latex(" + source + ")\n";
    else
        document += "#math.equation(block: true, eval(" + source + ", mode: \"math\"))\n";
    return document;
}

// Typst reads packages from the disk, so MiTeX is written out of the binary
// into a folder that is also the only one whose files the document can read.
// (A Typst equation may still #import a published package, which Typst
// downloads.) An app left open for days can find its folder cleaned out of
// /tmp, so it is checked every time.
bool Renderer::unpackMitex() {
    static const QStringList files{"latex.typ", "lib.typ", "mitex.typ", "mitex.wasm", "specs/mod.typ", "specs/prelude.typ",
                                   "specs/latex/standard.typ"};
    if (m_root && std::all_of(files.begin(), files.end(), [this](const QString &name) {
            return QFileInfo::exists(m_root->filePath(name)); }))
        return true;
    m_root = std::make_unique<QTemporaryDir>();
    if (!m_root->isValid()) {
        m_root.reset();
        return false;
    }
    for (const QString &name : files) {
        const QString path = m_root->filePath(name);
        QFile from(":/mitex/" + name), to(path);
        if (!QDir().mkpath(QFileInfo(path).absolutePath()) || !from.open(QIODevice::ReadOnly)
            || !to.open(QIODevice::WriteOnly) || to.write(from.readAll()) != from.size()) {
            m_root.reset();
            return false;
        }
    }
    return true;
}

void Renderer::render(const Equation &equation, Format format, const Callback &done, int pixelsPerInch) {
    auto answer = [this, done](const Result &result) {
        QTimer::singleShot(0, this, [done, result] { done(result); });
    };
    // Looked up every time, so installing Typst needs no restart.
    const QString typst = m_typst.isEmpty() ? QStandardPaths::findExecutable("typst") : m_typst;
    if (typst.isEmpty())
        return answer({{}, Failure::MissingTypst, {}});
    if (!unpackMitex())
        return answer({{}, Failure::CannotRun, QDir::tempPath()});

    auto *process = new QProcess(this);
    auto *timeout = new QTimer(process);
    timeout->setSingleShot(true);
    connect(timeout, &QTimer::timeout, process, [process] {
        process->setProperty("timedOut", true);
        process->kill();
    });
    connect(process, &QProcess::errorOccurred, this, [process, done](QProcess::ProcessError error) {
        // Every other error is followed by finished().
        if (error != QProcess::FailedToStart)
            return;
        process->deleteLater();
        if (QFileInfo::exists(process->program()))
            done({{}, Failure::CannotRun, process->errorString()});
        else
            done({{}, Failure::MissingTypst, {}});
    });
    connect(process, &QProcess::finished, this, [process, done, format, pixelsPerInch](int code, QProcess::ExitStatus status) {
        process->deleteLater();
        if (process->property("timedOut").toBool())
            done({{}, Failure::TimedOut, {}});
        else if (code != 0 || status != QProcess::NormalExit)
            done({{}, Failure::Rejected, firstError(QString::fromUtf8(process->readAllStandardError()))});
        else
            done({format == Format::Png ? withResolution(process->readAllStandardOutput(), pixelsPerInch)
                                        : process->readAllStandardOutput(), Failure::None, {}});
    });
    QStringList arguments{"compile", "--root", m_root->path(), "--diagnostic-format", "short", "--format",
                          format == Format::Svg ? "svg" : "png", "--ppi", QString::number(pixelsPerInch)};
    // Finding the system's fonts takes three times as long as the rest of a
    // render, and Typst carries its own for math.
    if (!needsSystemFonts(equation.source))
        arguments << "--ignore-system-fonts";
    // A few pasted characters can ask for any amount of memory, and every edit
    // renders, so Typst fails before the desktop does.
    process->setChildProcessModifier([] {
        const rlimit limit{memoryLimit, memoryLimit};
        setrlimit(RLIMIT_AS, &limit);
    });
    process->start(typst, arguments << "-" << "-");
    process->write(document(equation).toUtf8());
    process->closeWriteChannel();
    timeout->start(m_timeout);
}
