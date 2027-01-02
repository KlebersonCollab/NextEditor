#if !defined(_WIN32)

#include "bar/run_bar.h"

namespace next {

int RunBar(const BarOptions& /*options*/) {
    return bar_end::kNotWanted;
}

} // namespace next

#endif
