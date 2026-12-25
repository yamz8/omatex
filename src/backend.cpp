#include "backend.h"

#include "latex.h"

#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMimeData>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
#include <QWindow>
#include <algorithm>

Backend::Backend(QObject *parent, const QString &stateFile, const QString &typst)
    : QObject(parent),
      m_stateFile(!stateFile.isEmpty() ? stateFile
                                       : QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation)
                                             + "/omatex/equation.json"),
      m_renderer(nullptr, typst) {
    m_refresh.setSingleShot(true);
    m_refresh.setInterval(60);
    connect(&m_refresh, &QTimer::timeout, this, &Backend::refresh);
    m_save.setSingleShot(true);
    m_save.setInterval(500);
    connect(&m_save, &QTimer::timeout, this, &Backend::save);

    // On Wayland a copy lives only as long as the app that made it, and
    // copying and then quitting is what this app is for. So the app stays,
    // windowless, until something else is copied.
    QClipboard *clipboard = QGuiApplication::clipboard();
    connect(clipboard, &QClipboard::dataChanged, this, [this, clipboard] {
        // Whatever was copied since, here or elsewhere, is what the user wants.
        if (!m_copying)
            ++m_copyTurn;
        // The editor's own Ctrl+C counts too.
        if (m_copying || clipboard->ownsClipboard()) {
            if (!m_clipboardLock)
                m_clipboardLock = std::make_unique<QEventLoopLocker>();
        } else {
            m_clipboardLock.reset();
        }
    });

    // Coming back from installing Typst, or from making room on the disk.
    connect(qGuiApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
        if (state != Qt::ApplicationActive)
            return;
        if (m_failure == Renderer::Failure::MissingTypst)
            refresh();
        if (m_saveFailed)
            save();
    });

    load();
    refresh();
}

Backend::~Backend() {
    save();
}

void Backend::setLatexSource(const QString &source) {
    if (source == m_latexSource)
        return;
    m_latexSource = source;
    edited("latex");
    emit sourceChanged();
    emit canCopyChanged();
}

void Backend::setTypstSource(const QString &source) {
    if (source == m_typstSource)
        return;
    m_typstSource = source;
    edited("typst");
    emit sourceChanged();
    emit canCopyChanged();
}

// Each language keeps its own text: neither can be read as the other, and
// switching shouldn't lose anything.
void Backend::setLatex(bool latex) {
    if (latex == m_latex)
        return;
    m_latex = latex;
    edited("language");
    emit latexChanged();
    emit sourceChanged();
    emit canCopyChanged();
}

void Backend::setColor(const QColor &color) {
    if (!color.isValid() || color == m_color)
        return;
    m_color = color;
    edited("color");
    // Nothing shows on a fill of its own color.
    if (m_fill == color) {
        m_fill = QColor();
        edited("fill");
    }
    emit lookChanged();
}

void Backend::setTransparent(bool transparent) {
    if (transparent == m_transparent)
        return;
    m_transparent = transparent;
    edited("transparent");
    emit lookChanged();
}

// Picking one is asking for one.
void Backend::setFill(const QColor &fill) {
    if (!fill.isValid() || (!m_transparent && fill == this->fill()))
        return;
    m_fill = fill;
    m_transparent = false;
    edited("fill");
    edited("transparent");
    emit lookChanged();
}

QColor Backend::paperFor(const QColor &color) {
    return qGray(color.rgb()) < 128 ? Qt::white : Qt::black;
}

Renderer::Equation Backend::equation() const {
    return {source(), m_latex, m_color, m_transparent ? QColor() : fill()};
}

// Neither timer starts over, so typing without a pause still saves and shows.
void Backend::edited(const QString &field) {
    m_unsaved << field;
    m_judged = false;
    emit errorChanged();
    if (!m_save.isActive())
        m_save.start();
    if (!m_refresh.isActive())
        m_refresh.start();
}

