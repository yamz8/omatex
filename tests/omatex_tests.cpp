#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QMimeData>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest>
#include <csignal>

#include "backend.h"
#include "latex.h"
#include "quit.h"
#include "renderer.h"
#include "theme.h"
#include "translator.h"

namespace {

bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

int lines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

// The window's item with this objectName. What a Repeater, ListView or Loader
// makes isn't a QObject child of the window, so findChild never finds it; walk
// the items instead. Popups aren't items: find those with findChild.
QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

// A hyprctl that answers with response.json beside it and counts its calls.
QString fakeHyprctl(const QString &directory) {
    const QString command = directory + "/hyprctl";
    // It reads its answer before it records the call, so a test that has seen
    // the call can change the answer without this call picking up the new one.
    write(command, "#!/bin/bash\nanswer=$(<'" + directory.toUtf8() + "/response.json')\necho >> '"
                       + directory.toUtf8() + "/calls'\necho \"$answer\"\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

// Renders and waits; the callback answers from the event loop.
Renderer::Result render(Renderer &renderer, const Renderer::Equation &equation,
                        Renderer::Format format = Renderer::Format::Png) {
    Renderer::Result result;
    bool answered = false;
    renderer.render(equation, format, [&](const Renderer::Result &r) { result = r; answered = true; });
    if (!QTest::qWaitFor([&] { return answered; }, 20000))
        qFatal("the renderer never answered");
    return result;
}

// QTest::keyClicks only takes widgets.
void typeText(QWindow *window, const QString &text) {
    for (const QChar c : text)
        QTest::keyClick(window, c.toLatin1());
}

QString fakeTypst(const QString &directory, const QByteArray &script) {
    const QString command = directory + "/typst";
    write(command, "#!/bin/bash\n" + script);
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

QJsonObject readCatalog(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

// The placeholders in a text, sorted: %1 to %99, and the count (%n, %Ln).
QStringList placeholders(const QString &text) {
    static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
    QStringList found;
    for (auto it = placeholder.globalMatch(text); it.hasNext();)
        found << it.next().captured();
    found.sort();
    return found;
}

// Every text the sources hand to qsTr() or tr(), and whether a call passes it
// a count. It walks the code a token at a time, so a string never hides a
// comment or the other way round, C++'s adjacent literals join, and QML's
// single quotes count. A text that isn't a literal can't be in a catalog.
QMap<QString, bool> translatables(const QString &folder, QStringList *problems) {
    QMap<QString, bool> found;
    for (const QFileInfo &info : QDir(folder).entryInfoList({"*.qml", "*.js", "*.cpp", "*.h"}, QDir::Files)) {
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString code = QString::fromUtf8(file.readAll());
        qsizetype i = 0;
        auto literal = [&](QString *text) {
            const QChar quote = code[i++];
            for (; i < code.size() && code[i] != quote; ++i) {
                if (code[i] == '\\' && i + 1 < code.size()) {
                    const QChar escaped = code[++i];
                    const int digits = escaped == 'u' ? 4 : escaped == 'x' ? 2 : 0;
                    bool hex = false;
                    const ushort unit = code.mid(i + 1, digits).toUShort(&hex, 16);
                    if (digits && hex) {
                        *text += QChar(unit);
                        i += digits;
                    } else {
                        *text += escaped == 'n' ? QChar('\n') : escaped == 't' ? QChar('\t') : escaped;
                    }
                } else {
                    *text += code[i];
                }
            }
            ++i;
        };
        auto skipSpace = [&] {
            while (i < code.size() && code[i].isSpace())
                ++i;
        };
        while (i < code.size()) {
            const QChar c = code[i];
            if (code.mid(i, 2) == "//") {
                i = code.indexOf('\n', i);
                if (i < 0)
                    break;
            } else if (code.mid(i, 2) == "/*") {
                i = code.indexOf("*/", i + 2);
                if (i < 0)
                    break;
                i += 2;
            } else if (c == '"' || c == '\'') {
                QString skipped;
                literal(&skipped);
            } else if (c.isLetter() || c == '_') {
                const qsizetype start = i;
                while (i < code.size() && (code[i].isLetterOrNumber() || code[i] == '_'))
                    ++i;
                const QString word = code.mid(start, i - start);
                skipSpace();
                if ((word != "qsTr" && word != "tr") || i >= code.size() || code[i] != '(')
                    continue;
                ++i;
                skipSpace();
                if (i >= code.size() || (code[i] != '"' && code[i] != '\'')) {
                    *problems << info.fileName() + ": not a literal: " + code.mid(start, 40);
                    continue;
                }
                QString text;
                do {
                    literal(&text);
                    skipSpace();
                } while (i < code.size() && code[i] == '"');
                // The arguments after the text, to the call's closing parenthesis.
                int depth = 0, commas = 0;
                while (i < code.size()) {
                    const QChar d = code[i];
                    if (d == '"' || d == '\'') {
                        QString skipped;
                        literal(&skipped);
                        continue;
                    }
                    if (d == '(' || d == '[' || d == '{')
                        ++depth;
                    else if ((d == ')' || d == ']' || d == '}') && depth-- == 0)
                        break;
                    else if (d == ',' && depth == 0)
                        ++commas;
                    ++i;
                }
                found[text] = found.value(text) || commas >= 2;
            } else {
                ++i;
            }
        }
    }
    return found;
}

} // namespace

class OmatexTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QQuickStyle::setStyle("Material"); }

    // These run the real Typst: they fail without it rather than skip.
    void rendererDrawsBothLanguages_data() {
        QTest::addColumn<QString>("source");
        QTest::addColumn<bool>("latex");
        QTest::newRow("latex") << "\\int_0^\\infty e^{-x^2}\\,dx = \\frac{\\sqrt{\\pi}}{2}" << true;
        QTest::newRow("latex matrix") << "\\begin{pmatrix} a & b \\\\ c & d \\end{pmatrix}" << true;
        QTest::newRow("latex cases") << "f(x) = \\begin{cases} 1 & x > 0 \\\\ 0 & \\text{otherwise} \\end{cases}" << true;
        QTest::newRow("latex aligned") << "\\begin{aligned} a &= b \\\\ &= c \\end{aligned}" << true;
        QTest::newRow("latex align") << "\\begin{align} a &= b \\\\ &= c \\end{align}" << true;
        QTest::newRow("latex fonts") << "\\mathbb{R} \\subset \\mathcal{F}, \\mathbf{v} \\cdot \\hat{n}" << true;
        QTest::newRow("latex delimited") << "\\[ a^2 + b^2 \\]" << true;
        QTest::newRow("latex Japanese") << "x = \\text{\u901f\u3055}" << true;
        QTest::newRow("latex cancel") << "\\cancel{x} + \\overline{y}" << true;
        QTest::newRow("latex nested") << "\\begin{equation}\\begin{split} b &= b \\\\ &= c \\end{split}\\end{equation}" << true;
        QTest::newRow("latex fraction on top") << "\\begin{equation}\\begin{aligned} x &= \\frac{\\rho}{\\varepsilon_0} \\\\ y &= 0 \\end{aligned}\\end{equation}" << true;
        QTest::newRow("latex boxed") << "\\boxed{x} + \\fbox{y}" << true;
        QTest::newRow("latex Vmatrix") << "\\begin{Vmatrix} a & b \\\\ c & d \\end{Vmatrix}" << true;
        QTest::newRow("latex row spacing") << "\\begin{aligned} a &= b \\\\[4pt] c &= d \\end{aligned}" << true;
        QTest::newRow("latex text signs") << "\\text{R\\&D costs \\$3, l'arr\u00eat} + \\mbox{x}" << true;
        QTest::newRow("latex bars") << "|x| + \\|v\\| + \\bigl| \\frac{a}{b} \\bigr|" << true;
        QTest::newRow("latex power of a power") << "{x^2}^3" << true;
        QTest::newRow("latex arrow labels") << "A \\xleftarrow[below]{above} B \\xrightarrow{f} C" << true;
        QTest::newRow("latex ruled array") << "\\begin{array}{|l|c|r|} \\hline a & b & c \\\\ \\hline aaa & \\frac{b}{c} & ccc \\\\ \\hline \\end{array}" << true;
        QTest::newRow("latex tags") << "\\begin{align} a &= b \\tag{1} \\\\ c+d &= e & f &= g \\tag*{A} \\end{align}" << true;
        QTest::newRow("latex tagged gather") << "\\begin{gather} a \\tag{1} \\\\ b+c \\end{gather}" << true;
        QTest::newRow("latex multline") << "\\begin{multline} a + b \\\\ + c \\\\ + d \\end{multline}" << true;
        QTest::newRow("latex dcases") << "\\begin{dcases} \\frac{a}{b} & x > 0 \\\\ 0 & \\text{otherwise} \\end{dcases}" << true;
        QTest::newRow("latex matrix sides") << "\\begin{pmatrix*}[r] -1 & 2 \\\\ 10 & -20 \\end{pmatrix*}" << true;
        QTest::newRow("latex alignat") << "\\begin{alignat}{2} a &= b & c &= d \\end{alignat}" << true;
        QTest::newRow("latex definitions") << "\\def\\n#1{\\|#1\\|} \\newcommand\\R{\\mathbb{R}} \\renewcommand{\\vec}[1]{\\mathbf{#1}} \\let\\e\\varepsilon \\DeclareMathOperator*{\\amax}{arg\\,max} \\amax_x \\n{\\vec{x}} \\in \\R, \\e" << true;
        QTest::newRow("latex lengths") << "a \\kern 1em b \\mkern-3mu c \\hspace*{2ex} d" << true;
        QTest::newRow("latex substack") << "\\sum_{\\substack{0<i<n \\\\ j \\in A}} x" << true;
        QTest::newRow("latex boxed array") << "\\boxed{\\begin{array}{c|c} a & b \\end{array}}" << true;
        QTest::newRow("latex primes") << "f_n''(x) + x_{ij}' + '" << true;
        QTest::newRow("latex row gap") << "\\begin{aligned} a &= b \\\\[1em] c &= d \\end{aligned}" << true;
        QTest::newRow("typst shapes") << "#rect[$x$] #line(length: 1cm) #table[a]" << false;
        QTest::newRow("typst") << "integral_0^oo e^(-x^2) dif x = sqrt(pi) / 2" << false;
        QTest::newRow("typst aligned") << "a &= b \\\n &= c" << false;
        QTest::newRow("typst quotes") << "x \"if\" y" << false;
        QTest::newRow("typst delimited") << "$ a^2 $" << false;
    }

    void rendererDrawsBothLanguages() {
        QFETCH(QString, source);
        QFETCH(bool, latex);
        Renderer renderer;
        const auto png = render(renderer, {source, latex, Qt::white, {}});
        QVERIFY2(png.failure == Renderer::Failure::None, qPrintable(png.message));
        const QImage image = QImage::fromData(png.data, "PNG").convertToFormat(QImage::Format_ARGB32);
        QVERIFY(!image.isNull());
        // White ink on nothing: the corner is clear, something is drawn, and
        // no stroke kept Typst's default black.
        QCOMPARE(qAlpha(image.pixel(0, 0)), 0);
        int solid = 0, wrong = 0;
        for (int y = 0; y < image.height(); ++y) {
            for (int x = 0; x < image.width(); ++x) {
                const QRgb pixel = image.pixel(x, y);
                if (qAlpha(pixel) == 255) {
                    ++solid;
                    wrong += qGray(pixel) < 200;
                }
            }
        }
        // Ink at the edge means some of it was cut off.
        for (int x = 0; x < image.width(); ++x)
            QVERIFY(qAlpha(image.pixel(x, 0)) == 0 && qAlpha(image.pixel(x, image.height() - 1)) == 0);
        for (int y = 0; y < image.height(); ++y)
            QVERIFY(qAlpha(image.pixel(0, y)) == 0 && qAlpha(image.pixel(image.width() - 1, y)) == 0);
        QVERIFY(solid > 100);
        QCOMPARE(wrong, 0);
    }

    void rendererFillsTheBackground() {
        Renderer renderer;
        const auto png = render(renderer, {"x", true, QColor("#ff0000"), QColor("#00ff00")});
        const QImage image = QImage::fromData(png.data, "PNG");
        QVERIFY(!image.isNull());
        QCOMPARE(image.pixelColor(0, 0), QColor("#00ff00"));
    }

    void rendererMakesAnSvg() {
        Renderer renderer;
        const auto svg = render(renderer, {"x^2", true, QColor("#123456"), {}}, Renderer::Format::Svg);
        QCOMPARE(svg.failure, Renderer::Failure::None);
        QVERIFY(svg.data.startsWith("<svg"));
        QVERIFY(svg.data.contains("#123456"));
    }

    void rendererExplainsAMistake() {
        Renderer renderer;
        for (const auto &equation : {Renderer::Equation{"\\frac{a", true, Qt::black, {}},
                                     Renderer::Equation{"\\nosuchcommand", true, Qt::black, {}},
                                     Renderer::Equation{"nosuchname", false, Qt::black, {}},
                                     Renderer::Equation{"sqrt(", false, Qt::black, {}}}) {
            const auto result = render(renderer, equation);
            QCOMPARE(result.failure, Renderer::Failure::Rejected);
            QVERIFY(!result.message.isEmpty());
            QVERIFY(!result.message.contains("stdin"));
            QVERIFY(!result.message.contains("plugin"));
        }
    }

    void rendererKeepsTheEquationInsideItsString() {
        Renderer renderer;
        const QString document = Renderer::document({"x\\\")\n#panic(\"out\")", false, Qt::black, {}});
        QVERIFY2(document.contains(R"~(eval("x\\\")\n#panic(\"out\")", mode: "math"))~"), qPrintable(document));
        // Evaluated code can read files, but only MiTeX's own folder.
        const auto file = render(renderer, {"#read(\"/etc/passwd\")", false, Qt::black, {}});
        QCOMPARE(file.failure, Renderer::Failure::Rejected);
        QVERIFY2(file.message.contains("not found"), qPrintable(file.message));
    }

    void rendererLooksForFontsOnlyWhenNeeded() {
        QVERIFY(!Renderer::needsSystemFonts("\\alpha + \u03b2 = \\text{\u00e9t\u00e9}"));
        QVERIFY(Renderer::needsSystemFonts("\\text{\u901f\u3055}"));
        QVERIFY(Renderer::needsSystemFonts(QString::fromUtf8("\\text{\xF0\x9F\x99\x82}")));
        // Two characters no font lacks look different; two missing ones are
        // the same empty box.
        Renderer renderer;
        const auto one = render(renderer, {"\\text{\u901f}", true, Qt::black, {}});
        const auto other = render(renderer, {"\\text{\u3055}", true, Qt::black, {}});
        QVERIFY(one.data != other.data);
    }

    void latexIsRewrittenForMitex_data() {
        QTest::addColumn<QString>("source");
        QTest::addColumn<QString>("rewritten");
        QTest::newRow("argument, not a base") << "\\frac{a}{b^2}^3 x^{a^b}_c" << "\\frac{a}{b^2}^3 x^{a^b}_c";
        QTest::newRow("base") << "\\cdot {b_1}^2" << "\\cdot \\mathord{b_1}^2";
        QTest::newRow("bars in text") << "\\text{a|b} \\left| x \\right|" << "\\text{a|b} \\left|  x \\right| ";
        QTest::newRow("comment") << "a % {\nb \\% c" << "a b \\% c";
        QTest::newRow("columns") << "\\begin{array}{|l|*{2}{c}@{x}p{2cm}}a\\end{array}" << "\\begin{array}{AntIlIccl}a\\end{array}";
        QTest::newRow("rules") << "\\begin{array}{c}\\hline a \\\\ b \\\\ \\hline\\end{array}"
                               << "\\begin{array}{AntcH101}a \\\\ b\\end{array}";
        QTest::newRow("gap between pairs") << "\\begin{align}a&=b&c&=d\\end{align}"
                                           << "\\begin{aligned}a & =b\\qquad & c & =d\\end{aligned}";
        QTest::newRow("no gap in alignat") << "\\begin{alignat}{2}a&=b&c&=d\\end{alignat}"
                                           << "\\begin{aligned}a & =b & c & =d\\end{aligned}";
        QTest::newRow("tags line up") << "\\begin{align}a&=b\\tag{1}\\end{align}"
                                      << "\\begin{aligned}a & =b &\\qquad\\text{(1)}\\end{aligned}";
        QTest::newRow("mixed color") << "\\color{red!50} x" << "\\color[HTML]{ff8080} x";
        QTest::newRow("defined color") << "\\definecolor{me}{RGB}{1,2,255}\\textcolor{me}{x}" << "\\textcolor[HTML]{0102ff}{x}";
        QTest::newRow("prime after a subscript") << "x_i'" << "x_i^{\\prime }";
        QTest::newRow("prime and a power") << "x_i''^2 + x'^{2n}" << "x_i^{\\prime \\prime 2} + x^{\\prime 2n}";
        QTest::newRow("optional argument") << "\\newcommand{\\pd}[2][x]{\\frac{#2}{#1}}\\pd{f}\\pd[y]{g}" << "\\frac{f}{x} \\frac{g}{y} ";
        QTest::newRow("dots") << "a, \\dots, b + \\dots + c" << "a, \\ldots, b + \\cdots + c";
        // Left alone, for MiTeX to explain.
        QTest::newRow("unfinished") << "\\begin{align} a &= b" << "\\begin{align} a &= b";
        QTest::newRow("unknown") << "\\nosuch{x}" << "\\nosuch{x}";
    }

    void latexIsRewrittenForMitex() {
        QFETCH(QString, source);
        QTEST(Latex::prepare(source).source, "rewritten");
    }

    void latexNoticesMistakes_data() {
        using M = Latex::Mistake;
        QTest::addColumn<QString>("source");
        QTest::addColumn<int>("kind");
        const struct { const char *source; M::Kind kind; } cases[] = {
            {"x^2^3", M::DoubleSuperscript}, {"x_1^2_3", M::DoubleSubscript}, {"x^{2}^{3}", M::DoubleSuperscript},
            {"x^2'", M::DoubleSuperscript}, {"\\frac{1}{2", M::Unclosed}, {"a}", M::Unopened},
            {"\\begin{pmatrix} a & b", M::Unclosed}, {"\\begin{pmatrix} a \\end{bmatrix}", M::WrongEnd},
            {"\\end{align}", M::Unopened}, {"a & b", M::StrayAmpersand}, {"50% of x", M::Comment}, {"\\text{a", M::Unclosed},
            {"x^\\frac{1}{2}^3", M::DoubleSuperscript},
            {"x^10", M::LongScript}, {"x_{i}^ 12", M::LongScript}, {"x^1 0 + x_i'^2 + x^{10} + 10^3 + \\frac12", M::None},
            {"{x^2}^3 + x^{2^3} + x_1^2 + x'^2 + f''(x)^2", M::None}, {"x^{2}{y}^3 x^\\alpha y^2", M::None},
            {"x^\\mathrm{T} A^2 \\sum_{i=1}^n x_i^2", M::None}, {"\\text{R&D 5^2^2} \\{ a \\} \\& \\%", M::None},
            {"\\begin{align} a &= b^2 \\\\ c &= d^2 \\end{align}^2", M::None}, {"x % a } comment\n + y", M::None},
            {"\\left( x \\right)^2 \\sqrt[3]{x}^2 \\int_0^1", M::None}, {"\\newcommand{\\a}[1]{#1^2} \\a{x}^2", M::None}, {"", M::None}, {"\\", M::None}};
        for (const auto &c : cases)
            QTest::newRow(c.source) << QString(c.source) << int(c.kind);
    }

    void latexNoticesMistakes() {
        QFETCH(QString, source);
        QTEST(int(Latex::mistake(source).kind), "kind");
    }

    void textKeepsItsSpaces() {
        Renderer renderer;
        auto width = [&](const QString &source) {
            return QImage::fromData(render(renderer, {source, true, Qt::black, {}}).data, "PNG").width();
        };
        QVERIFY(width("\\text{5 \\{n\\} 6}") > width("\\text{5\\{n\\}6}") + 30);
    }

    void pngSaysHowLargeItIs() {
        Renderer renderer;
        const auto png = render(renderer, {"x", true, Qt::black, {}});
        const QImage image = QImage::fromData(png.data, "PNG");
        QCOMPARE(image.dotsPerMeterX(), 23622);
        QCOMPARE(image.dotsPerMeterY(), 23622);
        // The place and checksum of the chunk, which Qt forgives.
        QCOMPARE(png.data.mid(33).left(21), QByteArray::fromHex("000000097048597300005c4600005c460114944341"));
    }

    void backgroundIsPicked() {
        QTemporaryDir dir;
        const QString state = dir.path() + "/state.json", typst = fakeTypst(dir.path(), "exec cat\n");
        {
            Backend backend(nullptr, state, typst);
            backend.setColor(QColor("#e4572e"));
            backend.setFill(Qt::white);
            QVERIFY(!backend.transparent());
        }
        Backend backend(nullptr, state, typst);
        QCOMPARE(backend.fill(), QColor(Qt::white));
        // White on white would show nothing.
        backend.setColor(Qt::white);
        QCOMPARE(backend.fill(), QColor(Qt::black));
    }

    void latexSurvivesAnything() {
        QElapsedTimer timer;
        timer.start();
        const QString begin = "\\begin{align}";
        for (const QString &source : {QString(20000, '{'), QString(20000, '{') + QString(20000, '}'), begin.repeated(2000),
                                      QString("\\"), QString("\\begin"), QString("\\color"), QString("\\def"), QString("\\left"),
                                      QString("\\newcommand{\\a}[1][x]{\\a\\a}\\a"),
                                      QString("\\begin{array}{*{50}{*{50}{*{50}{c}}}}a\\end{array}")}) {
            Latex::prepare(source);
            Latex::mistake(source);
        }
        // Every edit runs it, on the thread that draws the window.
        QVERIFY2(timer.elapsed() < 2000, qPrintable(QString::number(timer.elapsed())));
    }

    void latexNamesWhatIsLeftOut() {
        QCOMPARE(Latex::prepare("x^2 \\text{hline} \\textcolor{Red}{x} \\tag{1} \\default").leftOut, QStringList());
        QCOMPARE(Latex::prepare("\\textcolor{Nocolor}{y} \\begin{array}{cc} a & b \\\\ \\cline{1-1} c \\end{array}").leftOut,
                 QStringList({"Nocolor", "\\cline"}));
    }

    void rendererTakesOffDelimiters() {
        QCOMPARE(Renderer::withoutDelimiters(" $$x$$ ", true), QString("x"));
        QCOMPARE(Renderer::withoutDelimiters("$x$", true), QString("x"));
        QCOMPARE(Renderer::withoutDelimiters("\\(x\\)", true), QString("x"));
        QCOMPARE(Renderer::withoutDelimiters("\\[\nx\n\\]", true), QString("x"));
        QCOMPARE(Renderer::withoutDelimiters("$a$ + $b$", true), QString("$a$ + $b$"));
        QCOMPARE(Renderer::withoutDelimiters("$", true), QString("$"));
        QCOMPARE(Renderer::withoutDelimiters("x", false), QString("x"));
    }

    void rendererReportsMissingAndStuckTypst() {
        QTemporaryDir dir;
        Renderer missing(nullptr, dir.path() + "/none");
        QCOMPARE(render(missing, {"x", true, Qt::black, {}}).failure, Renderer::Failure::MissingTypst);
        Renderer stuck(nullptr, fakeTypst(dir.path(), "exec sleep 30\n"), 200);
        QCOMPARE(render(stuck, {"x", true, Qt::black, {}}).failure, Renderer::Failure::TimedOut);
    }

    void backendKeepsTheLastGoodPreview() {
        QTemporaryDir dir;
        Backend backend(nullptr, dir.path() + "/state.json");
        QVERIFY(!backend.canCopy());
        backend.setSource("x^2");
        QTRY_VERIFY_WITH_TIMEOUT(!backend.preview().isEmpty(), 10000);
        QVERIFY(backend.canCopy());
        const QString good = backend.preview();
        backend.setSource("\\frac{x");
        QTRY_VERIFY_WITH_TIMEOUT(!backend.error().isEmpty(), 10000);
        QCOMPARE(backend.preview(), good);
        QVERIFY(!backend.canCopy());
        backend.setSource("x^3");
        QTRY_VERIFY_WITH_TIMEOUT(backend.error().isEmpty() && backend.preview() != good, 10000);
        backend.setSource("");
        QTRY_VERIFY(backend.preview().isEmpty());
    }

    void backendShowsTheNewestEdit() {
        QTemporaryDir dir;
        // Answers with the document it was given, slowly.
        Backend backend(nullptr, dir.path() + "/state.json", fakeTypst(dir.path(), "sleep 0.2; exec cat\n"));
        backend.setSource("first");
        QTest::qWait(120);
        backend.setSource("half");
        QTest::qWait(20);
        backend.setSource("last");
        auto shown = [&] { return QByteArray::fromBase64(backend.preview().section(',', 1).toLatin1()); };
        QTRY_VERIFY_WITH_TIMEOUT(shown().contains("latex(\"last\")"), 5000);
        QTest::qWait(400);
        QVERIFY(shown().contains("latex(\"last\")"));
    }

    void backendRemembersTheEquation() {
        QTemporaryDir dir;
        const QString state = dir.path() + "/omatex/state.json";
        const QString typst = fakeTypst(dir.path(), "exec cat\n");
        {
            Backend backend(nullptr, state, typst);
            backend.setSource("\\pi");
            backend.setLatex(false);
            QCOMPARE(backend.source(), QString());
            backend.setSource("pi");
            backend.setColor(QColor("#336699"));
            backend.setTransparent(false);
        }
        Backend backend(nullptr, state, typst);
        QVERIFY(!backend.latex());
        QCOMPARE(backend.source(), QString("pi"));
        QCOMPARE(backend.color(), QColor("#336699"));
        QVERIFY(!backend.transparent());
        backend.setLatex(true);
        QCOMPARE(backend.source(), QString("\\pi"));
    }

    void backendStartsAfreshFromABrokenState() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/state.json", "{ not json"));
        Backend backend(nullptr, dir.path() + "/state.json", fakeTypst(dir.path(), "exec cat\n"));
        QVERIFY(backend.latex());
        QCOMPARE(backend.source(), QString());
        QCOMPARE(backend.color(), QColor(Qt::black));
    }

    void backendCopiesEachForm() {
        QTemporaryDir dir;
        Backend backend(nullptr, dir.path() + "/state.json");
        backend.setSource("x^2");
        QSignalSpy copied(&backend, &Backend::copied);
        const QClipboard *clipboard = QGuiApplication::clipboard();

        backend.copySource();
        QCOMPARE(clipboard->text(), QString("x^2"));
        backend.copyPng();
        QTRY_COMPARE_WITH_TIMEOUT(copied.count(), 2, 10000);
        QVERIFY(!QImage::fromData(clipboard->mimeData()->data("image/png"), "PNG").isNull());
        backend.copySvg();
        QTRY_COMPARE_WITH_TIMEOUT(copied.count(), 3, 10000);
        QVERIFY(clipboard->mimeData()->data("image/svg+xml").startsWith("<svg"));
        QVERIFY(clipboard->text().startsWith("<svg"));
        // Copies are in the chosen look.
        QVERIFY(clipboard->mimeData()->data("image/svg+xml").contains("#000000"));
        backend.setColor(QColor("#ffeedd"));
        backend.setTransparent(false);
        backend.copySvg();
        QTRY_COMPARE_WITH_TIMEOUT(copied.count(), 4, 10000);
        QVERIFY(clipboard->text().contains("#ffeedd"));
        backend.copyPng();
        QTRY_COMPARE_WITH_TIMEOUT(copied.count(), 5, 10000);
        const QImage filled = QImage::fromData(clipboard->mimeData()->data("image/png"), "PNG");
        QCOMPARE(filled.pixelColor(0, 0), QColor(Qt::black));
        QCOMPARE(Backend::paperFor(Qt::black), QColor(Qt::white));

        // The copy outlives the window until something else is copied.
        QVERIFY(backend.holdsClipboard());
        QGuiApplication::clipboard()->setText("from another app");
        QVERIFY(!backend.holdsClipboard());
        QCOMPARE(copied.at(1).at(0).toString(), QString("png"));
        QCOMPARE(copied.at(2).at(0).toString(), QString("svg"));
    }

    void copyOutlivesAWindowClosedAtOnce() {
        QTemporaryDir dir;
        Backend backend(nullptr, dir.path() + "/state.json", fakeTypst(dir.path(), "sleep 0.3; exec cat\n"));
        QGuiApplication::clipboard()->setText("before");
        backend.setSource("x");
        QWindow window;
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        // Copy, then close the only window while it still renders; exec()
        // returns when the app would have quit.
        QTimer::singleShot(0, &window, [&] { backend.copyPng(); window.close(); });
        QSignalSpy copied(&backend, &Backend::copied);
        connect(&backend, &Backend::copied, &window, [] { QTimer::singleShot(100, [] {
            QGuiApplication::clipboard()->setText("from another app"); }); });
        QTimer::singleShot(5000, &window, [] { QCoreApplication::exit(1); });
        QCOMPARE(QCoreApplication::exec(), 0);
        QCOMPARE(copied.count(), 1);
    }

    void aCopyThatFailsWithoutAWindowIsNotified() {
        QTemporaryDir dir;
        const QByteArray path = qgetenv("PATH");
        const QString command = dir.path() + "/notify-send";
        QVERIFY(write(command, "#!/bin/bash\necho \"$*\" > '" + dir.path().toUtf8() + "/notified'\n"));
        QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        qputenv("PATH", dir.path().toUtf8() + ":" + path);
        Backend backend(nullptr, dir.path() + "/state.json", fakeTypst(dir.path(), "echo 'error: no' >&2; exit 1\n"));
        backend.setSource("x");
        backend.copyPng();
        QTRY_COMPARE(lines(dir.path() + "/notified"), 1);
        qputenv("PATH", path);
    }

    void theEndOfTheSessionQuits() {
        quitOnSignals();
        QObject failsafe;
        QTimer::singleShot(0, this, [] { raise(SIGTERM); });
        QTimer::singleShot(5000, &failsafe, [] { QCoreApplication::exit(1); });
        QCOMPARE(QCoreApplication::exec(), 0);
    }

    void theLastCopyWins() {
        QTemporaryDir dir;
        // PNG takes longer than SVG.
        Backend backend(nullptr, dir.path() + "/state.json",
                        fakeTypst(dir.path(), "[[ \"$*\" == *png* ]] && sleep 0.4\nexec cat\n"));
        backend.setSource("x");
        const QClipboard *clipboard = QGuiApplication::clipboard();
        backend.copyPng();
        backend.copySvg();
        QTest::qWait(900);
        QVERIFY(clipboard->mimeData()->hasFormat("image/svg+xml"));
        backend.copyPng();
        backend.copySource();
        QTest::qWait(900);
        QCOMPARE(clipboard->text(), QString("x"));
        backend.copyPng();
        QGuiApplication::clipboard()->setText("from another app");
        QTest::qWait(900);
        QCOMPARE(clipboard->text(), QString("from another app"));
    }

    void copyJudgesTheTextAsItIsNow() {
        QTemporaryDir dir;
        // Fails when the equation says bad, slowly.
        Backend backend(nullptr, dir.path() + "/state.json",
                        fakeTypst(dir.path(), "sleep 0.2\ntext=$(cat)\n[[ $text == *bad* ]] && { echo 'error: no' >&2; exit 1; }\necho \"$text\"\n"));
        backend.setSource("bad");
        QTRY_VERIFY(!backend.error().isEmpty());
        QSignalSpy copied(&backend, &Backend::copied);
        backend.setSource("good");
        backend.copyPng();
        QTRY_COMPARE(copied.count(), 1);
        QTRY_VERIFY(backend.error().isEmpty());

        // And a copy that fails says nothing about text typed since.
        backend.setSource("bad");
        backend.copyPng();
        backend.setSource("");
        QTest::qWait(600);
        QVERIFY(backend.error().isEmpty());
    }

    void editsAreSavedAndShownWhileTyping() {
        QTemporaryDir dir;
        Backend backend(nullptr, dir.path() + "/state.json", fakeTypst(dir.path(), "exec cat\n"));
        for (int i = 0; i < 40; ++i) {
            backend.setSource(backend.source() + "x");
            QTest::qWait(25);
        }
        QVERIFY(!backend.preview().isEmpty());
        QVERIFY(QFile::exists(dir.path() + "/state.json"));
    }

    void backendKeepsAStateItCannotRead() {
        QTemporaryDir dir;
        const QByteArray damaged = "{\"latex\": \"precious";
        QVERIFY(write(dir.path() + "/state.json", damaged));
        {
            Backend backend(nullptr, dir.path() + "/state.json", fakeTypst(dir.path(), "exec cat\n"));
            backend.setTransparent(false);
        }
        bool kept = false;
        for (const QFileInfo &info : QDir(dir.path()).entryInfoList({"state.json*"}, QDir::Files)) {
            QFile file(info.filePath());
            kept |= file.open(QIODevice::ReadOnly) && file.readAll() == damaged;
        }
        QVERIFY(kept);
    }

    void backendSaysWhenItCannotSave() {
        QTemporaryDir dir;
        // A file where the folder should be.
        QVERIFY(write(dir.path() + "/omatex", "in the way"));
        Backend backend(nullptr, dir.path() + "/omatex/state.json", fakeTypst(dir.path(), "exec cat\n"));
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("can't save"));
        backend.setSource("x");
        QTRY_VERIFY(!backend.notice().isEmpty());
        QVERIFY(backend.canCopy());
        QVERIFY(QFile::remove(dir.path() + "/omatex"));
        backend.setSource("y");
        QTRY_VERIFY(backend.notice().isEmpty());
    }

    void rendererLimitsMemory() {
        Renderer renderer;
        const auto result = render(renderer, {"#{ let a = (0,) * 1000; while true { a = a + a } }", false, Qt::black, {}});
        QCOMPARE(result.failure, Renderer::Failure::Rejected);
    }

    void twoWindowsKeepEachOthersWork() {
        QTemporaryDir dir;
        const QString state = dir.path() + "/state.json", typst = fakeTypst(dir.path(), "exec cat\n");
        {
            Backend first(nullptr, state, typst);
            {
                Backend second(nullptr, state, typst);
                second.setSource("written in the second");
            }
            first.setTransparent(false);
        }
        Backend after(nullptr, state, typst);
        QCOMPARE(after.source(), QString("written in the second"));
        QVERIFY(!after.transparent());
    }

    void rendererUnpacksMitexAgain() {
        QTemporaryDir dir, tmp;
        const QByteArray before = qgetenv("TMPDIR");
        qputenv("TMPDIR", tmp.path().toUtf8());
        Renderer renderer;
        const auto first = render(renderer, {"x", true, Qt::black, {}});
        // As a cleaned /tmp leaves it, for an app left open for days.
        for (const QFileInfo &info : QDir(tmp.path()).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot))
            QDir(info.filePath()).removeRecursively();
        const auto second = render(renderer, {"x", true, Qt::black, {}});
        before.isEmpty() ? qunsetenv("TMPDIR") : qputenv("TMPDIR", before);
        QCOMPARE(first.failure, Renderer::Failure::None);
        QVERIFY2(second.failure == Renderer::Failure::None, qPrintable(second.message));
    }

