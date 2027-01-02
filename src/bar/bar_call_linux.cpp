#if !defined(_WIN32)

#include "bar/bar_call.h"

namespace next {

struct BarCall::State {
    std::string problem;
};

BarCall::BarCall() : m_state(std::make_unique<State>()) {}
BarCall::~BarCall() = default;

void BarCall::Open(void* /*window*/, const Check* /*check*/) {}
void BarCall::Close() {}
bool BarCall::SetKeys(const std::string& /*keys*/) { return false; }
bool BarCall::SetMicrophone(const std::string& /*word*/, unsigned /*tint*/, bool /*canMute*/) { return false; }
const std::string& BarCall::Problem() const { return m_state->problem; }
void BarCall::SetWaiting(int /*waiting*/) {}
void BarCall::ShowAgain() {}

} // namespace next

#endif
