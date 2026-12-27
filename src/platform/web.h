#pragma once
#include <string>

namespace next {

struct WebAnswer {
    /// HTTP status, 0 when nothing answered.
    int status = 0;
    std::string body;
    bool isTooLarge = false;
};

/// Reads an address and waits for it, so call it outside of the thread that draws. Sends no data of the person.
/// Stops at an answer larger than `largest` bytes, which comes back without its body.
WebAnswer ReadWeb(const std::string& address, size_t largest);

} // namespace next