    void themeFollowsTheTextSize() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.textSize(), 12);
        QVERIFY(write(dir.path() + "/shell.toml", "[bar]\nbase-size = 30\n[font]\nbase-size = 16\n"));
        QTRY_COMPARE(theme.textSize(), 16);
    }

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QColor("black"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.radius(), 0);
    }

    void themeReadsThePalette() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                         "theme_type = \"dark\"\n"
                                                         "accent = \"#112233\"\n"
                                                         "bg = #fafafa # paper\n"
                                                         "foreground = '#202020'\n"
                                                         "color1 = \"#aa0000\"\n"));

        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#112233"));
        QCOMPARE(theme.accentForeground(), QColor("white"));
        QCOMPARE(theme.background(), QColor("#fafafa"));
        QCOMPARE(theme.foreground(), QColor("#202020"));
        QCOMPARE(theme.colors().value("red").value<QColor>(), QColor("#aa0000"));
        QVERIFY(theme.light());
    }

    void themeAsksHyprlandAgainOnlyWhenItReloads() {
        // The fake Hyprland lives outside the theme directory, whose changes
        // the Theme also follows.
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));

        // Once on start, and once more when the event socket connects.
        Theme theme(dir.path(), nullptr, command, events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(lines(hypr.filePath("calls")), 2);
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":10}"));
        QTest::qWait(300);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        // Events arrive in pieces; only a whole configreloaded line counts.
        hyprland->write("activewindow>>kitty,~\nconfigrel");
        hyprland->flush();
        QTest::qWait(100);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("oaded>>\n");
        QTRY_COMPARE(theme.radius(), 10);
        QCOMPARE(lines(hypr.filePath("calls")), 3);
    }

    void themeReachesHyprlandOnceItListens() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        Theme theme(dir.path(), nullptr, command, hypr.filePath("events.sock"));
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":8}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));
        QTRY_VERIFY_WITH_TIMEOUT(events.hasPendingConnections(), 5000);
        QTRY_COMPARE(theme.radius(), 8);
    }

    void translatorFallsBackToEnglish() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheLanguageFile() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "pt-BR\n"));
        QVERIFY(write(dir.path() + "/pt.json", R"({"Save": "Guardar", "Open": "Abrir"})"));
        QVERIFY(write(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

    void translatorSeesAFirstPick() {
        // Before the first pick there is no ~/.config/omarchy to watch.
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/da.json", R"({"Save": "Gem"})"));
        Translator translator(dir.path() + "/omarchy/language", dir.path());
        QVERIFY(QDir(dir.path()).mkpath("omarchy"));
        QVERIFY(write(dir.path() + "/omarchy/language", "da\n"));
        QTRY_COMPARE(translator.translate("Main", "Save"), QString("Gem"));
    }

    void translatorPicksPluralForms() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "ru\n"));
        QVERIFY(write(dir.path() + "/en.json", R"({"%n clips": {"one": "%n clip", "other": "%n clips"},
                                                   "%n files": {"one": "%n file", "other": "%n files"}})"));
        QVERIFY(write(dir.path() + "/ru.json", R"({"%n clips": {"one": "%n клип", "few": "%n клипа", "many": "%n клипов", "other": "%n клипа"}})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 21), QString("%n клип"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 22), QString("%n клипа"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 25), QString("%n клипов"));
        // An untranslated counted string falls back to English, with English rules.
        QCOMPARE(translator.translate("Main", "%n files", nullptr, 21), QString("%n files"));
    }

    void englishCatalogListsEveryString() {
        // en.json is what translators work from: every text the sources
        // translate is in it, as itself or, when counted, as its English
        // plural forms, and nothing else is.
        const QString sources = QFileInfo(QFINDTESTDATA("../src/Main.qml")).absolutePath();
        QStringList problems;
        const QMap<QString, bool> used = translatables(sources, &problems);
        const QJsonObject english = readCatalog(sources + "/i18n/en.json");
        for (auto it = used.begin(); it != used.end(); ++it) {
            const QJsonValue value = english.value(it.key());
            if (value.isUndefined())
                problems << "missing from en.json: " + it.key();
            else if (it.value() && (value.toObject().keys() != QStringList{"one", "other"}
                                    || value.toObject().value("other").toString() != it.key()))
                problems << "counted, so needs its one and other forms: " + it.key();
            else if (!it.value() && value.toString() != it.key())
                problems << "should be itself: " + it.key();
        }
        for (const QString &key : english.keys())
            if (!used.contains(key))
                problems << "in en.json but no source translates it: " + key;
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void catalogsMatchTheEnglishOne() {
        // A catalog may lack a string (it shows in English meanwhile), but what
        // it has translates something in en.json, with the same placeholders,
        // and a counted string has every form its language uses.
        const QString folder = QFileInfo(QFINDTESTDATA("../src/i18n/en.json")).absolutePath();
        const QJsonObject english = readCatalog(folder + "/en.json");
        QStringList problems;
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
            const QString code = file.completeBaseName();
            const QJsonObject catalog = readCatalog(file.filePath());
            if (catalog.isEmpty())
                problems << code + ": not a JSON object, or empty";
            // Some languages reach a form only at a million ("many" in French).
            QSet<QString> categories{"other", Translator::pluralCategory(code, 1000000)};
            for (long long n = 0; n <= 1000; ++n)
                categories << Translator::pluralCategory(code, n);
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                const QString where = code + ": " + it.key() + ": ";
                const QJsonValue source = english.value(it.key());
                if (source.isUndefined()) {
                    problems << where + "not in en.json";
                } else if (source.isString()) {
                    if (!it.value().isString() || it.value().toString().isEmpty())
                        problems << where + "needs a translation";
                    else if (placeholders(it.value().toString()) != placeholders(it.key()))
                        problems << where + "has other placeholders than the English";
                } else {
                    const QJsonObject forms = it.value().toObject();
                    const QStringList wanted = placeholders(source.toObject().value("other").toString());
                    for (const QString &category : categories)
                        if (forms.value(category).toString().isEmpty())
                            problems << where + "needs its " + category + " form";
                    // A form other than "other" may say its number in words.
                    for (auto form = forms.begin(); form != forms.end(); ++form) {
                        const QStringList has = placeholders(form.value().toString());
                        QStringList needed = wanted;
                        if (form.key() != "other")
                            needed.removeIf([&](const QString &p) { return p.endsWith('n') && !has.contains(p); });
                        if (has != needed)
                            problems << where + form.key() + " has other placeholders than the English";
                    }
                }
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void windowLoadsAndAnswersTheKeyboard() {
        // A temp language and theme, so the test never depends on the desktop's.
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        Backend backend(nullptr, dir.path() + "/state.json");

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        // The editor has the keyboard from the start.
        typeText(window, "x^2");
        QCOMPARE(backend.source(), QString("x^2"));
        auto *preview = item(window->contentItem(), "preview");
        QVERIFY(preview);
        QTRY_VERIFY_WITH_TIMEOUT(preview->implicitWidth() > 10, 10000);

        auto *status = item(window->contentItem(), "status");
        QTest::keyClick(window, Qt::Key_P, Qt::ControlModifier);
        QTRY_COMPARE_WITH_TIMEOUT(status->property("text").toString(), QString("Copied as PNG"), 10000);
        QTest::keyClick(window, Qt::Key_C, Qt::ControlModifier | Qt::ShiftModifier);
        QCOMPARE(QGuiApplication::clipboard()->text(), QString("x^2"));

        auto click = [&](const char *name) {
            auto *target = item(window->contentItem(), name);
            QVERIFY2(target, name);
            QTest::mouseClick(window, Qt::LeftButton, {},
                              target->mapToScene(QPointF(target->width() / 2, target->height() / 2)).toPoint());
        };
        click("white");
        QCOMPARE(backend.color(), QColor(Qt::white));
        QTest::keyClick(window, Qt::Key_I, Qt::ControlModifier);
        QCOMPARE(backend.color(), QColor(Qt::black));
        click("transparent");
        QVERIFY(!backend.transparent());
        QTest::keyClick(window, Qt::Key_T, Qt::ControlModifier);
        QVERIFY(backend.transparent());
        QVERIFY(item(window->contentItem(), "transparent")->property("checked").toBool());

        // Tab reaches the color, which takes a whole hex value only, and
        // follows the color again once it is left.
        auto *hex = item(window->contentItem(), "hex");
        QTest::keyClick(window, Qt::Key_Tab);
        QVERIFY(hex->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        typeText(window, "33669");
        QCOMPARE(backend.color(), QColor(Qt::black));
        typeText(window, "9");
        QCOMPARE(backend.color(), QColor("#336699"));
        QTest::keyClick(window, Qt::Key_Return);
        QVERIFY(item(window->contentItem(), "editor")->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_I, Qt::ControlModifier);
        QCOMPARE(hex->property("text").toString(), QString("#000000"));

        // Each language has its own text.
        QTest::keyClick(window, Qt::Key_L, Qt::ControlModifier);
        QCOMPARE(item(window->contentItem(), "editor")->property("text").toString(), QString());
        typeText(window, "nosuchname");
        QTRY_COMPARE_WITH_TIMEOUT(status->property("text").toString(), backend.error(), 10000);
        QTRY_VERIFY_WITH_TIMEOUT(!backend.error().isEmpty(), 10000);
        QVERIFY(!item(window->contentItem(), "copyPng")->isEnabled());
        click("latex");
        QCOMPARE(item(window->contentItem(), "editor")->property("text").toString(), QString("x^2"));
        QTRY_VERIFY_WITH_TIMEOUT(backend.canCopy(), 10000);

        // The caption reads on the accent: black on the fallback yellow.
        QCOMPARE(item(window->contentItem(), "copyPng")->property("contentItem").value<QQuickItem *>()
                     ->property("color").value<QColor>(),
                 theme.accentForeground());

        // Undo and the cursor survive a look at the other language.
        QTest::keyClick(window, Qt::Key_End);
        typeText(window, "+1");
        QTest::keyClick(window, Qt::Key_L, Qt::ControlModifier);
        QTest::keyClick(window, Qt::Key_L, Qt::ControlModifier);
        auto *editor = item(window->contentItem(), "editor");
        QVERIFY(editor->hasActiveFocus());
        QCOMPARE(editor->property("cursorPosition").toInt(), 5);
        QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier);
        QVERIFY(backend.source() != "x^2+1");

        // A mistake takes up to two lines, stays the message until something
        // is copied, and leaves the preview on the paper it was made for.
        backend.setSource("x");
        QTRY_VERIFY_WITH_TIMEOUT(backend.error().isEmpty() && !backend.preview().isEmpty(), 10000);
        QTest::qWait(300);
        backend.setSource("\\" + QString(300, 'z'));
        QTRY_VERIFY_WITH_TIMEOUT(!backend.error().isEmpty(), 10000);
        QTRY_COMPARE(status->property("text").toString(), backend.error());
        QCOMPARE(status->property("lineCount").toInt(), 2);
        const QColor paper = backend.previewPaper();
        backend.setColor(Qt::white);
        QTest::qWait(500);
        QCOMPARE(backend.previewPaper(), paper);
        QTest::keyClick(window, Qt::Key_C, Qt::ControlModifier | Qt::ShiftModifier);
        QCOMPARE(status->property("text").toString(), QString("Copied the source"));

        // Too large to read when it fits, it scrolls, from its end.
        backend.setSource(QString("x+").repeated(250) + "y");
        auto *scroller = item(window->contentItem(), "scroller");
        editor->setProperty("cursorPosition", 501);
        QTRY_VERIFY_WITH_TIMEOUT(scroller->property("contentWidth").toReal() > scroller->width() * 2, 10000);
        const qreal end = scroller->property("contentWidth").toReal() - scroller->width();
        QCOMPARE(scroller->property("contentX").toReal(), end);
        QTest::keyClick(window, Qt::Key_Left, Qt::AltModifier);
        QCOMPARE(scroller->property("contentX").toReal(), end - 120);
        // Editing the start shows the start.
        QTest::keyClick(window, Qt::Key_Home, Qt::ControlModifier);
        QCOMPARE(scroller->property("contentX").toReal(), 0.0);
        // Whatever tile the desktop gives it, everything stays inside.
        const QSize before = window->size();
        backend.setTransparent(false);
        for (const QSize &size : {QSize(1200, 300), QSize(600, 308), QSize(500, 620), QSize(292, 308), QSize(292, 640)}) {
            window->resize(size);
            QTest::qWait(150);
            for (const char *name : {"latex", "white", "transparent", "whiteFill", "copySource", "copyPng", "editor", "scroller"}) {
                auto *part = item(window->contentItem(), name);
                const QRectF at = part->mapRectToScene(QRectF(0, 0, part->width(), std::min(part->height(), 20.0)));
                QVERIFY2(QRectF(QPointF(), size).contains(at), qPrintable(QString("%1 at %2x%3").arg(name).arg(size.width()).arg(size.height())));
            }
            QVERIFY2(scroller->height() >= 80, qPrintable(QString("%1 at %2x%3").arg(scroller->height()).arg(size.width()).arg(size.height())));
        }
        window->resize(before);
        backend.setTransparent(true);
        backend.setSource("x");
        QTRY_COMPARE_WITH_TIMEOUT(scroller->property("contentWidth").toReal(), scroller->width(), 10000);
        QCOMPARE(scroller->property("contentX").toReal(), 0.0);
        backend.setSource("\\nosuch");

        // Correcting one digit of the color leaves the cursor there.
        QTest::keyClick(window, Qt::Key_Tab);
        QCOMPARE(hex->property("selectedText").toString(), QString("#ffffff"));
        QTest::keyClick(window, Qt::Key_Home);
        QTest::keyClick(window, Qt::Key_Right);
        QTest::keyClick(window, Qt::Key_Delete);
        typeText(window, "0");
        QCOMPARE(backend.color(), QColor("#0fffff"));
        QCOMPARE(hex->property("cursorPosition").toInt(), 2);
        QTest::keyClick(window, Qt::Key_Tab);
        QVERIFY(editor->hasActiveFocus());

        auto *help = window->findChild<QObject *>("help");
        QTest::keyClick(window, Qt::Key_F1);
        QTRY_VERIFY(help->property("opened").toBool());
        // A Material popup animates out: `opened` drops at once, `visible` after.
        QTest::keyClick(window, Qt::Key_F1);
        QTRY_VERIFY(!help->property("visible").toBool());
        QTest::keyClick(window, Qt::Key_F1);
        QTRY_VERIFY(help->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }
};

QTEST_MAIN(OmatexTests)
#include "omatex_tests.moc"
