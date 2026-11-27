#pragma once

#include <filesystem>

namespace v5 {
int report_acceptance_status(int argc, char **argv, const std::filesystem::path &source);
}
