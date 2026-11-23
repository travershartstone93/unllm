#include "syntax.hpp"
#include <algorithm>
#include <stdexcept>

static QVector<Span> tokenize(Document &doc) {
    std::unique_ptr<dep::model> model(dep::model::load(qgetenv("UDPIPE_MODEL").constData()));
    if (!model)
        throw std::runtime_error("UDPipe model unavailable");
    std::unique_ptr<dep::input_format> reader(model->new_tokenizer(""));
    if (!reader)
        throw std::runtime_error("UDPipe tokenizer unavailable");
    const auto utf8 = doc.source.toStdString();
    reader->set_text(utf8);
    dep::sentence sentence;
    std::string error;
    int offset = 0;
    QVector<Span> sentences;
    while (reader->next_sentence(sentence, error)) {
        if (!model->tag(sentence, "", error) || !model->parse(sentence, "", error))
            throw std::runtime_error(error);
        const int start = doc.tokens.size();
        for (size_t i = 1; i < sentence.words.size(); ++i) {
            const auto &w = sentence.words[i];
            QString form = QString::fromStdString(w.form);
            int begin = doc.source.indexOf(form, offset);
            if (begin < 0)
                throw std::runtime_error("UDPipe token cannot be aligned to its source");
            offset = begin + form.size();
            doc.tokens.append({form, QString::fromStdString(w.lemma).toLower(),
                               QString::fromStdString(w.upostag), QString::fromStdString(w.deprel),
                               sentences.size(), w.id, w.head, begin, offset});
        }
        if (doc.tokens.size() > start)
            sentences.append({start, doc.tokens.size()});
    }
    if (!error.empty())
        throw std::runtime_error(error);
    return sentences;
}
static bool has(const Document &d, Span s, const QSet<QString> &words) {
    for (int i = s.begin; i < s.end; ++i)
        if (words.contains(d.tokens[i].lemma) || words.contains(d.tokens[i].form.toLower()))
            return true;
    return false;
}
static QString mime(const Document &d, Span s, const Json &terms) {
    // A literal media type is stronger evidence than a nearby generic word such as "text".
    const auto raw = d.text(s).toLower();
    for (const auto &value : terms)
        if (raw.contains(value.toString()))
            return value.toString();
    for (int i = s.begin; i < s.end; ++i) {
        auto term = terms.value(d.tokens[i].form.toLower()).toString();
        if (!term.isEmpty())
            return term;
    }
    return {};
}
static int findForm(const Document &d, Span s, const QSet<QString> &forms) {
    for (int i = s.begin; i < s.end; ++i)
        if (forms.contains(d.tokens[i].form.toLower()))
            return i;
    return s.end;
}
static void addActions(Document &d, Span span) {
    auto &actions = d.outputs.last().actions;
    const auto &t = d.tokens;
    while (span.end > span.begin && t[span.end - 1].pos == "PUNCT")
        --span.end;
    if (span.begin == span.end)
        return;
    // A fronted subordinate event carries an explicit order relation.
    const auto first = t[span.begin].form.toLower();
    const int comma = findForm(d, span, {","});
    if ((first == "before" || first == "after") && comma < span.end && comma + 1 < span.end) {
        Action subordinate{{span.begin + 1, comma}, d.text({span.begin, comma})};
        Action main{{comma + 1, span.end}, subordinate.link};
        if (first == "before")
            actions << main << subordinate;
        else
            actions << subordinate << main;
        return;
    }
    // A purpose clause naming an earlier result can introduce its prerequisite later.
    if (!actions.isEmpty() && first == "to" && comma + 1 < span.end &&
        has(d, {span.begin, comma}, {"those", "these", "that"}) && t[comma + 1].lemma == "first" &&
        has(d, {span.begin, comma}, {"obtain", "get", "produce", "create"})) {
        actions.insert(actions.size() - 1, {{comma + 2, span.end}, d.text({span.begin, comma + 2})});
        actions.last().link = d.text({span.begin, comma + 2});
        return;
    }
    int start = span.begin;
    QString link = actions.isEmpty() ? QString() : d.text(span);
    for (int i = span.begin + 1; i < span.end - 1; ++i) {
        const auto &token = t[i];
        bool separates = token.lemma == "then";
        if (token.relation == "cc" && token.lemma == "and") {
            const auto &next = t[i + 1];
            separates = next.pos == "VERB" && next.relation == "conj" && next.head > 0;
        }
        if (!separates)
            continue;
        int end = i;
        while (end > start && t[end - 1].pos == "PUNCT")
            --end;
        if (end > start)
            actions.append({{start, end}, link});
        start = i + 1;
        link = token.form;
    }
    if (start < span.end)
        actions.append({{start, span.end}, link});
}
Document parseRequest(const QString &source, const Json &formats) {
    Document d;
    d.source = source;
    d.outputs.append(Output{});
    const auto sentences = tokenize(d);
    const QSet<QString> destinations = {"write", "save", "output", "return", "export", "store"};
    for (Span sentence : sentences) {
        for (int start = sentence.begin; start < sentence.end;) {
            const int stop = findForm(d, {start, sentence.end}, {";"});
            Span s{start, stop};
            start = stop + 1;
            if (s.begin >= s.end)
                continue;
            const auto &t = d.tokens;
            QString first = t[s.begin].form.toLower();
            if (s.begin > sentence.begin && has(d, s, {"output", "destination"}) &&
                !d.outputs.last().actions.isEmpty()) {
                Output next;
                if (first == "from" && has(d, {s.begin, findForm(d, s, {","})}, {"output"}))
                    next.from = "r" + QString::number(d.outputs.size());
                d.outputs.append(next);
            }
            if (first == "arguments" || first == "usage" ||
                (first == "reject" && has(d, s, {"missing"})))
                continue;
            if (has(d, s, {"cli", "program", "tool", "app"}) &&
                has(d, s, {"build", "create", "reusable", "implement", "write"}))
                continue;
            if (first == "from") {
                int comma = findForm(d, s, {","});
                if (comma < s.end) {
                    auto from = mime(d, {s.begin, comma}, formats);
                    if (!from.isEmpty()) {
                        d.input = from;
                        d.ports["input"] = d.text({s.begin, comma});
                    }
                    s.begin = comma + 1;
                    if (s.begin >= s.end)
                        continue;
                    first = t[s.begin].form.toLower();
                }
            }
            const bool output = destinations.contains(first);
            const auto m = mime(d, s, formats);
            if (!output &&
                (first == "read" || first == "input" || first == "source" ||
                 (has(d, s, {"input", "source", "file", "database", "log"}) &&
                  has(d, s, {"be", "contains", "contain", "list"}))) &&
                !m.isEmpty()) {
                d.input = m;
                d.ports["input"] = d.text(s);
                d.declarations.append(s);
                // A coordinated action can share a sentence with the input declaration.
                int andAt = findForm(d, s, {"then", "and"});
                if (andAt + 1 < s.end && t[andAt + 1].pos == "VERB" && t[andAt + 1].relation == "conj")
                    addActions(d, {andAt + 1, s.end});
                continue;
            }
            int dest = findForm(d, s, {"into"});
            if (dest < s.end && has(d, {dest, s.end}, {"output", "destination", "file"})) {
                auto out = mime(d, {dest, s.end}, formats);
                if (!out.isEmpty())
                    d.outputs.last().format = out;
                d.ports["output"] = d.text({dest, s.end});
                s.end = dest;
            }
            if (output) {
                const int as = findForm(d, s, {"as", "to", "into"});
                const int fmtStart = as < s.end ? as : s.begin;
                auto out = mime(d, {fmtStart, s.end}, formats);
                if (!out.isEmpty())
                    d.outputs.last().format = out;
                d.ports["output"] = d.text({fmtStart, s.end});
                const int modifier =
                    findForm(d, {s.begin + 1, fmtStart}, {"in", "after", "before", "by"});
                if (modifier < fmtStart)
                    addActions(d, {modifier, fmtStart});
                else if (first == "return" && as > s.begin + 1)
                    addActions(d, {s.begin + 1, as});
                continue;
            }
            addActions(d, s);
        }
    }
    return d;
}
