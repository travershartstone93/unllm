#pragma once
#include "syntax.hpp"
#include "vendor/scipy/rectangular_lsap.h"
#include <cmath>
#include <optional>
#include <unicode/rbnf.h>

class Embeddings {
    QMap<QString, QVector<double>> vectors;

  public:
    explicit Embeddings(QStringList texts) {
        texts.removeAll("");
        texts.removeDuplicates();
        QProcess p;
        p.start(qEnvironmentVariable("EMBEDDER"), {"--embed", qEnvironmentVariable("BGE_DIR")});
        if (!p.waitForStarted())
            throw std::runtime_error("BGE process unavailable");
        p.write((texts.join("\n") + "\n").toUtf8());
        p.closeWriteChannel();
        if (!p.waitForFinished(180000) || p.exitCode() != 0)
            throw std::runtime_error(p.readAllStandardError().constData());
        const auto lines = p.readAllStandardOutput().trimmed().split('\n');
        if (lines.size() != texts.size())
            throw std::runtime_error("BGE response count mismatch");
        for (int i = 0; i < lines.size(); ++i) {
            const auto row = QJsonDocument::fromJson(lines[i]).array();
            if (row.size() != 384)
                throw std::runtime_error("invalid BGE vector");
            for (auto value : row)
                vectors[texts[i]].append(value.toDouble());
        }
    }
    double similarity(const QString &a, const QString &b) const {
        if (!vectors.contains(a) || !vectors.contains(b))
            throw std::runtime_error("unregistered embedding text");
        const auto &x = vectors.constFind(a).value();
        const auto &y = vectors.constFind(b).value();
        double score = 0;
        for (int i = 0; i < x.size(); ++i)
            score += x[i] * y[i];
        return score;
    }
};
struct Evidence {
    QString type;
    QJsonValue value;
    Span span;
    QString predicate;
};
struct Binding {
    Json values, trace;
};
inline QString label(QString key) { return key.replace('_', ' '); }
inline std::optional<int> cardinal(const Token &token) {
    bool ok = false;
    int direct = token.form.toInt(&ok);
    if (ok)
        return direct;
    if (token.pos != "NUM")
        return {};
    UErrorCode error = U_ZERO_ERROR;
    icu::RuleBasedNumberFormat parser(icu::URBNF_SPELLOUT, icu::Locale::getEnglish(), error);
    if (U_FAILURE(error))
        throw std::runtime_error("ICU number parser unavailable");
    auto s = icu::UnicodeString::fromUTF8(token.form.toStdString());
    icu::ParsePosition pos(0);
    icu::Formattable value;
    parser.parse(s, value, pos);
    if (pos.getIndex() != s.length())
        return {};
    int n = value.getLong(error);
    return U_SUCCESS(error) ? std::optional<int>(n) : std::nullopt;
}
inline QVector<Evidence> evidence(const Document &d) {
    QVector<Evidence> out;
    const auto &t = d.tokens;
    auto add = [&](QString type, QJsonValue value, Span s, Span predicate) {
        if (s.begin < s.end)
            out.append({type, value, s, d.text(predicate)});
    };
    // Delimited column declarations supply ordinal positions, including implicit ones.
    for (auto s : d.declarations) {
        int list = -1;
        for (int i = s.begin; i < s.end; ++i) {
            if (t[i].form == ":" || t[i].lemma == "contain")
                list = i + 1;
        }
        if (list < 0)
            continue;
        int parens = 0, start = list, ordinal = 0;
        QVector<Span> items;
        for (int i = list; i <= s.end; ++i) {
            if (i < s.end && t[i].form == "(")
                ++parens;
            if (i < s.end && t[i].form == ")")
                --parens;
            if (i < s.end &&
                (parens > 0 || (t[i].form != "," && t[i].lemma != "and" && t[i].form != ".")))
                continue;
            if (i > start)
                items.append({start, i});
            start = i + 1;
        }
        if (items.size() > 1)
            for (auto item : items)
                add("column", ordinal++, item, item);
    }
    const QList<QPair<QString, QString>> comparators = {
        {"at least", "ge"},     {"at most", "le"},   {"at or above", "ge"}, {"at or below", "le"},
        {"or higher", "ge"},    {"or lower", "le"},  {"or above", "ge"},    {"or below", "le"},
        {"greater than", "gt"}, {"less than", "lt"}, {"more than", "gt"},   {"fewer than", "lt"},
        {"above", "gt"},        {"below", "lt"},     {"equal to", "eq"},    {">=", "ge"},
        {"<=", "le"},           {">", "gt"},         {"<", "lt"},           {"=", "eq"}};
    for (int i = 0; i < t.size(); ++i) {
        int lo = i, hi = i + 1;
        while (lo > 0 && i - lo < 6 && t[lo - 1].sentence == t[i].sentence && t[lo - 1].form != ",")
            --lo;
        while (hi < t.size() && hi - i < 5 && t[hi].sentence == t[i].sentence && t[hi].form != ",")
            ++hi;
        if (auto n = cardinal(t[i])) {
            add("integer", *n, {i, i + 1}, {lo, hi});
            for (const auto &cmp : comparators) {
                const int width = cmp.first.count(' ') + 1;
                bool found = false;
                for (int j = std::max(lo, i - width); j <= i + 1 && j + width <= hi; ++j) {
                    if (d.text({j, j + width}).toLower() != cmp.first)
                        continue;
                    add("comparison", cmp.second, {j, j + width}, {lo, hi});
                    found = true;
                    break;
                }
                if (found)
                    break;
            }
        }
        if (t[i].form == "'" || t[i].form == "\"" || t[i].form == "“") {
            int j = i + 1;
            while (j < t.size() && t[j].sentence == t[i].sentence && t[j].form != t[i].form &&
                   t[j].form != "”")
                ++j;
            if (j > i + 1 && j < t.size() && t[j].sentence == t[i].sentence) {
                add("text", d.text({i + 1, j}), {i + 1, j}, {lo, j + 1});
                i = j;
            }
        }
        if (i < t.size() && (t[i].pos == "NOUN" || t[i].pos == "PROPN")) {
            int start = i;
            while (start > lo &&
                   (t[start - 1].relation == "compound" || t[start - 1].relation == "amod"))
                --start;
            add("enum", d.text({start, i + 1}), {start, i + 1}, {start, i + 1});
        }
    }
    return out;
}
inline Binding assignFields(const Document &d, const QVector<Evidence> &values,
                            const Embeddings &embedding, const Json &fields, Span span) {
    Binding result;
    struct Match {
        int evidence;
        QJsonValue value;
        double score;
    };
    QMap<QString, QVector<Match>> matches;
    for (auto f = fields.begin(); f != fields.end(); ++f) {
        const auto name = f.key(), fieldLabel = label(name);
        const auto declared = f.value().toString();
        const bool ordinal = declared == "column" && (name == "column" || name.endsWith("_column"));
        QMap<QByteArray, Match> distinct;
        for (int i = 0; i < values.size(); ++i) {
            const auto &e = values[i];
            bool local = e.span.begin >= span.begin && e.span.end <= span.end;
            if (!local && !(ordinal && e.type == "column"))
                continue;
            bool scalar = (declared == e.type || (declared == "column" && e.type == "integer"));
            if (!scalar && !(f.value().isArray() && e.type == "enum"))
                continue;
            auto value = e.value;
            double score = embedding.similarity(fieldLabel, e.predicate);
            if (ordinal && e.type == "column")
                score += 0.12;
            if (f.value().isArray()) {
                QString choice;
                double best = -1, second = -1;
                for (auto literal : f.value().toArray()) {
                    double s = embedding.similarity(label(literal.toString()), e.predicate);
                    if (s > best) {
                        second = best;
                        best = s;
                        choice = literal.toString();
                    } else
                        second = std::max(second, s);
                }
                if (best < 0.73 || best - second < 0.045)
                    continue;
                score = best;
                value = Array{choice};
            }
            const auto key = QJsonDocument(Array{value}).toJson(QJsonDocument::Compact);
            if (!distinct.contains(key) || distinct[key].score < score)
                distinct[key] = {i, value, score};
        }
        auto list = distinct.values().toVector();
        std::sort(list.begin(), list.end(), [](auto a, auto b) { return a.score > b.score; });
        matches[name] = list;
    }
    if (fields.isEmpty())
        return result;
    // One assigned witness per field, with a private unassigned column for each row.
    const auto keys = fields.keys();
    const int rows = keys.size(), cols = values.size() + rows;
    QVector<double> weights(rows * cols, -1000.0);
    for (int i = 0; i < rows; ++i) {
        weights[i * cols + values.size() + i] = 0;
        for (const auto &match : matches[keys[i]])
            weights[i * cols + match.evidence] = match.score;
    }
    auto solve = [&](QVector<double> cost, QVector<int64_t> &selected) {
        QVector<int64_t> row(rows), col(rows);
        if (solve_rectangular_linear_sum_assignment(rows, cols, cost.data(), true, row.data(),
                                                    col.data()) != 0)
            throw std::runtime_error("infeasible field assignment");
        selected.resize(rows);
        double sum = 0;
        for (int i = 0; i < rows; ++i) {
            selected[row[i]] = col[i];
            sum += cost[row[i] * cols + col[i]];
        }
        return sum;
    };
    QVector<int64_t> selected, alternative;
    double best = solve(weights, selected);
    for (int i = 0; i < rows; ++i) {
        int j = selected[i];
        if (j >= values.size())
            continue;
        auto without = weights;
        without[i * cols + j] = -1000.0;
        if (best - solve(without, alternative) < 0.025)
            continue;
        const auto &e = values[j];
        const auto &key = keys[i];
        for (const auto &match : matches[key])
            if (match.evidence == j) {
                result.values[key] = match.value;
                result.trace[key] = Json{
                    {"phrase", d.text(e.span)}, {"predicate", e.predicate}, {"value", match.value}};
                break;
            }
    }
    return result;
}
