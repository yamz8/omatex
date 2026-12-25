#include "latex.h"

#include <QHash>
#include <QList>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>

namespace {

// These stand for characters MiTeX would change, and latex.typ turns them
// back after it: | and \| in math, and in text the signs written with a
// backslash, in this order.
constexpr char16_t bar = 0xE000, doubleBar = 0xE001, firstSign = 0xE002, lastSign = 0xE008;
constexpr char textSigns[] = "&${}%#_";

// xcolor's own names, then its dvipsnames.
const QHash<QString, QString> &namedColors() {
    static const QHash<QString, QString> colors{
        {"red", "FF0000"}, {"green", "00FF00"}, {"blue", "0000FF"}, {"cyan", "00FFFF"}, {"magenta", "FF00FF"},
        {"yellow", "FFFF00"}, {"black", "000000"}, {"white", "FFFFFF"}, {"gray", "808080"}, {"lightgray", "BFBFBF"},
        {"darkgray", "404040"}, {"brown", "BF8040"}, {"lime", "BFFF00"}, {"olive", "808000"}, {"orange", "FF8000"},
        {"pink", "FFBFBF"}, {"purple", "BF0040"}, {"teal", "008080"}, {"violet", "800080"},
        {"Apricot", "FBB982"}, {"Aquamarine", "00B5BE"}, {"Bittersweet", "C04F17"}, {"Black", "221E1F"},
        {"Blue", "2D2F92"}, {"BlueGreen", "00B3B8"}, {"BlueViolet", "473992"}, {"BrickRed", "B6321C"},
        {"Brown", "792500"}, {"BurntOrange", "F7921D"}, {"CadetBlue", "74729A"}, {"CarnationPink", "F282B4"},
        {"Cerulean", "00A2E3"}, {"CornflowerBlue", "41B0E4"}, {"Cyan", "00AEEF"}, {"Dandelion", "FDBC42"},
        {"DarkOrchid", "A4538A"}, {"Emerald", "00A99D"}, {"ForestGreen", "009B55"}, {"Fuchsia", "8C368C"},
        {"Goldenrod", "FFDF42"}, {"Gray", "949698"}, {"Green", "00A64F"}, {"GreenYellow", "DFE674"},
        {"JungleGreen", "00A99A"}, {"Lavender", "F49EC4"}, {"LimeGreen", "8DC73E"}, {"Magenta", "EC008C"},
        {"Mahogany", "A9341F"}, {"Maroon", "AF3235"}, {"Melon", "F89E7B"}, {"MidnightBlue", "006795"},
        {"Mulberry", "A93C93"}, {"NavyBlue", "006EB8"}, {"OliveGreen", "3C8031"}, {"Orange", "F58137"},
        {"OrangeRed", "ED135A"}, {"Orchid", "AF72B0"}, {"Peach", "F7965A"}, {"Periwinkle", "7977B8"},
        {"PineGreen", "008B72"}, {"Plum", "92268F"}, {"ProcessBlue", "00B0F0"}, {"Purple", "99479B"},
        {"RawSienna", "974006"}, {"Red", "ED1B23"}, {"RedOrange", "F26035"}, {"RedViolet", "A1246B"},
        {"Rhodamine", "EF559F"}, {"RoyalBlue", "0071BC"}, {"RoyalPurple", "613F99"}, {"RubineRed", "ED017D"},
        {"Salmon", "F69289"}, {"SeaGreen", "3FBC9D"}, {"Sepia", "671800"}, {"SkyBlue", "46C5DD"},
        {"SpringGreen", "C6DC67"}, {"Tan", "DA9D76"}, {"TealBlue", "00AEB3"}, {"Thistle", "D883B7"},
        {"Turquoise", "00B4CE"}, {"Violet", "58429B"}, {"VioletRed", "EF58A0"}, {"White", "FFFFFF"},
        {"WildStrawberry", "EE2967"}, {"Yellow", "FFF200"}, {"YellowGreen", "98CC70"}, {"YellowOrange", "FAA21A"}};
    return colors;
}

QString withoutComments(const QString &text) {
    QString kept;
    for (qsizetype i = 0; i < text.size(); ++i) {
        if (text[i] == '\\' && i + 1 < text.size()) {
            kept += text[i];
            kept += text[++i];
        } else if (text[i] == '%') {
            while (i < text.size() && text[i] != '\n')
                ++i;
        } else if (text[i].unicode() < bar || text[i].unicode() > lastSign) {
            kept += text[i];
        }
    }
    return kept;
}

struct Row {
    QStringList cells;
    QString tag;
    // Extra space below it.
    QString gap;
    // Whether a rule runs above it.
    bool ruled = false;
};

class Rewriter {
public:
    QStringList leftOut;

