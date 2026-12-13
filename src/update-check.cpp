#include "update-check.hpp"

#include <util/base.h>
#include <windows.h>
#include <shellapi.h>
#include <winhttp.h>

#include <array>
#include <atomic>
#include <charconv>
#include <memory>
#include <regex>
#include <thread>

namespace {
constexpr wchar_t release_url[] = L"https://github.com/40469420/gamepad-overlay/releases/latest";
using Version = std::array<unsigned, 3>;
using HttpHandle = std::unique_ptr<void, decltype(&WinHttpCloseHandle)>;
std::atomic<bool> update_available{};
std::thread worker;

bool parse_version(const std::string &tag, Version &version) {
    const char *cursor = tag.data() + (!tag.empty() && tag.front() == 'v');
    const char *end = tag.data() + tag.size();
    for (auto &part : version) {
        const auto result = std::from_chars(cursor, end, part);
        if (result.ec != std::errc{})
            return false;
        cursor = result.ptr;
        if (&part == &version.back())
            return cursor == end;
        if (cursor == end || *cursor++ != '.')
            return false;
    }
    return false;
}

std::string fetch_release() {
    HttpHandle session(WinHttpOpen(L"Gamepad Overlay/" GAMEPAD_OVERLAY_VERSION_W,
                                   WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0),
                       WinHttpCloseHandle);
    if (!session || !WinHttpSetTimeouts(session.get(), 2000, 2000, 2000, 2000))
        return {};
    HttpHandle connection(WinHttpConnect(session.get(), L"api.github.com", INTERNET_DEFAULT_HTTPS_PORT, 0),
                          WinHttpCloseHandle);
    if (!connection)
        return {};
    HttpHandle request(WinHttpOpenRequest(connection.get(), L"GET",
                                          L"/repos/40469420/gamepad-overlay/releases/latest",
                                          nullptr, nullptr, nullptr, WINHTTP_FLAG_SECURE),
                       WinHttpCloseHandle);
    if (!request ||
        !WinHttpSendRequest(request.get(), L"Accept: application/vnd.github+json", DWORD(-1),
                            nullptr, 0, 0, 0) ||
        !WinHttpReceiveResponse(request.get(), nullptr))
        return {};

    DWORD status = 0, size = sizeof(status);
    if (!WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             nullptr, &status, &size, nullptr) || status != 200)
        return {};

    std::string body;
    char buffer[4096];
    DWORD received = 0;
    const ULONGLONG deadline = GetTickCount64() + 3000;
    do {
        if (!WinHttpReadData(request.get(), buffer, sizeof(buffer), &received))
            return {};
        body.append(buffer, received);
        if (body.size() > 512 * 1024 || GetTickCount64() > deadline)
            return {};
    } while (received != 0);
    return body;
}

void check() {
    const auto body = fetch_release();
    static const std::regex tag_field(R"tag("tag_name"\s*:\s*"([^"]+)")tag");
    std::smatch tag;
    Version latest{}, installed{};
    const std::string version = GAMEPAD_OVERLAY_VERSION;
    const auto suffix = version.find('-');
    if (std::regex_search(body, tag, tag_field) && parse_version(tag[1].str(), latest) &&
        parse_version(version.substr(0, suffix), installed) &&
        (latest > installed || (suffix != std::string::npos && latest == installed))) {
        update_available = true;
        blog(LOG_INFO, "[Gamepad Overlay] Update available: %s. Open source properties for the release link.",
             tag[1].str().c_str());
    }
}
} // namespace

void start_update_check() {
    wchar_t disabled[2]{};
    if (GetEnvironmentVariableW(L"GAMEPAD_OVERLAY_DISABLE_UPDATE_CHECK", disabled, 2) == 1 &&
        disabled[0] == L'1')
        return;
    try {
        worker = std::thread([] {
            try {
                check();
            } catch (...) {
                blog(LOG_DEBUG, "[Gamepad Overlay] Update check failed.");
            }
        });
    } catch (...) {
        blog(LOG_DEBUG, "[Gamepad Overlay] Could not start update check.");
    }
}

void stop_update_check() {
    if (worker.joinable())
        worker.join();
}

bool has_overlay_update() { return update_available; }

void open_overlay_release() {
    ShellExecuteW(nullptr, L"open", release_url, nullptr, nullptr, SW_SHOWNORMAL);
}
