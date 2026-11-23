#pragma once
#include "udpipe.h"
#include <QtCore>
#include <memory>

namespace dep = ufal::udpipe;
using Json = QJsonObject;
using Array = QJsonArray;
struct Token {
    QString form, lemma, pos, relation;
    int sentence, id, head, begin, end;
};
struct Span {
    int begin, end;
}; // half-open token indices
struct Action {
    Span span;
    QString link;
};
struct Output {
    QString format = "text/plain", from = "input";
    QVector<Action> actions;
};
struct Document {
    QString source, input = "text/plain";
    QVector<Token> tokens;
    QVector<Output> outputs;
    QVector<Span> declarations;
    Json ports;
    QString text(Span s) const {
        if (s.begin >= s.end)
            return {};
        return source.mid(tokens[s.begin].begin, tokens[s.end - 1].end - tokens[s.begin].begin);
    }
};
Document parseRequest(const QString &source, const Json &formats);
