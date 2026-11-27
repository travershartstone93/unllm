#pragma once
#include "transfer_support.h"
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

namespace v5 {
inline void flush_job_path(const fs::path &path, bool directory = false) {
  const auto fd = ::open(path.c_str(),
                         O_RDONLY | O_CLOEXEC | (directory ? O_DIRECTORY : 0));
  check(fd >= 0, "Cannot open job data for sync: " + path.string());
  const auto status = ::fsync(fd);
  ::close(fd);
  check(status == 0, "Cannot sync job data: " + path.string());
}

class JobLock {
  int fd;

public:
  explicit JobLock(const fs::path &directory)
      : fd(::open((directory / "writer.lock").c_str(),
                  O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600)) {
    check(fd >= 0, "Cannot open build job lock");
    if (::flock(fd, LOCK_EX | LOCK_NB) != 0) {
      ::close(fd);
      throw std::runtime_error("Build job already has a writer");
    }
  }
  ~JobLock() { ::close(fd); }
  JobLock(const JobLock &) = delete;
  JobLock &operator=(const JobLock &) = delete;
};
} // namespace v5
