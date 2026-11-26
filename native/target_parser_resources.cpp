// Compile the pinned ANTLR target sources as data. Only explicitly emitted user
// projects receive those files; the installed CLI needs no generator process.
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSaveFile>
#include <QTemporaryDir>
#include <iostream>
#include <stdexcept>
namespace {
QByteArray read(const QString &p) {
  QFile f(p);
  if (!f.open(QIODevice::ReadOnly))
    throw std::runtime_error("Cannot read " + p.toStdString());
  return f.readAll();
}
QByteArray hash(const QByteArray &s) {
  return QCryptographicHash::hash(s, QCryptographicHash::Sha256).toHex();
}
} // namespace
int main(int argc, char **argv) try {
  if (argc != 6)
    throw std::runtime_error(
        "Usage: target-parser-resources JAVA JAR LOCK GRAMMAR OUTPUT.cpp");
  const auto name = QFileInfo(argv[2]).fileName();
  auto lock =
      QJsonDocument::fromJson(read(argv[3])).object()["downloads"].toObject();
  if (hash(read(argv[2])) !=
      lock[name].toObject()["sha256"].toString().toLatin1())
    throw std::runtime_error("ANTLR digest mismatch");
  QTemporaryDir temp("/tmp/unllm-target-parser-XXXXXX");
  if (!temp.isValid() || !QFile::copy(argv[4], temp.filePath("Arithmetic.g4")))
    throw std::runtime_error("Cannot stage grammar");
  QProcess antlr;
  antlr.setWorkingDirectory(temp.path());
  antlr.start(argv[1], {"-jar", argv[2], "-Dlanguage=Python3", "-visitor",
                        "-no-listener", "Arithmetic.g4"});
  if (!antlr.waitForFinished(60000) ||
      antlr.exitStatus() != QProcess::NormalExit || antlr.exitCode())
    throw std::runtime_error("ANTLR failed: " +
                             antlr.readAllStandardError().toStdString());
  QByteArray code = "#include \"python_target_text.h\"\nnamespace "
                    "unllm::native::python_target {\n";
  code += "std::string_view parserGrammarHash(){return \"" +
          hash(read(argv[4])) + "\";}\n";
  code += "ParserFiles parserFiles(){return {{\n";
  for (QString filename :
       {"ArithmeticLexer.py", "ArithmeticParser.py", "ArithmeticVisitor.py"}) {
    auto source = read(temp.filePath(filename));
    if (source.contains(")antlr_target\""))
      throw std::runtime_error("Unexpected string delimiter in grammar output");
    code += "{\"" + filename.toUtf8() + "\",R\"antlr_target(" + source +
            ")antlr_target\"},\n";
  }
  code += "}};}\n}\n";
  QSaveFile output(argv[5]);
  if (!output.open(QIODevice::WriteOnly) || output.write(code) != code.size() ||
      !output.commit())
    throw std::runtime_error("Cannot save parser resources");
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}