    QString convert(const QString &text);

private:
    QString converted(const QString &text);
    int m_depth = 0;

    // Each reads what starts at i and moves i past it, or leaves it alone.
    static void skipSpace(const QString &s, qsizetype &i);
    static QString command(const QString &s, qsizetype &i);
    static bool group(const QString &s, qsizetype &i, QString *inner, QChar open = '{');
    static bool argument(const QString &s, qsizetype &i, QString *inner);
    static bool body(const QString &s, qsizetype &i, QString *inner);

    QList<Row> rows(const QString &body);
    QString environment(const QString &name, QString body);
    QString lines(const QString &name, const QList<Row> &rows, const QString &gap);
    QString array(const QString &code, const QList<Row> &rows);
    QString grid(QChar delimiter, bool display, const QString &columns, const QList<Row> &rows);
    QString color(const QString &spec);
    bool definition(const QString &name, const QString &s, qsizetype &i, QString *out);
    static QString columns(QString spec);

    // Commands defined with an optional argument, whose order MiTeX mixes up,
    // so they are written out here.
    struct Macro { int arguments = 0; QString preset, meaning; };
    bool expand(const Macro &macro, const QString &s, qsizetype &i, QString *out);
    QHash<QString, Macro> m_macros;
    int m_expansions = 0;