// One preview renders at a time, and the newest edit made meanwhile goes next,
// so fast typing neither piles up processes nor starves the preview.
void Backend::refresh() {
    if (m_rendering) {
        m_renderAgain = true;
        return;
    }
    if (source().trimmed().isEmpty()) {
        m_preview.clear();
        emit previewChanged();
        setFailure(Renderer::Failure::None);
        return;
    }
    m_rendering = true;
    const Renderer::Equation shown = equation();
    // Drawn at a copy's size, a very long equation is slow to show and larger
    // than a graphics card takes.
    const int resolution = shown.source.size() > 600 ? 150 : Renderer::copyResolution;
    m_renderer.render(shown, Renderer::Format::Png, [this, shown, resolution](const Renderer::Result &result) {
        m_rendering = false;
        if (m_renderAgain) {
            m_renderAgain = false;
            refresh();
            // The text has moved on, and half-typed commands always fail.
            if (result.failure != Renderer::Failure::None || !m_rendering)
                return;
        }
        if (result.failure == Renderer::Failure::None) {
            m_previewPaper = shown.background.isValid() ? shown.background : paperFor(shown.color);
            m_previewResolution = resolution;
            m_previewTransparent = !shown.background.isValid();
            m_preview = "data:image/png;base64," + QString::fromLatin1(result.data.toBase64());
            emit previewChanged();
        }
        // On a failure the last good preview stays.
        setFailure(result.failure, result.message);
    }, resolution);
}

void Backend::setFailure(Renderer::Failure failure, const QString &message) {
    m_judged = !m_refresh.isActive();
    if (failure == m_failure && message == m_message)
        return;
    m_failure = failure;
    m_message = message;
    emit errorChanged();
    emit canCopyChanged();
}

QString Backend::error() const {
    switch (m_failure) {
    case Renderer::Failure::None:
        return {};
    case Renderer::Failure::MissingTypst:
        return tr("Typst is not installed. Install it with: %1").arg("omarchy-pkg-add typst");
    case Renderer::Failure::CannotRun:
        return tr("Typst can't run: %1").arg(m_message);
    case Renderer::Failure::TimedOut:
        return tr("The equation took too long to render");
    case Renderer::Failure::Rejected:
        // MiTeX's own words for these name its insides.
        if (m_latex && m_message.startsWith("missing argument"))
            return tr("A command is missing something in braces, as in %1").arg("\\frac{a}{b}");
        if (m_latex && m_message.contains("formula is not valid"))
            return tr("A $ in text has no other $ to end it. For a dollar sign, type %1").arg("\\$");
        return m_message;
    }
    return {};
}

QString Backend::notice() const {
    if (m_saveFailed)
        return tr("The equation can't be saved in %1").arg(QFileInfo(m_stateFile).absolutePath());
    if (m_latex) {
        const Latex::Mistake mistake = Latex::mistake(m_latexSource);
        switch (mistake.kind) {
        case Latex::Mistake::None:
            break;
        case Latex::Mistake::DoubleSuperscript:
            return tr("Check this: two superscripts in a row. Use braces, as in %1").arg("x^{2^3}");
        case Latex::Mistake::DoubleSubscript:
            return tr("Check this: two subscripts in a row. Use braces, as in %1").arg("x_{2_3}");
        case Latex::Mistake::Unclosed:
            return tr("Check this: %1 is never closed").arg(mistake.what);
        case Latex::Mistake::Unopened:
            return tr("Check this: %1 closes nothing").arg(mistake.what);
        case Latex::Mistake::WrongEnd:
            return tr("Check this: these don't match: %1").arg(mistake.what);
        case Latex::Mistake::StrayAmpersand:
            return tr("Check this: & only works inside an environment such as %1").arg("\\begin{aligned}");
        case Latex::Mistake::LongScript:
            return tr("Check this: only the first digit moves. Use braces, as in %1").arg(mistake.what);
        case Latex::Mistake::Comment:
            return tr("Check this: everything after % is left out. For a percent sign, type %1").arg("\\%");
        }
    }
    if (const QStringList missing = m_latex ? Latex::prepare(m_latexSource).leftOut : QStringList(); !missing.isEmpty())
        return tr("Not supported, so left out: %1").arg(missing.join(", "));
    if (!m_keptAside.isEmpty())
        return tr("The last equation couldn't be read. Its file is kept as %1").arg(m_keptAside);
    return {};
}

void Backend::copySource() {
    if (source().trimmed().isEmpty())
        return;
    auto *data = new QMimeData;
    data->setText(source());
    ++m_copyTurn;
    copy(data);
    emit copied("source");
}

