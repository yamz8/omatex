#pragma once

#include <QColor>
#include <QEventLoopLocker>
#include <QObject>
#include <QSet>
#include <QTimer>
#include <memory>

#include "renderer.h"

class QMimeData;

// The equation, how it should look, its live preview, and copying it.
class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString source READ source WRITE setSource NOTIFY sourceChanged)
    // Both languages' text, whichever is in use.
    Q_PROPERTY(QString latexSource READ latexSource WRITE setLatexSource NOTIFY sourceChanged)
    Q_PROPERTY(QString typstSource READ typstSource WRITE setTypstSource NOTIFY sourceChanged)
    Q_PROPERTY(bool latex READ latex WRITE setLatex NOTIFY latexChanged)
    Q_PROPERTY(QColor color READ color WRITE setColor NOTIFY lookChanged)
    Q_PROPERTY(bool transparent READ transparent WRITE setTransparent NOTIFY lookChanged)
    // What fills a copy that isn't transparent: black or white, whichever the
    // color reads on, until one is picked.
    Q_PROPERTY(QColor fill READ fill WRITE setFill NOTIFY lookChanged)
    // What the preview was rendered for, which an equation with a mistake in
    // it leaves behind the current look.
    Q_PROPERTY(QColor previewPaper READ previewPaper NOTIFY previewChanged)
    Q_PROPERTY(bool previewTransparent READ previewTransparent NOTIFY previewChanged)
    Q_PROPERTY(QString preview READ preview NOTIFY previewChanged)
    // The most screen pixels to draw per pixel of the preview.
    Q_PROPERTY(qreal previewScale READ previewScale NOTIFY previewChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    // What the user should know, but is no reason not to copy.
    Q_PROPERTY(QString notice READ notice NOTIFY errorChanged)
    Q_PROPERTY(bool canCopy READ canCopy NOTIFY canCopyChanged)

public:
    // Tests pass their own state file and typst.
    explicit Backend(QObject *parent = nullptr, const QString &stateFile = {}, const QString &typst = {});
    ~Backend() override;

    QString source() const { return m_latex ? m_latexSource : m_typstSource; }
    void setSource(const QString &source) { m_latex ? setLatexSource(source) : setTypstSource(source); }
    QString latexSource() const { return m_latexSource; }
    void setLatexSource(const QString &source);
    QString typstSource() const { return m_typstSource; }
    void setTypstSource(const QString &source);
    bool latex() const { return m_latex; }
    void setLatex(bool latex);
    QColor color() const { return m_color; }
    void setColor(const QColor &color);
    bool transparent() const { return m_transparent; }
    void setTransparent(bool transparent);
    QColor fill() const { return m_fill.isValid() ? m_fill : paperFor(m_color); }
    void setFill(const QColor &fill);
    // White behind dark type and black behind light.
    static QColor paperFor(const QColor &color);
    QColor previewPaper() const { return !m_preview.isEmpty() ? m_previewPaper : m_transparent ? paperFor(m_color) : fill(); }
    bool previewTransparent() const { return m_preview.isEmpty() ? m_transparent : m_previewTransparent; }
    QString preview() const { return m_preview; }
    qreal previewScale() const { return 300.0 / m_previewResolution; }
    QString error() const;
    QString notice() const;
    // Only a mistake in the equation rules a copy out: a missing or slow
    // Typst is worth another try.
    bool canCopy() const { return !source().trimmed().isEmpty() && m_failure != Renderer::Failure::Rejected; }

    // Whether the app has to outlive its window for the last copy to paste.
    bool holdsClipboard() const { return m_clipboardLock != nullptr; }

    Q_INVOKABLE void copySource();
    Q_INVOKABLE void copySvg() { copyImage(Renderer::Format::Svg); }
    Q_INVOKABLE void copyPng() { copyImage(Renderer::Format::Png); }

signals:
    void sourceChanged();
    void latexChanged();
    void lookChanged();
    void previewChanged();
    void errorChanged();
    void canCopyChanged();
    // "source", "svg" or "png" reached the clipboard.
    void copied(const QString &what);
    // A copy failed for an equation that has been edited since.
    void copyFailed();

private:
    Renderer::Equation equation() const;
    void edited(const QString &field);
    void refresh();
    void setFailure(Renderer::Failure failure, const QString &message = {});
    void copyImage(Renderer::Format format);
    void copy(QMimeData *data);
    void load();
    void save();

    QString m_stateFile;
    QString m_latexSource;
    QString m_typstSource;
    bool m_latex = true;
    QColor m_color = Qt::black;
    bool m_transparent = true;
    // Invalid until picked.
    QColor m_fill;

    Renderer m_renderer;
    QTimer m_refresh;
    QTimer m_save;
    // The fields edited here since the last save.
    QSet<QString> m_unsaved;
    bool m_saveFailed = false;
    QString m_keptAside;
    bool m_rendering = false;
    bool m_renderAgain = false;
    QString m_preview;
    QColor m_previewPaper;
    int m_previewResolution = Renderer::copyResolution;
    bool m_previewTransparent = true;
    Renderer::Failure m_failure = Renderer::Failure::None;
    QString m_message;
    bool m_copying = false;
    // Which copy was asked for last; an older one still rendering is dropped.
    int m_copyTurn = 0;
    // Whether m_failure is about the equation as it is now.
    bool m_judged = false;
    std::unique_ptr<QEventLoopLocker> m_clipboardLock;
};