    QHash<QString, QString> m_colors;
};

void Rewriter::skipSpace(const QString &s, qsizetype &i) {
    while (i < s.size() && s[i].isSpace())
        ++i;
}

// The name after a backslash: letters, or a single other character.
QString Rewriter::command(const QString &s, qsizetype &i) {
    const qsizetype start = ++i;
    while (i < s.size() && ((s[i] >= 'a' && s[i] <= 'z') || (s[i] >= 'A' && s[i] <= 'Z')))
        ++i;
    if (i == start && i < s.size())
        ++i;
    return s.mid(start, i - start);
}

bool Rewriter::group(const QString &s, qsizetype &i, QString *inner, QChar open) {
    qsizetype at = i;
    skipSpace(s, at);
    if (at >= s.size() || s[at] != open)
        return false;
    const QChar close = open == '{' ? '}' : ']';
    int braces = 0;
    for (qsizetype j = at + 1; j < s.size(); ++j) {
        if (s[j] == '\\') {
            ++j;
        } else if (braces == 0 && s[j] == close) {
            *inner = s.mid(at + 1, j - at - 1);
            i = j + 1;
            return true;
        } else if (s[j] == '{') {
            ++braces;
        } else if (s[j] == '}') {
            --braces;
        }
    }
    return false;
}

// What a command takes without braces too: one character or command.
bool Rewriter::argument(const QString &s, qsizetype &i, QString *inner) {
    if (group(s, i, inner))
        return true;
    qsizetype at = i;
    skipSpace(s, at);
    if (at >= s.size() || QString("{}&^_").contains(s[at]))
        return false;
    const qsizetype start = at;
    if (s[at] == '\\')
        command(s, at);
    else
        ++at;
    *inner = s.mid(start, at - start);
    i = at;
    return true;
}

// Up to the \end of the \begin that was just read.
bool Rewriter::body(const QString &s, qsizetype &i, QString *inner) {
    int depth = 1;
    for (qsizetype j = i; j < s.size();) {
        if (s[j] != '\\') {
            ++j;
            continue;
        }
        const qsizetype at = j;
        const QString name = command(s, j);
        if (name == "begin") {
            ++depth;
        } else if (name == "end" && --depth == 0) {
            *inner = s.mid(i, at - i);
            QString ignored;
            if (!group(s, j, &ignored))
                return false;
            i = j;
            return true;
        }
    }
    return false;
}

// Cells come converted. A last row with nothing but a rule above it is kept,
// for the rule.
QList<Row> Rewriter::rows(const QString &body) {
    QList<Row> found;
    Row row;
    QString cell;
    auto endCell = [&] {
        row.cells << convert(cell.trimmed());
        cell.clear();
    };
    auto endRow = [&] {
        endCell();
        // A strut of no width makes the room.
        if (!row.gap.isEmpty())
            row.cells.last() += "\\begin{array}{K" + row.gap + "}{}\\end{array}";
        found << row;
        row = {};
    };
    for (qsizetype i = 0; i < body.size();) {
        const qsizetype start = i;
        QString inner;
        if (body[i] == '&') {
            endCell();
            ++i;
        } else if (body[i] == '{' && group(body, i, &inner)) {
            cell += body.mid(start, i - start);
        } else if (body[i] == '\\') {
            const QString name = command(body, i);
            if (name == "\\" || name == "cr") {
                if (i < body.size() && body[i] == '*')
                    ++i;
                // Extra space, as in \\[4pt]. A bracket of another kind is math.
                static const QRegularExpression gap("^\\s*\\[\\s*(-?[0-9.]+)\\s*([a-z]{2})\\s*\\]");
                if (const auto match = gap.match(body.mid(i, 40)); match.hasMatch()) {
                    i += match.capturedLength();
                    if (!match.captured(1).startsWith('-'))
                        row.gap = match.captured(1) + match.captured(2);
                }
                endRow();
            } else if (name == "hline") {
                row.ruled = true;
            } else if (name == "cline") {
                if (group(body, i, &inner))
                    leftOut << "\\cline";
            } else if (name == "tag") {
                const bool bare = i < body.size() && body[i] == '*';
                i += bare;
                if (argument(body, i, &inner))
                    row.tag = bare ? inner : "(" + inner + ")";
            } else if (name == "begin" && group(body, i, &inner) && Rewriter::body(body, i, &inner)) {
                cell += body.mid(start, i - start);
            } else {
                cell += body.mid(start, i - start);
            }
        } else {
            cell += body[i++];
        }
    }
    if (!cell.trimmed().isEmpty() || !row.cells.isEmpty() || !row.tag.isEmpty() || row.ruled)
        endRow();
    return found;
}

QString Rewriter::array(const QString &code, const QList<Row> &rows) {
    QStringList joined;
    for (const Row &row : rows)
        joined << row.cells.join(" & ");
    return "\\begin{array}{" + code + "}" + joined.join(" \\\\ ") + "\\end{array}";
}

// The code: A, the delimiter, the cells' size, the columns with I for a rule,
// and after H a digit for each place a horizontal rule can go.
QString Rewriter::grid(QChar delimiter, bool display, const QString &columns, const QList<Row> &rows) {
    QList<Row> drawn = rows;
    QString rules;
    for (const Row &row : rows)
        rules += row.ruled ? '1' : '0';
    if (!drawn.isEmpty() && drawn.last().ruled && drawn.last().cells.join("").trimmed().isEmpty())
        drawn.removeLast();
    else
        rules += '0';
    return array(QString("A") + delimiter + (display ? 'd' : 't') + columns + (rules.contains('1') ? "H" + rules : ""),
                 drawn);
}

// An array's columns as l, c, r and I. Widths and inserted material have no
// counterpart.
QString Rewriter::columns(QString spec) {
    QString found;
    for (qsizetype i = 0; i < spec.size();) {
        QString inner, count;
        const QChar c = spec[i++];
        if (c == '|') {
            found += 'I';
        } else if (c == 'l' || c == 'c' || c == 'r') {
            found += c;
        } else if (c == 'p' || c == 'm' || c == 'b') {
            group(spec, i, &inner);
            found += 'l';
        } else if (c == '@' || c == '!' || c == '>' || c == '<') {
            group(spec, i, &inner);
        } else if (c == '*' && group(spec, i, &count) && group(spec, i, &inner)) {
            found += columns(inner).repeated(std::clamp(count.toInt(), 0, 50));
        }
    }
    return found.left(200);
}

// Rows aligned at their & marks, which Typst sets right, left, right, left as
// LaTeX does, but without LaTeX's gap between one pair and the next.
QString Rewriter::lines(const QString &name, const QList<Row> &rows, const QString &gap) {
    qsizetype widest = 0;
    bool tagged = false;
    for (const Row &row : rows) {
        widest = std::max(widest, row.cells.size());
        tagged = tagged || !row.tag.isEmpty();
    }
    // With nothing to align at, the lines are centered, and the tags go in a
    // column of their own.
    if (tagged && widest == 1 && rows.size() > 1) {
        QList<Row> withTags = rows;
        for (Row &row : withTags)
            row.cells << (row.tag.isEmpty() ? QString() : "\\quad\\text{" + row.tag + "}");
        return grid('n', true, "cr", withTags);
    }
    QStringList joined;
    for (const Row &row : rows) {
        QString line = row.cells.value(0);
        for (qsizetype i = 1; i < row.cells.size(); ++i)
            line += (i % 2 ? " & " : gap + " & ") + row.cells[i];
        if (!row.tag.isEmpty()) {
            if (widest > 1)
                line += QString(" &").repeated(widest - row.cells.size() + 1);
            line += "\\qquad\\text{" + row.tag + "}";
        }
        joined << line;
    }
    return "\\begin{" + name + "}" + joined.join(" \\\\ ") + "\\end{" + name + "}";
}

QString Rewriter::environment(const QString &name, QString body) {
    const QString plain = name.endsWith('*') ? name.chopped(1) : name;
    qsizetype i = 0;
    QString option, argument;

    static const QHash<QString, QChar> matrices{{"matrix", 'n'}, {"pmatrix", 'p'}, {"bmatrix", 'b'},
                                                {"Bmatrix", 'B'}, {"vmatrix", 'v'}, {"Vmatrix", 'V'}};
    if (const auto matrix = matrices.find(plain); matrix != matrices.end()) {
        // mathtools: \begin{pmatrix*}[r]
        const bool given = name != plain && group(body, i, &option, '[');
        const QList<Row> found = rows(body.mid(i));
        qsizetype widest = 1;
        for (const Row &row : found)
            widest = std::max(widest, row.cells.size());
        return grid(*matrix, false, (given ? columns(option) : QString("c")).repeated(widest), found);
    }
    if (name == "array" || name == "subarray") {
        group(body, i, &option, '[');
        if (!group(body, i, &argument))
            return {};
        const QList<Row> found = rows(body.mid(i));
        return name == "array" ? grid('n', false, columns(argument), found) : array("S" + columns(argument), found);
    }
    if (plain == "cases" || plain == "dcases" || plain == "rcases" || plain == "drcases")
        return grid(plain.contains('r') ? 'R' : 'L', plain.startsWith('d'), "ll", rows(body));

    if (plain == "multline" || plain == "multlined") {
        QList<Row> found = rows(body);
        if (!found.isEmpty() && !found.last().tag.isEmpty())
            found.last().cells << "\\qquad\\text{" + found.last().tag + "}";
        for (Row &row : found)
            row.cells = {row.cells.join(" ")};
        return array("M", found);
    }

    static const QSet<QString> aligned{"align", "aligned", "alignat", "alignedat", "flalign", "eqnarray", "split",
                                       "equation", "gather", "gathered", "displaymath"};
    if (!aligned.contains(plain))
        return {};
    group(body, i, &option, '[');
    // alignat takes its number of columns, and leaves the gaps to the writer.
    const bool spaced = !plain.endsWith("at");
    if (!spaced)
        group(body, i, &argument);
    QList<Row> found = rows(body.mid(i));
    // eqnarray has the relation in a column of its own.
    if (plain == "eqnarray")
        for (Row &row : found)
            if (row.cells.size() > 2)
                row.cells = {row.cells[0], row.cells.mid(1).join(" ")};
    return lines("aligned", found, !spaced ? "" : plain == "aligned" ? "\\quad" : "\\qquad");
}

// A color as six hex digits, or nothing when it has no such name. xcolor mixes
// with red!40 (white is the rest) and red!40!blue.
QString Rewriter::color(const QString &spec) {
    static const QRegularExpression digits("^#?([0-9A-Fa-f]{6})$");
    if (const auto match = digits.match(spec); match.hasMatch() && spec.startsWith('#'))
        return match.captured(1);
    const QStringList parts = spec.split('!');
    auto named = [this](const QString &name) { return m_colors.value(name, namedColors().value(name)); };
    QString mixed = named(parts[0].trimmed());
    for (qsizetype i = 1; i < parts.size() && !mixed.isEmpty(); i += 2) {
        bool number = false;
        const double share = parts[i].toDouble(&number) / 100;
        const QString other = i + 1 < parts.size() ? named(parts[i + 1].trimmed()) : "FFFFFF";
        if (!number || share < 0 || share > 1 || other.isEmpty())
            return {};
        QString next;
        for (int channel = 0; channel < 6; channel += 2) {
            const double value = mixed.mid(channel, 2).toInt(nullptr, 16) * share
                               + other.mid(channel, 2).toInt(nullptr, 16) * (1 - share);
            next += QString("%1").arg(qRound(value), 2, 16, QChar('0'));
        }
        mixed = next;
    }
    return mixed;
}

// Every way to define a command, as the one MiTeX knows.
bool Rewriter::definition(const QString &name, const QString &s, qsizetype &i, QString *out) {
    QString defined, count, preset, meaning;
    qsizetype at = i;
    const bool starred = at < s.size() && s[at] == '*';
    at += starred;
    if (!argument(s, at, &defined) || !defined.trimmed().startsWith('\\'))
        return false;
    if (name == "def") {
        const qsizetype start = at;
        while (at < s.size() && s[at] != '{')
            ++at;
        const int parameters = s.mid(start, at - start).count('#');
        if (parameters)
            count = QString::number(parameters);
        if (!group(s, at, &meaning))
            return false;
    } else if (name == "let") {
        skipSpace(s, at);
        if (at < s.size() && s[at] == '=')
            ++at;
        if (!argument(s, at, &meaning))
            return false;
    } else {
        group(s, at, &count, '[');
        const bool optional = group(s, at, &preset, '[');
        if (!argument(s, at, &meaning))
            return false;
        if (optional) {
            m_macros.insert(defined.trimmed().mid(1), {std::clamp(count.toInt(), 1, 9), preset, meaning});
            i = at;
            return true;
        }
    }
    m_macros.remove(defined.trimmed().mid(1));
    meaning = convert(meaning);
    if (name == "DeclareMathOperator")
        meaning = QString("\\operatorname") + (starred ? "*" : "") + "{" + meaning + "}";
    *out += "\\newcommand{" + defined.trimmed() + "}" + (count.isEmpty() ? "" : "[" + count + "]") + "{" + meaning + "}";
    i = at;
    return true;
}

bool Rewriter::expand(const Macro &macro, const QString &s, qsizetype &i, QString *out) {
    // One that calls itself never ends, and a few that call each other twice
    // outgrow any memory.
    if (++m_expansions > 500)
        return false;
    QStringList arguments{macro.preset};
    qsizetype at = i;
    group(s, at, &arguments[0], '[');
    while (arguments.size() < macro.arguments) {
        QString next;
        if (!argument(s, at, &next))
            return false;
        arguments << next;
    }
    QString meaning;
    for (qsizetype j = 0; j < macro.meaning.size(); ++j) {
        const int number = macro.meaning[j] == '#' && j + 1 < macro.meaning.size() ? macro.meaning[j + 1].digitValue() : 0;
        if (number >= 1 && number <= arguments.size()) {
            meaning += arguments[number - 1];
            ++j;
        } else {
            meaning += macro.meaning[j];
        }
    }
    if (meaning.size() > 20000)
        return false;
    *out += convert(meaning) + " ";
    i = at;
    return true;
}

// Every level of braces goes one call deeper, and a paste can hold any number.
QString Rewriter::convert(const QString &s) {
    if (m_depth >= 100)
        return s;
    ++m_depth;
    const QString result = converted(s);
    --m_depth;
    return result;
}

QString Rewriter::converted(const QString &s) {
    static const QSet<QString> definitions{"def", "let", "newcommand", "renewcommand", "providecommand", "DeclareMathOperator"};
    static const QSet<QString> texts{"text", "mbox", "textbf", "textit", "textrm", "textsf", "texttt", "textnormal"};
    // Commands that take no argument, so a group after one stands by itself.
    static const QSet<QString> symbols{
        "cdot", "times", "pm", "mp", "div", "ast", "circ", "oplus", "otimes", "cap", "cup", "in", "leq", "geq", "le", "ge",
        "ne", "neq", "approx", "equiv", "sim", "to", "rightarrow", "Rightarrow", "implies", "iff", "quad", "qquad", ",", ";",
        ":", "!", " ", "\\", "ln", "log", "sin", "cos", "tan", "exp", "lim", "sum", "prod", "int", "alpha", "beta", "gamma",
        "delta", "theta", "lambda", "mu", "pi", "sigma", "phi", "omega"};
    static const QRegularExpression arrow(
        "^x(?:(?:left|right|Left|Right|leftright|Leftright|hookleft|hookright|twoheadleft|twoheadright)arrow"
        "|(?:left|right)harpoon(?:up|down)|leftrightharpoons|rightleftharpoons|tofrom|mapsto|longequal)$");
    static const QRegularExpression size("^([bB]igg?)([lrm]?)$");

    QString out;
    // Whether a group here would be the argument of what came before it.
    bool taken = false;
    for (qsizetype i = 0; i < s.size();) {
        const qsizetype start = i;
        QString inner;
        const QChar c = s[i];
        if (c == '{') {
            if (!group(s, i, &inner))
                return out + s.mid(start);
            // {x^2}^3 is a power of a power, and MiTeX drops the braces.
            qsizetype next = i;
            skipSpace(s, next);
            const bool scripted = next < s.size() && (s[next] == '^' || s[next] == '_');
            out += (!taken && scripted && (inner.contains('^') || inner.contains('_') || inner.contains('\'')) ? "\\mathord{" : "{")
                 + convert(inner) + "}";
            if (start > 0 && (s[start - 1] == '^' || s[start - 1] == '_'))
                taken = false;
            continue;
        }
        if (c == '|') {
            out += QChar(bar);
            taken = false;
            ++i;
            continue;
        }
        if (c == '\'' && !out.trimmed().isEmpty()) {
            // MiTeX puts a prime after a subscript into it. As LaTeX has it, a
            // prime is a superscript, and one written after it joins it.
            QString primes;
            while (i < s.size() && s[i] == '\'') {
                primes += "\\prime ";
                ++i;
            }
            qsizetype next = i;
            skipSpace(s, next);
            if (next < s.size() && s[next] == '^') {
                ++next;
                skipSpace(s, next);
                // What a command there would take isn't known, so it is left
                // for a superscript of its own.
                if (next < s.size() && s[next] != '\\' && argument(s, next, &inner)) {
                    primes += convert(inner);
                    i = next;
                }
            }
            out += "^{" + primes + "}";
            taken = false;
            continue;
        }
        if (c == '[' && taken && group(s, i, &inner, '[')) {
            out += "[" + convert(inner) + "]";
            continue;
        }
        if (c != '\\') {
            if (!c.isSpace())
                taken = c == '^' || c == '_';
            out += c;
            ++i;
            continue;
        }

        const QString name = command(s, i);
        if (const auto macro = m_macros.constFind(name); macro != m_macros.constEnd()) {
            if (!expand(Macro(*macro), s, i, &out))
                return out + s.mid(start);
            taken = false;
            continue;
        }
        taken = !symbols.contains(name);
        if (name == "dots") {
            // Between signs LaTeX sets them at the signs' height.
            qsizetype next = i;
            skipSpace(s, next);
            const bool sign = next < s.size()
                && (QString("+-=<>*").contains(s[next])
                    || (s[next] == '\\' && QSet<QString>{"cdot", "times", "pm", "mp", "le", "leq", "ge", "geq", "oplus", "otimes", "cup", "cap", "to"}
                                                .contains(command(s, next))));
            out += sign ? "\\cdots" : "\\ldots";
            taken = false;
        } else if (name == "|" || name == "Vert") {
            out += QChar(doubleBar);
            taken = false;
        } else if (name == "vert") {
            out += QChar(bar);
            taken = false;
        } else if (definitions.contains(name)) {
            if (!definition(name, s, i, &out))
                return out + s.mid(start);
            taken = false;
        } else if (texts.contains(name)) {
            if (argument(s, i, &inner)) {
                for (int sign = 0; textSigns[sign]; ++sign)
                    inner.replace(QString("\\") + textSigns[sign], QString(QChar(firstSign + sign)));
                out += "\\" + (name == "mbox" || name == "textnormal" ? QString("text") : name) + "{" + inner + "}";
            } else {
                out += s.mid(start, i - start);
            }
        } else if (name == "left" || name == "right" || name == "middle") {
            // The delimiter stays as it is written.
            if (argument(s, i, &inner))
                out += "\\" + name + inner + " ";
            else
                out += "\\" + name;
        } else if (const auto match = size.match(name); match.hasMatch()) {
            const QString side = match.captured(2);
            const qsizetype before = i;
            if (argument(s, i, &inner) && i > before)
                out += QString(side == "l" ? "\\mathopen" : side == "r" ? "\\mathclose" : side == "m" ? "\\mathrel" : "\\mathord")
                     + "{\\" + match.captured(1) + " " + inner + " }";
            else
                out += "\\" + name;
        } else if (name == "color" || name == "textcolor" || name == "colorbox") {
            QString model, spec;
            const bool modeled = group(s, i, &model, '[');
            if (!group(s, i, &spec))
                return out + s.mid(start);
            if (!modeled) {
                const QString hex = color(spec);
                if (hex.isEmpty()) {
                    leftOut << spec;
                    if (name != "color" && argument(s, i, &inner))
                        out += "{" + convert(inner) + "}";
                    continue;
                }
                model = "HTML";
                spec = hex;
            }
            out += "\\" + name + "[" + model + "]{" + spec + "}";
        } else if (name == "usepackage" || name == "documentclass") {
            group(s, i, &inner, '[');
            group(s, i, &inner);
            leftOut << "\\" + name;
        } else if (name == "definecolor") {
            QString defined, model, spec;
            if (!group(s, i, &defined) || !group(s, i, &model) || !group(s, i, &spec))
                return out + s.mid(start);
            const QStringList parts = spec.split(',');
            QString hex;
            if (model == "HTML")
                hex = spec.trimmed();
            else if ((model == "rgb" || model == "RGB") && parts.size() == 3)
                for (const QString &part : parts)
                    hex += QString("%1").arg(std::clamp(qRound(part.toDouble() * (model == "rgb" ? 255 : 1)), 0, 255), 2, 16, QChar('0'));
            else if (model == "gray")
                hex = QString("%1").arg(std::clamp(qRound(spec.toDouble() * 255), 0, 255), 2, 16, QChar('0')).repeated(3);
            static const QRegularExpression sixDigits("^[0-9A-Fa-f]{6}$");
            if (hex.contains(sixDigits))
                m_colors.insert(defined, hex);
        } else if (arrow.match(name).hasMatch()) {
            QString below;
            group(s, i, &below, '[');
            if (!argument(s, i, &inner))
                return out + s.mid(start);
            out += "\\begin{array}{X" + name + "}" + convert(inner) + " & " + convert(below) + "\\end{array}";
        } else if (name == "ensuremath") {
            if (argument(s, i, &inner))
                out += "{" + convert(inner) + "}";
        } else if (name == "substack") {
            if (!argument(s, i, &inner))
                return out + s.mid(start);
            out += array("Sc", rows(inner));
        } else if (name == "hspace") {
            if (i < s.size() && s[i] == '*')
                ++i;
            out += "\\hspace";
        } else if (name == "kern" || name == "mkern" || name == "hskip" || name == "mskip") {
            static const QRegularExpression length("^\\s*(-?\\s*[0-9.]+\\s*[a-z]{2})");
            const auto match = length.match(s.mid(i, 40));
            if (match.hasMatch()) {
                out += "\\hspace{" + match.captured(1) + "}";
                i += match.capturedLength();
            }
        } else if (name == "tag") {
            const bool bare = i < s.size() && s[i] == '*';
            i += bare;
            if (argument(s, i, &inner))
                out += "\\qquad\\text{" + (bare ? inner : "(" + inner + ")") + "}";
        } else if (name == "hline" || name == "cline") {
            leftOut << "\\" + name;
        } else if (name == "begin") {
            QString environmentName, content;
            // Left as it is, an unfinished one gets MiTeX's own explanation.
            if (!group(s, i, &environmentName) || !body(s, i, &content))
                return out + s.mid(start);
            const QString drawn = environment(environmentName, content);
            out += !drawn.isEmpty() ? drawn
                                    : "\\begin{" + environmentName + "}" + convert(content) + "\\end{" + environmentName + "}";
            taken = false;
        } else {
            out += s.mid(start, i - start);
        }
    }
    return out;
}

} // namespace

