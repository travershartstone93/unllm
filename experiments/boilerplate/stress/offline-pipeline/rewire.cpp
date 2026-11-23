// Rebind one declared file input on a catalog goal. Never edit generated C++.
#include <QtCore>
#include <stdexcept>

using Json = QJsonObject;
using Array = QJsonArray;
static QByteArray readFile(QString name) {
    QFile f(name);
    if (!f.open(QIODevice::ReadOnly)) throw std::runtime_error("input unavailable");
    return f.readAll();
}
int main(int argc, char** argv) try {
    if (argc!=5) return 2;
    const auto graph=QJsonDocument::fromJson(readFile(argv[1])).object();
    const auto route=QJsonDocument::fromJson(readFile(argv[2])).object();
    const auto args=route["args"].toArray(), goals=route["goals"].toArray(), roles=graph["roles"].toArray();
    if (roles.isEmpty() || args.size()!=roles.size()+1 || goals.size()!=roles.size())
        throw std::runtime_error("role arity mismatch");
    auto lines=QString::fromUtf8(readFile(argv[3])).split('\n');
    QMap<QString,int> prior;
    bool changed=false;
    for (int i=0;i<roles.size();++i) {
        const auto role=roles[i].toObject();
        const auto id=role["id"].toString(), from=role["from"].toString();
        if (id.isEmpty() || prior.contains(id) || from.isEmpty()) throw std::runtime_error("missing or duplicate port");
        if (from!="input") {
            if (!prior.contains(from)) throw std::runtime_error("ambiguous or nonpreceding producer");
            int index=prior[from];
            const auto expected=role["accepts"].toString(), actual=roles[index].toObject()["format"].toString();
            if (expected.isEmpty() || expected!=actual) throw std::runtime_error("incompatible port types");
            const auto target=goals[i].toString();
            int matches=0;
            for (auto& line:lines) {
                const auto fields=line.simplified().split(' ');
                if (fields.first()!=target) continue;
                if (fields.size()!=7 || fields[4]!=":" || fields[6]!=args[i+1].toString())
                    throw std::runtime_error("unsupported provider signature");
                auto replacement=fields;
                if (fields[5]!=args[index+1].toString()) {
                    if (fields[5]!=args[0].toString()) throw std::runtime_error("undeclared previous binding");
                    replacement[5]=args[index+1].toString();
                    line=replacement.join(" ");changed=true;
                }
                ++matches;
            }
            if (matches!=1) throw std::runtime_error("missing or duplicate provider");
        }
        prior.insert(id,i);
    }
    QFile out(argv[4]);
    if (!out.open(QIODevice::WriteOnly) || out.write(lines.join("\n").toUtf8())<0) throw std::runtime_error("cannot publish library");
    puts(changed?"rewired":"unchanged");
} catch(const std::exception& e) {fprintf(stderr,"%s\n",e.what());return 1;}
