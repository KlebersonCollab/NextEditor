#if !defined(_WIN32)

#include "git/askpass.h"
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <string>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace {

namespace fs = std::filesystem;

std::string Env(const char* name) {
    const char* val = std::getenv(name);
    return val ? std::string(val) : std::string{};
}

fs::path RuntimeDir() {
    if (const char* xdg = std::getenv("XDG_RUNTIME_DIR"); xdg && *xdg) return fs::path(xdg) / "nexteditor";
    return fs::path("/tmp") / ("nexteditor-" + std::to_string(::getuid()));
}

int Fail(const std::string& why) {
    std::cerr << "nextaskpass: " << why << '\n';
    return 1;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) return Fail("missing prompt argument");
    const std::string prompt = argv[1];
    const std::string pipeName = Env("NEXTEDITOR_ASKPASS");
    const std::string token = Env("NEXTEDITOR_ASKPASS_TOKEN");
    if (pipeName.empty()) return Fail("no editor channel configured");

    std::string clean = pipeName;
    for (char& c : clean) {
        if (c == '/' || c == '\\') c = '_';
    }
    const fs::path sockPath = RuntimeDir() / (clean + ".sock");
    const std::string s = sockPath.string();
    struct sockaddr_un addr{};
    if (s.size() >= sizeof(addr.sun_path)) return Fail("socket path too long");
    addr.sun_family = AF_UNIX;
    std::memcpy(addr.sun_path, s.c_str(), s.size());

    const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return Fail("could not create socket");
    if (::connect(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) != 0) {
        ::close(fd);
        return Fail("editor is not answering");
    }

    const std::string request = token + "\n" + prompt + "\n";
    size_t sent = 0;
    while (sent < request.size()) {
        const ssize_t n = ::write(fd, request.data() + sent, request.size() - sent);
        if (n <= 0) {
            ::close(fd);
            return Fail("could not send prompt");
        }
        sent += static_cast<size_t>(n);
    }

    std::string answer(next::askpass::kLongest, '\0');
    const ssize_t got = ::read(fd, answer.data(), answer.size());
    ::close(fd);
    if (got <= 0) {
        ::explicit_bzero(answer.data(), answer.size());
        return Fail("no answer received");
    }

    const size_t len = static_cast<size_t>(got);
    const ssize_t wrote = ::write(STDOUT_FILENO, answer.data(), len);
    ::explicit_bzero(answer.data(), answer.size());
    return wrote == got ? 0 : 1;
}

#endif
