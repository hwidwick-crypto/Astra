#include "log.h"
#include <windows.h>
#include <cstdarg>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>

namespace module_log {
namespace {
std::mutex g_mutex;
std::ofstream g_file;
std::wstring g_path;

std::wstring ResolvePath() {
    wchar_t base[MAX_PATH]{};
    const DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", base, MAX_PATH);
    if (length == 0 || length >= MAX_PATH) return {};
    const auto folder = std::filesystem::path(base) / L"RageLoader" / L"logs";
    std::error_code ec;
    std::filesystem::create_directories(folder, ec);
    if (ec) return {};
    return (folder / L"astra-main.log").wstring();
}

std::string Stamp() {
    SYSTEMTIME now{};
    GetLocalTime(&now);
    char buffer[32]{};
    snprintf(buffer, sizeof(buffer), "%02u:%02u:%02u", now.wHour, now.wMinute, now.wSecond);
    return buffer;
}
} // namespace

void Init() {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_file.is_open()) return;
    g_path = ResolvePath();
    if (g_path.empty()) return;
    // Every process start appends a banner, so several game sessions stay apart.
    g_file.open(g_path, std::ios::app);
    if (!g_file.is_open()) return;
    g_file << "\n===== Astra-Main attached " << Stamp() << " =====\n";
    g_file.flush();
}

void Line(const char* format, ...) {
    if (!format) return;
    char message[1024]{};
    va_list args;
    va_start(args, format);
    vsnprintf(message, sizeof(message), format, args);
    va_end(args);

    const std::string line = "[" + Stamp() + "] " + message;
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_file.is_open()) {
        g_file << line << '\n';
        g_file.flush();
    }
    OutputDebugStringA((line + "\n").c_str());
}
} // namespace module_log