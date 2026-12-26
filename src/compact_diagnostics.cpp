#include <cstddef>

// Let libstdc++ print the original type name on termination. Reporting
// demangling failure keeps its normal diagnostic and abort path intact.
extern "C" char *__wrap___cxa_demangle(const char *, char *, std::size_t *, int *status) noexcept {
  if (status) *status = -2;
  return nullptr;
}
