#pragma once

namespace v5 {
// Returns 3 for a behavioral assertion failure. Invalid inputs or build
// failures are reported by the existing verifier's exception handler.
int verify_generated_sequence(int argc, char **argv);
}
