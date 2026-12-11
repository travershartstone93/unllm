#pragma once

namespace v5 {
inline constexpr auto standard_file_profile_source = R"std_file_profile(
#include <QDeadlineTimer>
#include <QProcess>
#include <QTemporaryDir>
#include <sched.h>
#include <string_view>

namespace {
void invoke_profiled_standard_file(const char *input, const char *output, const QJsonObject &profile,
                                   qint64 output_limit) {
  namespace fs = std::filesystem;
  namespace wire = unllm::standard_program;

  const auto executable = fs::canonical("/proc/self/exe");
  const auto runtime = executable.parent_path() / "runtime";
  wire::require(fs::is_directory(fs::symlink_status(runtime)), "Missing standard runtime beside the program");
  QTemporaryDir work;
  wire::require(work.isValid(), "Could not allocate a private standard worker directory");

  cpu_set_t available;
  CPU_ZERO(&available);
  wire::require(sched_getaffinity(0, sizeof(available), &available) == 0,
                "Could not determine the available CPU for the standard worker");
  int cpu = 0;
  while (cpu < CPU_SETSIZE && !CPU_ISSET(cpu, &available)) ++cpu;
  wire::require(cpu < CPU_SETSIZE, "No CPU is available for the standard worker");

  const auto limit = [&](const char *option, const char *field) {
    const auto value = QString::number(profile[field].toInteger());
    return QString::fromLatin1(option) + value + ":" + value;
  };
  QProcess worker;
  worker.setProgram("/usr/bin/taskset");
  worker.setProcessEnvironment(QProcessEnvironment{});
  worker.setArguments({"-c", QString::number(cpu), "/usr/bin/bwrap",
      "--die-with-parent", "--unshare-all", "--new-session", "--clearenv",
      "--ro-bind", "/usr", "/usr", "--symlink", "usr/lib", "/lib", "--symlink", "usr/lib", "/lib64",
      "--proc", "/proc", "--dev", "/dev", "--tmpfs", "/tmp",
      "--setenv", "MALLOC_ARENA_MAX", QString::number(profile["malloc_arena_max"].toInteger()),
      "--ro-bind", QFile::decodeName(executable.c_str()), "/app/program",
      "--ro-bind", QFile::decodeName(runtime.c_str()), "/app/runtime",
      "--ro-bind", QFile::decodeName(input), "/input",
      "--bind", work.path(), "/result", "--chdir", "/result", "--",
      "/usr/bin/prlimit", "--core=0", limit("--cpu=", "cpu_seconds"),
      limit("--as=", "address_space_bytes"), limit("--fsize=", "file_size_bytes"),
      "--", "/app/program", "--standard-file-worker"});
  worker.setStandardOutputFile(QProcess::nullDevice());
  const auto diagnostics = work.filePath("worker.stderr");
  worker.setStandardErrorFile(diagnostics);
  QDeadlineTimer deadline(profile["wall_time_ms"].toInteger(), Qt::PreciseTimer);
  worker.start();
  if (!worker.waitForStarted(static_cast<int>(deadline.remainingTime())) ||
      !worker.waitForFinished(static_cast<int>(deadline.remainingTime()))) {
    if (worker.state() != QProcess::NotRunning) {
      worker.kill();
      (void)worker.waitForFinished(1000);
    }
    throw std::runtime_error("Standard worker did not finish within its deadline");
  }
  if (worker.exitStatus() != QProcess::NormalExit || worker.exitCode() != 0) {
    QFile details(diagnostics);
    const auto message = details.open(QIODevice::ReadOnly) ? details.read(2048).trimmed() : QByteArray{};
    throw std::runtime_error(message.isEmpty() ? "Bounded standard worker failed" : message.toStdString());
  }
  const auto private_output = QFile::encodeName(work.filePath("output"));
  wire::require(fs::is_regular_file(fs::symlink_status(private_output.constData())),
                "Standard worker did not produce a regular output file");
  const auto bytes = wire::read_bytes(private_output.constData(), output_limit);
  QFile staged(QFile::decodeName(output));
  wire::require(staged.open(QIODevice::WriteOnly) && staged.write(bytes) == bytes.size() && staged.flush(),
                "Could not stage the bounded standard result");
}
} // namespace
)std_file_profile";
} // namespace v5