void Backend::copy(QMimeData *data) {
    // Not every platform says who owns the clipboard, so a change made here
    // is known by when it happens.
    m_copying = true;
    if (!m_clipboardLock)
        m_clipboardLock = std::make_unique<QEventLoopLocker>();
    QGuiApplication::clipboard()->setMimeData(data);
    m_copying = false;
}

void Backend::copyImage(Renderer::Format format) {
    // An error about the text before the last edit doesn't count.
    if (source().trimmed().isEmpty() || (m_judged && !canCopy()))
        return;
    // Rendered afresh: the preview may be an edit behind. The app stays until
    // it is done, however soon the window closes.
    const Renderer::Equation asked = equation();
    const int turn = ++m_copyTurn;
    auto working = std::make_shared<QEventLoopLocker>();
    m_renderer.render(asked, format, [this, format, asked, turn, working](const Renderer::Result &result) {
        if (turn != m_copyTurn)
            return;
        if (result.failure != Renderer::Failure::None) {
            if (asked == equation())
                setFailure(result.failure, result.message);
            // With the window closed there is nowhere else to say so.
            const auto windows = QGuiApplication::topLevelWindows();
            if (std::none_of(windows.begin(), windows.end(), [](const QWindow *window) { return window->isVisible(); }))
                QProcess::startDetached("notify-send", {"--app-name=Omatex", "--icon=omatex", "Omatex",
                                                        tr("The equation couldn't be copied")});
            emit copyFailed();
            return;
        }
        // Typst is back, or was quicker this time.
        if (m_failure != Renderer::Failure::None && asked == equation())
            refresh();
        auto *data = new QMimeData;
        if (format == Renderer::Format::Svg) {
            data->setData("image/svg+xml", result.data);
            // Many design tools and every text editor take an SVG as text.
            data->setText(QString::fromUtf8(result.data));
        } else {
            data->setData("image/png", result.data);
        }
        copy(data);
        emit copied(format == Renderer::Format::Svg ? "svg" : "png");
    });
}

void Backend::load() {
    QFile file(m_stateFile);
    if (!file.exists())
        return;
    QJsonDocument document;
    if (file.open(QIODevice::ReadOnly))
        document = QJsonDocument::fromJson(file.readAll());
    if (!document.isObject()) {
        // Moved aside rather than written over: someone's equation is in it.
        QString aside = m_stateFile + ".unreadable";
        for (int i = 2; QFile::exists(aside); ++i)
            aside = m_stateFile + ".unreadable-" + QString::number(i);
        if (QFile::rename(m_stateFile, aside))
            m_keptAside = aside;
        return;
    }
    const QJsonObject state = document.object();
    m_latexSource = state.value("latex").toString();
    m_typstSource = state.value("typst").toString();
    m_latex = state.value("language").toString() != "typst";
    if (const QColor color(state.value("color").toString()); color.isValid())
        m_color = color;
    m_transparent = state.value("transparent").toBool(true);
    m_fill = QColor(state.value("fill").toString());
}

// Another window may have saved since this one started, so only what was
// edited here is replaced.
void Backend::save() {
    if (m_unsaved.isEmpty())
        return;
    const QJsonObject mine{{"latex", m_latexSource},
                           {"typst", m_typstSource},
                           {"language", m_latex ? "latex" : "typst"},
                           {"color", m_color.name()},
                           {"transparent", m_transparent},
                           {"fill", m_fill.isValid() ? m_fill.name() : QString()}};
    QJsonObject state;
    if (QFile saved(m_stateFile); saved.open(QIODevice::ReadOnly))
        state = QJsonDocument::fromJson(saved.readAll()).object();
    for (auto it = mine.begin(); it != mine.end(); ++it)
        if (m_unsaved.contains(it.key()) || !state.contains(it.key()))
            state.insert(it.key(), it.value());

    QDir().mkpath(QFileInfo(m_stateFile).absolutePath());
    QSaveFile file(m_stateFile);
    file.setDirectWriteFallback(false);
    const bool saved = file.open(QIODevice::WriteOnly) && file.write(QJsonDocument(state).toJson()) >= 0
                    && file.commit();
    if (saved)
        m_unsaved.clear();
    else
        qWarning("omatex: can't save %s: %s", qPrintable(m_stateFile), qPrintable(file.errorString()));
    if (saved == m_saveFailed) {
        m_saveFailed = !saved;
        emit errorChanged();
    }
}
