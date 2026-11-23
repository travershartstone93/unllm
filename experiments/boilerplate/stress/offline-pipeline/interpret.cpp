// Experimental candidate generator. Its only inputs are English and catalog metadata.
#include <QtCore>
#include <algorithm>
#include <cmath>
#include <vector>

using Json = QJsonObject;
using Array = QJsonArray;
static Json readObject(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) throw std::runtime_error("cannot read catalog");
    return QJsonDocument::fromJson(file.readAll()).object();
}
static QStringList words(const QString& text) {
    return text.toLower().split(QRegularExpression("[^\\p{L}0-9]+"), Qt::SkipEmptyParts);
}
static QString format(const QString& text, const Json& terms, const QString& fallback) {
    for (const auto& word : words(text)) if (terms.contains(word)) return terms[word].toString();
    return fallback;
}
static QMap<QString, Array> encode(const QStringList& texts) {
    QProcess process;
    process.start(qEnvironmentVariable("EMBEDDER"), {"--embed",qEnvironmentVariable("BGE_DIR")});
    if (!process.waitForStarted()) throw std::runtime_error("embedding binary unavailable");
    process.write((texts.join("\n")+"\n").toUtf8());
    process.closeWriteChannel();
    if (!process.waitForFinished(120000) || process.exitCode()!=0)
        throw std::runtime_error(process.readAllStandardError().constData());
    const auto lines=process.readAllStandardOutput().trimmed().split('\n');
    if (lines.size()!=texts.size()) throw std::runtime_error("embedding count mismatch");
    QMap<QString,Array> vectors;
    for (int i=0;i<texts.size();++i) {
        const auto vector=QJsonDocument::fromJson(lines[i]).array();
        if (vector.size()!=384) throw std::runtime_error("embedding dimension mismatch");
        vectors.insert(texts[i],vector);
    }
    return vectors;
}
struct Clause {QString text; int role;};
struct Plan {Array roles; double score;};
struct Option {QString name; Json params; double score; bool complete;};
static QList<Option> options(const QString& text, const Json& catalog, const QMap<QString,Array>& vectors) {
    QList<Option> result;
    const auto clause=vectors.value(text);
    const QStringList numerals={"zero","one","two","three","four","five","six","seven","eight","nine","ten"};
    QList<int> numbers;
    for (const auto& word:words(text)) {
        bool ok=false;
        int value=word.toInt(&ok);
        if (!ok) value=numerals.indexOf(word);
        if (ok || value>=0) numbers.append(value);
    }
    const auto quoted=QRegularExpression("['\"]([^'\"]+)['\"]").match(text);
    for (auto entry=catalog.begin();entry!=catalog.end();++entry) {
        const auto meta=entry.value().toObject();
        const auto vector=vectors.value(entry.key()+": "+meta["meaning"].toString());
        double score=0;
        for (int j=0;j<clause.size();++j) score+=clause[j].toDouble()*vector[j].toDouble();
        const auto fields=meta["parameters"].toObject();
        Json params;
        // A lone scalar can fill a single matching slot. Multiple same-type slots need an explicit binder.
        if (fields.size()==1) {
            const auto field=fields.begin();
            const auto type=field.value().toString();
            if ((type=="integer" || type=="column") && numbers.size()==1) params[field.key()]=numbers.first();
            if (type=="text" && quoted.hasMatch()) params[field.key()]=quoted.captured(1);
        }
        result.append({entry.key(),params,score,params.size()==fields.size()});
    }
    std::sort(result.begin(),result.end(),[](const Option& a,const Option& b){
        return a.score==b.score ? a.name<b.name : a.score>b.score;
    });
    return result.mid(0,5);
}
int main(int argc,char** argv) try {
    if (argc!=4) return 2;
    const Json catalog=readObject(argv[1])["outcomes"].toObject();
    const Json terms=readObject(argv[2])["format_terms"].toObject();
    const QString request=QString::fromUtf8(argv[3]).simplified();
    QString body=request;
    const auto intro=QRegularExpression("^from ([^,]+),\\s*",QRegularExpression::CaseInsensitiveOption).match(body);
    QString input=format(intro.hasMatch()?intro.captured(1):body,terms,"text/plain");
    if (intro.hasMatch()) body.remove(0,intro.capturedLength());
    const auto tail=QRegularExpression("\\.\\s*write\\s+(.+)$",QRegularExpression::CaseInsensitiveOption).match(body);
    const QString output=format(tail.captured(1),terms,"text/plain");
    if (tail.hasMatch()) body.truncate(tail.capturedStart());
    const auto roleTexts=body.split(';',Qt::SkipEmptyParts);
    Array roles;
    QList<Clause> clauses;
    QStringList texts;
    for (auto it=catalog.begin();it!=catalog.end();++it)
        texts<<it.key()+": "+it.value().toObject()["meaning"].toString();
    for (int i=0;i<roleTexts.size();++i) {
        QString part=roleTexts[i].trimmed();
        QString source="input";
        const auto ref=QRegularExpression("^from (.+?),\\s*",QRegularExpression::CaseInsensitiveOption).match(part);
        if (ref.hasMatch()) {
            if (ref.captured(1).contains("output",Qt::CaseInsensitive)) source=i?QString("r%1").arg(i):"unresolved";
            part.remove(0,ref.capturedLength());
        }
        const auto dest=QRegularExpression("\\binto (.+?output)\\b",QRegularExpression::CaseInsensitiveOption).match(part);
        roles.append(Json{{"format",format(dest.captured(1),terms,output)},{"from",source},{"operations",Array{}}});
        if (dest.hasMatch()) part.truncate(dest.capturedStart());
        QStringList parts;
        const auto before=QRegularExpression("^(before|after) (.+?),\\s*(.+)$",QRegularExpression::CaseInsensitiveOption).match(part);
        if (before.hasMatch()) {
            parts<<before.captured(2)<<before.captured(3);
            if (before.captured(1).compare("before",Qt::CaseInsensitive)==0) std::reverse(parts.begin(),parts.end());
        } else parts=part.split(QRegularExpression("\\s*,?\\s*\\b(?:then|and)\\b\\s*",QRegularExpression::CaseInsensitiveOption),Qt::SkipEmptyParts);
        for (const auto& phrase:parts) {clauses.append({phrase.trimmed(),i});texts<<phrase.trimmed();}
    }
    texts.removeDuplicates();
    const auto vectors=encode(texts);
    std::vector<Plan> plans{{roles,0}};
    Array trace;
    QString clarification;
    bool low=false;
    for (const auto& clause:clauses) {
        const auto choices=options(clause.text,catalog,vectors);
        Array scores;
        for (const auto& choice:choices) scores.append(Json{{"operation",choice.name},{"score",choice.score},{"parameters",choice.params},{"complete",choice.complete}});
        trace.append(Json{{"clause",clause.text},{"options",scores}});
        if (choices.isEmpty() || choices.first().score<0.54) low=true;
        if (!choices.isEmpty() && !choices.first().complete && clarification.isEmpty()) {
            QStringList missing;
            for (const auto& key:catalog[choices.first().name].toObject()["parameters"].toObject().keys())
                if (!choices.first().params.contains(key)) missing<<key;
            clarification="What value should I use for "+missing.join(", ")+"?";
        }
        std::vector<Plan> next;
        for (const auto& plan:plans) for (const auto& choice:choices) if (choice.complete) {
            Plan p=plan; auto role=p.roles[clause.role].toObject(); auto ops=role["operations"].toArray();
            ops.append(Array{choice.name,choice.params});role["operations"]=ops;p.roles[clause.role]=role;
            p.score+=choice.score;next.push_back(p);
        }
        plans=std::move(next);
        if (plans.size()>5000) {plans.clear();low=true;break;}
    }
    const auto originals=plans;
    for (const auto& plan:originals) for (int i=0;i<roles.size();++i) {
        auto role=plan.roles[i].toObject();auto ops=role["operations"].toArray();
        if (ops.size()!=2 || ops[0]==ops[1]) continue;
        Plan alternate=plan;role["operations"]=Array{ops.at(1),ops.at(0)};alternate.roles[i]=role;
        alternate.score-=0.045;plans.push_back(alternate);
    }
    std::stable_sort(plans.begin(),plans.end(),[](const Plan& a,const Plan& b){return a.score>b.score;});
    Array ranked;QSet<QByteArray> seen;
    for (const auto& plan:plans) {
        auto key=QJsonDocument(plan.roles).toJson(QJsonDocument::Compact);
        if (!seen.contains(key)) ranked.append(Json{{"roles",plan.roles},{"score",plan.score}});
        seen.insert(key);
    }
    QString status=!clarification.isEmpty()?"clarify":(low||ranked.isEmpty()?"unsupported":"ok");
    Json report{{"input",input},{"shortlist",QJsonArray::fromStringList(catalog.keys())},{"clauses",trace},{"ranked",ranked},{"status",status},{"question",clarification}};
    fputs(QJsonDocument(report).toJson(QJsonDocument::Compact).constData(),stdout);
} catch(const std::exception& error) {fprintf(stderr,"%s\n",error.what());return 1;}
