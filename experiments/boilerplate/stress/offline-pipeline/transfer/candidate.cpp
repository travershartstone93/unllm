#include "binding.hpp"
#include <algorithm>
#include <stdexcept>

static Json readJson(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        throw std::runtime_error("cannot open catalog");
    return QJsonDocument::fromJson(file.readAll()).object();
}
static Binding oldBinding(const QString &text, const Json &fields) {
    Binding result;
    if (fields.size() != 1)
        return result;
    const auto f = fields.begin();
    QStringList words = text.toLower().split(QRegularExpression("[^\\p{L}0-9]+"), Qt::SkipEmptyParts);
    const QStringList names = {"zero", "one",   "two",   "three", "four", "five",
                               "six",  "seven", "eight", "nine",  "ten"};
    QList<int> nums;
    for (auto word : words) {
        bool ok = false;
        int value = word.toInt(&ok);
        if (!ok)
            value = names.indexOf(word);
        if (ok || value >= 0)
            nums.append(value);
    }
    auto quoted = QRegularExpression("['\"]([^'\"]+)['\"]").match(text);
    if ((f.value() == "integer" || f.value() == "column") && nums.size() == 1)
        result.values[f.key()] = nums.first();
    if (f.value() == "text" && quoted.hasMatch())
        result.values[f.key()] = quoted.captured(1);
    return result;
}
static void oldFormats(Document &d, const Json &terms) {
    auto format = [&](const QString &s, const QString &fallback) {
        for (auto w : s.toLower().split(QRegularExpression("[^\\p{L}0-9]+"), Qt::SkipEmptyParts))
            if (terms.contains(w))
                return terms[w].toString();
        return fallback;
    };
    QString body = d.source.simplified();
    auto intro =
        QRegularExpression("^from ([^,]+),\\s*", QRegularExpression::CaseInsensitiveOption).match(body);
    d.input = format(intro.hasMatch() ? intro.captured(1) : body, "text/plain");
    if (intro.hasMatch())
        body.remove(0, intro.capturedLength());
    auto tail = QRegularExpression("\\.\\s*write\\s+(.+)$", QRegularExpression::CaseInsensitiveOption)
                    .match(body);
    auto out = format(tail.captured(1), "text/plain");
    if (tail.hasMatch())
        body.truncate(tail.capturedStart());
    auto roles = body.split(';', Qt::SkipEmptyParts);
    for (int i = 0; i < d.outputs.size(); ++i) {
        auto dest =
            QRegularExpression("\\binto (.+?output)\\b", QRegularExpression::CaseInsensitiveOption)
                .match(roles.value(i));
        d.outputs[i].format = format(dest.captured(1), out);
    }
}
struct Group {
    int first, end;
    Span extent;
    QString text;
};
static QVector<Group> groups(const Document &d, const Output &role) {
    QVector<Group> spans;
    for (int i = 0; i < role.actions.size(); ++i) {
        QStringList parts;
        Span extent = role.actions[i].span;
        for (int j = i; j < role.actions.size() && j < i + 12; ++j) {
            auto s = role.actions[j].span;
            extent = {std::min(extent.begin, s.begin), std::max(extent.end, s.end)};
            parts.append(d.text(s));
            spans.append({i, j + 1, extent, parts.join(" ")});
        }
    }
    return spans;
}
struct Partial {
    Array ops, trace;
    double score = 0;
    QStringList missing;
    bool low = false;
};
template <class T> static void keepBest(QVector<T> &list, int maximum) {
    std::stable_sort(list.begin(), list.end(),
                     [](const T &a, const T &b) { return a.score > b.score; });
    if (list.size() > maximum)
        list.resize(maximum);
}
static QVector<Partial> alternatives(const Document &d, const Output &role, const QVector<Group> &spans,
                                     const Json &catalog, const QMap<QString, QString> &descriptions,
                                     const QVector<Evidence> &values, const Embeddings &embeddings,
                                     bool useOldBinder) {
    QVector<QVector<Partial>> paths(role.actions.size() + 1);
    paths[0].append(Partial{});
    for (const auto &g : spans) {
        struct Choice {
            QString name;
            double score;
        };
        QVector<Choice> choices;
        int n = g.end - g.first;
        for (auto it = descriptions.begin(); it != descriptions.end(); ++it) {
            double parts = 0;
            for (int i = g.first; i < g.end; ++i)
                parts += embeddings.similarity(d.text(role.actions[i].span), it.value());
            double score = 0.6 * embeddings.similarity(g.text, it.value()) + 0.4 * parts / n;
            choices.append({it.key(), score});
        }
        keepBest(choices, 5);
        for (auto choice : choices) {
            auto fields = catalog[choice.name].toObject()["parameters"].toObject();
            auto binding = useOldBinder ? oldBinding(g.text, fields)
                                        : assignFields(d, values, embeddings, fields, g.extent);
            QStringList missing;
            for (auto f = fields.begin(); f != fields.end(); ++f)
                if (!binding.values.contains(f.key()))
                    missing.append(f.key());
            for (auto plan : paths[g.first]) {
                plan.score += choice.score * n + 0.02 * (n - 1);
                plan.low |= choice.score < 0.54;
                plan.missing += missing;
                plan.ops.append(Array{choice.name, binding.values});
                plan.trace.append(
                    Json{{"operation", choice.name},
                         {"phrase", g.text},
                         {"bindings", binding.trace},
                         {"link_phrase", role.actions[g.first].link},
                         {"consumes", plan.ops.size() == 1 ? role.from : "previous operation"},
                         {"missing", QJsonArray::fromStringList(missing)}});
                paths[g.end].append(plan);
            }
        }
        keepBest(paths[g.end], 40);
    }
    return paths.last();
}
int main(int argc, char **argv) try {
    if (argc != 4)
        return 2;
    auto catalog = readJson(argv[1])["outcomes"].toObject();
    auto terms = readJson(argv[2])["format_terms"].toObject();
    auto d = parseRequest(QString::fromUtf8(argv[3]), terms);
    auto variant = qEnvironmentVariable("B40_VARIANT");
    if (variant == "grouping")
        oldFormats(d, terms);
    auto evidencePool = evidence(d);
    QStringList texts;
    QMap<QString, QString> descriptions;
    for (auto c = catalog.begin(); c != catalog.end(); ++c) {
        auto meta = c.value().toObject();
        descriptions[c.key()] = c.key() + ": " + meta["meaning"].toString();
        texts.append(descriptions[c.key()]);
        auto fields = meta["parameters"].toObject();
        for (auto f = fields.begin(); f != fields.end(); ++f) {
            texts.append(label(f.key()));
            for (auto val : f.value().toArray())
                texts.append(label(val.toString()));
        }
    }
    for (auto e : evidencePool)
        texts.append(e.predicate);
    QVector<QVector<Group>> spans;
    Array phrases;
    bool empty = false;
    for (auto role : d.outputs) {
        empty |= role.actions.isEmpty();
        spans.append(groups(d, role));
        for (auto g : spans.last())
            texts.append(g.text);
        for (auto a : role.actions)
            phrases.append(
                Json{{"clause", d.text(a.span)}, {"sentence", d.tokens[a.span.begin].sentence + 1}});
    }
    Embeddings embeddings(texts);
    struct Candidate {
        Array roles, trace;
        double score = 0;
        QStringList missing;
        bool low = false;
    };
    QVector<Candidate> plans{Candidate{}};
    for (int i = 0; i < d.outputs.size() && !empty; ++i) {
        const auto &role = d.outputs[i];
        auto choices = alternatives(d, role, spans[i], catalog, descriptions, evidencePool, embeddings,
                                    variant == "grouping" || variant == "ports");
        QVector<Candidate> next;
        for (const auto &old : plans)
            for (auto option : choices) {
                auto plan = old;
                plan.roles.append(
                    Json{{"format", role.format}, {"from", role.from}, {"operations", option.ops}});
                plan.score += option.score;
                plan.trace += option.trace;
                plan.low |= option.low;
                plan.missing += option.missing;
                next.append(plan);
            }
        keepBest(next, 40);
        plans = next;
    }
    if (empty)
        plans.clear();
    Array ranked;
    QSet<QByteArray> seen;
    for (const auto &p : plans)
        if (p.missing.isEmpty()) {
            auto key = QJsonDocument(p.roles).toJson(QJsonDocument::Compact);
            if (!seen.contains(key))
                ranked.append(Json{{"roles", p.roles}, {"score", p.score}});
            seen.insert(key);
        }
    QString status = "unsupported", question;
    if (!plans.isEmpty()) {
        const auto &best = plans.first();
        if (!best.missing.isEmpty()) {
            status = "clarify";
            question = "Which value should be used for " + best.missing.join(", ") + "?";
        } else if (!best.low)
            status = "ok";
    }
    Json result{{"input", d.input},
                {"shortlist", Array::fromStringList(catalog.keys())},
                {"clauses", phrases},
                {"ports", d.ports},
                {"selected_evidence", plans.isEmpty() ? Array{} : plans.first().trace},
                {"ranked", ranked},
                {"status", status},
                {"question", question}};
    fputs(QJsonDocument(result).toJson(QJsonDocument::Compact).constData(), stdout);
} catch (const std::exception &e) {
    fprintf(stderr, "%s\n", e.what());
    return 1;
}