Latex::Mistake Latex::mistake(const QString &source) {
    static const QSet<QString> texts{"text", "mbox", "textbf", "textit", "textrm", "textsf", "texttt", "textnormal", "tag"};
    // What is open, outermost first: a brace, or an environment by its name.
    // Each has its own base for scripts.
    struct Open { QString what; bool super = false, sub = false, ofScript = false; };
    QList<Open> open{{}};
    // Set by ^ and _, whose argument is not a new base.
    bool script = false;
    // The argument was a command, whose own arguments follow.
    bool scriptCommand = false;
    auto based = [&] {
        if (script)
            script = false;
        else
            open.last().super = open.last().sub = false;
        scriptCommand = false;
    };
    auto environmentName = [&source](qsizetype &i) {
        const qsizetype end = source.indexOf('}', i);
        if (i >= source.size() || source[i] != '{' || end < 0)
            return QString();
        const QString name = source.mid(i + 1, end - i - 1);
        i = end + 1;
        return name;
    };
    for (qsizetype i = 0; i < source.size();) {
        const QChar c = source[i];
        if (c == '%') {
            // 50% of x, rather than a comment.
            const qsizetype end = source.indexOf('\n', i);
            const QString rest = source.mid(i + 1, end < 0 ? -1 : end - i - 1).trimmed();
            if (i > 0 && source[i - 1].isDigit() && !rest.isEmpty())
                return {Mistake::Comment, rest};
            i = end < 0 ? source.size() : end;
        } else if (c == '{') {
            if (!scriptCommand)
                based();
            open << Open{"{", false, false, scriptCommand};
            scriptCommand = script = false;
            ++i;
        } else if (c == '}') {
            if (open.size() == 1)
                return {Mistake::Unopened, "}"};
            if (open.last().what != "{")
                return {Mistake::Unclosed, "\\begin{" + open.last().what + "}"};
            // Only another group could still belong to a script's command.
            const bool ofScript = open.takeLast().ofScript;
            script = false;
            ++i;
            qsizetype next = i;
            while (next < source.size() && source[next].isSpace())
                ++next;
            scriptCommand = next < source.size() && source[next] == '{' && ofScript;
        } else if (c == '^' || c == '_') {
            bool &taken = c == '^' ? open.last().super : open.last().sub;
            if (taken)
                return {c == '^' ? Mistake::DoubleSuperscript : Mistake::DoubleSubscript, {}};
            taken = true;
            script = true;
            scriptCommand = false;
            ++i;
            // x^10 raises the 1 alone.
            static const QRegularExpression number("^\\s*([0-9]{2,})");
            if (const auto match = number.match(source.mid(i, 20)); match.hasMatch())
                return {Mistake::LongScript, "x" + QString(c) + "{" + match.captured(1) + "}"};
        } else if (c == '\'') {
            // x'^2 is fine and x^2' is not.
            if (open.last().super && !script)
                return {Mistake::DoubleSuperscript, {}};
            script = false;
            ++i;
        } else if (c == '&') {
            const bool inside = std::any_of(open.begin(), open.end(), [](const Open &o) { return o.what.size() > 1; });
            if (!inside)
                return {Mistake::StrayAmpersand, {}};
            based();
            ++i;
        } else if (c == '\\') {
            const qsizetype start = ++i;
            while (i < source.size() && source[i].unicode() < 128 && source[i].isLetter())
                ++i;
            if (i == start && i < source.size())
                ++i;
            const QString name = source.mid(start, i - start);
            const bool wasScript = script;
            based();
            scriptCommand = wasScript;
            if (name == "begin") {
                open << Open{environmentName(i)};
            } else if (name == "end") {
                const QString ended = environmentName(i);
                if (open.size() == 1)
                    return {Mistake::Unopened, "\\end{" + ended + "}"};
                if (open.last().what == "{")
                    return {Mistake::Unclosed, "{"};
                if (open.last().what != ended)
                    return {Mistake::WrongEnd, "\\begin{" + open.last().what + "} \\end{" + ended + "}"};
                open.removeLast();
            } else if (texts.contains(name) && i < source.size() && source[i] == '{') {
                // Text has signs of its own; only its braces matter.
                int depth = 0;
                for (; i < source.size(); ++i) {
                    if (source[i] == '\\')
                        ++i;
                    else if (source[i] == '{')
                        ++depth;
                    else if (source[i] == '}' && --depth == 0)
                        break;
                }
                if (i >= source.size())
                    return {Mistake::Unclosed, "{"};
                ++i;
                scriptCommand = false;
            }
        } else {
            if (!c.isSpace())
                based();
            ++i;
        }
    }
    if (open.size() > 1)
        return {Mistake::Unclosed, open.last().what == "{" ? QString("{") : "\\begin{" + open.last().what + "}"};
    return {};
}

Latex::Prepared Latex::prepare(const QString &source) {
    Rewriter rewriter;
    Prepared prepared;
    prepared.source = rewriter.convert(withoutComments(source));
    prepared.leftOut = rewriter.leftOut;
    prepared.leftOut.removeDuplicates();
    return prepared;
}
