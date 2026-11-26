#pragma once
#include "dashboard.h"

namespace monitor {
int run_nvidia_dashboard(int argc, char **argv, DashboardConfig config,
                         Configuration temperature);
} // namespace monitor
