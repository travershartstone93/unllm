#include "spec_builder.h"

#include "goal_draft_review.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QFile>

#include <iostream>

int main(int argc, char **argv) try {
  QApplication app(argc, argv);
  QCoreApplication::setApplicationName("v5-spec-builder");
  QCommandLineParser parser;
  parser.setApplicationDescription("Review and answer questions about a typed application draft.");
  parser.addHelpOption();
  parser.addPositionalArgument("registry", "Typed question registry", "QUESTIONS.json");
  parser.addPositionalArgument("draft", "Typed draft to open at launch", "[DRAFT.json]");
  parser.process(app);
  const auto paths = parser.positionalArguments();
  if (paths.size() < 1 || paths.size() > 2) parser.showHelp(2);

  using namespace unllm::native;
  experiment::SpecBuilder builder(Json::parse(read_file(
      QFile::encodeName(paths.front()).toStdString(), experiment::question_registry_file_limit)));
  if (paths.size() == 2) builder.open_draft(paths.back());
  builder.show();
  return app.exec();
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 2;
}
