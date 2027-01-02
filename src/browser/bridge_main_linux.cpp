#if !defined(_WIN32)

#include "platform/json_text.h"
#include "remote/channel.h"
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>
#include <unistd.h>

namespace {

bool ReadExact(int fd, void* buffer, size_t count) {
    auto* ptr = static_cast<unsigned char*>(buffer);
    size_t got = 0;
    while (got < count) {
        const ssize_t n = ::read(fd, ptr + got, count - got);
        if (n <= 0) return false;
        got += static_cast<size_t>(n);
    }
    return true;
}

bool WriteExact(int fd, const void* buffer, size_t count) {
    const auto* ptr = static_cast<const unsigned char*>(buffer);
    size_t sent = 0;
    while (sent < count) {
        const ssize_t n = ::write(fd, ptr + sent, count - sent);
        if (n <= 0) return false;
        sent += static_cast<size_t>(n);
    }
    return true;
}

} // namespace

int main() {
    next::RemoteChannel channel;
    const std::string pipeName = "NextBrowser-" + std::to_string(::getpid());
    if (!channel.Open(pipeName, nullptr)) return 1;

    for (;;) {
        uint32_t length = 0;
        if (!ReadExact(STDIN_FILENO, &length, sizeof(length))) break;
        if (length == 0 || length > (16u << 20)) break;

        std::string message(length, '\0');
        if (!ReadExact(STDIN_FILENO, message.data(), length)) break;

        const auto editors = next::ListeningEditors();
        std::string reply = R"({"error":"No NextEditor window is open"})";
        if (!editors.empty()) {
            if (auto ans = next::AskEditor(editors.front(), message)) {
                reply = *ans;
            }
        }

        const uint32_t outLen = static_cast<uint32_t>(reply.size());
        if (!WriteExact(STDOUT_FILENO, &outLen, sizeof(outLen))) break;
        if (!WriteExact(STDOUT_FILENO, reply.data(), reply.size())) break;
    }
    return 0;
}

#endif
