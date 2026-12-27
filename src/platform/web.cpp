#include "platform/web.h"
#include <memory>
#include <windows.h>

#include <winhttp.h>

namespace next {
namespace {

constexpr int kTimeout = 10000;

struct CloseHandleOfWeb {
    void operator()(void* handle) const { WinHttpCloseHandle(handle); }
};
using WebHandle = std::unique_ptr<void, CloseHandleOfWeb>;

} // namespace

WebAnswer ReadWeb(const std::string& address, size_t largest) {
    const std::wstring wide(address.begin(), address.end()); // the addresses made here are ASCII
    wchar_t host[256] = {}, path[2048] = {};
    URL_COMPONENTS parts{};
    parts.dwStructSize = sizeof(parts);
    parts.lpszHostName = host, parts.dwHostNameLength = ARRAYSIZE(host);
    parts.lpszUrlPath = path, parts.dwUrlPathLength = ARRAYSIZE(path);
    if (!WinHttpCrackUrl(wide.c_str(), 0, 0, &parts)) return {};

    const WebHandle session(WinHttpOpen(L"plugin-list/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session) return {};
    WinHttpSetTimeouts(session.get(), kTimeout, kTimeout, kTimeout, kTimeout);
    const WebHandle connection(WinHttpConnect(session.get(), host, parts.nPort, 0));
    if (!connection) return {};
    const DWORD flags = parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0;
    const WebHandle request(WinHttpOpenRequest(connection.get(), L"GET", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags));
    if (!request || !WinHttpSendRequest(request.get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) || !WinHttpReceiveResponse(request.get(), nullptr)) return {};

    DWORD status = 0, size = sizeof(status);
    WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX);
    WebAnswer answer{static_cast<int>(status), {}, false};
    char block[16384];
    for (DWORD read = 0; WinHttpReadData(request.get(), block, sizeof(block), &read) && read > 0;) {
        answer.body.append(block, read);
        if (answer.body.size() > largest) return {static_cast<int>(status), {}, true};
    }
    return answer;
}

} // namespace next
