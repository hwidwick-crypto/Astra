#include "log.h"
#include <windows.h>
#include <shlobj.h>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <deque>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <vector>
#include "log_sink.hpp"

namespace {
constexpr size_t kMaxEntries = 600;
constexpr unsigned long long kMaxFileBytes = 1024ull * 1024ull;

std::mutex g_mutex;
std::deque<logging::Entry> g_entries;
std::ofstream g_file;
std::wstring g_path;
std::atomic<unsigned long long> g_revision{0};
bool g_ready = false;

const char* TagFor(logging::Level level) {
    switch (level) {
    case logging::Level::Trace: return "TRACE";
    case logging::Level::Success: return "OK";
    case logging::Level::Warning: return "WARN";
    case logging::Level::Error: return "ERR";
    default: return "INFO";
    }
}

std::string Trim(std::string text) {
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r' || text.back() == ' '))
        text.pop_back();
    size_t first = 0;
    while (first < text.size() && (text[first] == ' ' || text[first] == '\t'))
        ++first;
    return text.substr(first);
}

std::string ClockStamp() {
    SYSTEMTIME now{};
    GetLocalTime(&now);
    char buffer[16]{};
    snprintf(buffer, sizeof(buffer), "%02u:%02u:%02u", now.wHour, now.wMinute, now.wSecond);
    return buffer;
}

std::string DateStamp() {
    SYSTEMTIME now{};
    GetLocalTime(&now);
    char buffer[32]{};
    snprintf(buffer, sizeof(buffer), "%04u-%02u-%02u %02u:%02u:%02u",
        now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
    return buffer;
}

std::wstring ResolveLogPath() {
    // Tests point ASTRA_LOG_DIR at a scratch folder so they never append to the
    // log of a real session.
    wchar_t override[MAX_PATH]{};
    const DWORD overrideLength = GetEnvironmentVariableW(L"ASTRA_LOG_DIR", override, MAX_PATH);
    if (overrideLength > 0 && overrideLength < MAX_PATH) {
        const std::filesystem::path folder(override);
        std::error_code ec;
        std::filesystem::create_directories(folder, ec);
        if (ec) return {};
        return (folder / L"loader.log").wstring();
    }

    PWSTR base = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &base))) return {};
    const auto folder = std::filesystem::path(base) / L"RageLoader" / L"logs";
    CoTaskMemFree(base);
    std::error_code ec;
    std::filesystem::create_directories(folder, ec);
    if (ec) return {};
    return (folder / L"loader.log").wstring();
}

void RotateIfNeeded(const std::wstring& path) {
    WIN32_FILE_ATTRIBUTE_DATA info{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &info)) return;
    const unsigned long long size =
        (static_cast<unsigned long long>(info.nFileSizeHigh) << 32) | info.nFileSizeLow;
    if (size < kMaxFileBytes) return;
    const std::wstring previous = path + L".previous";
    DeleteFileW(previous.c_str());
    MoveFileExW(path.c_str(), previous.c_str(), MOVEFILE_REPLACE_EXISTING);
}

void AppendLineLocked(const logging::Entry& entry, const char* tag) {
    if (!g_file.is_open()) return;
    g_file << '[' << entry.time << "] [" << tag << "] " << entry.text << '\n';
    g_file.flush();
}

void Emit(logging::Level level, const std::string& raw) {
    const std::string text = Trim(raw);
    if (text.empty()) return;

    // Multi-line kernel messages become separate entries so the UI can render
    // them as individual rows with their own timestamp.
    size_t start = 0;
    while (start <= text.size()) {
        const size_t end = text.find('\n', start);
        const std::string line = Trim(text.substr(start, end == std::string::npos ? std::string::npos : end - start));
        if (!line.empty()) {
            logging::Entry entry;
            entry.time = ClockStamp();
            entry.level = level;
            entry.text = line;
            {
                std::lock_guard<std::mutex> lock(g_mutex);
                g_entries.push_back(entry);
                while (g_entries.size() > kMaxEntries) g_entries.pop_front();
                AppendLineLocked(entry, TagFor(level));
            }
            g_revision.fetch_add(1, std::memory_order_relaxed);
            const std::string debug = "Astra [" + entry.time + "] " + line + '\n';
            OutputDebugStringA(debug.c_str());
        }
        if (end == std::string::npos) break;
        start = end + 1;
    }
}

void EmitFormat(logging::Level level, const char* format, va_list args) {
    if (!format) return;
    char stack[1024]{};
    va_list copy;
    va_copy(copy, args);
    const int needed = vsnprintf(stack, sizeof(stack), format, copy);
    va_end(copy);
    if (needed < 0) return;
    if (static_cast<size_t>(needed) < sizeof(stack)) {
        Emit(level, stack);
        return;
    }
    std::string heap(static_cast<size_t>(needed) + 1, '\0');
    vsnprintf(heap.data(), heap.size(), format, args);
    heap.resize(static_cast<size_t>(needed));
    Emit(level, heap);
}
} // namespace

namespace logging {
void Init() {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_ready) return;
    g_path = ResolveLogPath();
    if (g_path.empty()) return;
    RotateIfNeeded(g_path);
    // A previous run may still hold the file; append keeps its history.
    g_file.open(g_path, std::ios::app | std::ios::binary);
    if (!g_file.is_open()) return;
    g_ready = true;
    g_file << "\n===== Session started " << DateStamp() << " =====\n";
    g_file.flush();
}

void Shutdown() {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_file.is_open()) {
        g_file << "===== Session stopped " << DateStamp() << " =====\n\n";
        g_file.flush();
        g_file.close();
    }
    g_ready = false;
}

void Write(Level level, const std::string& text) { Emit(level, text); }

void Trace(const char* format, ...) {
    va_list args;
    va_start(args, format);
    EmitFormat(Level::Trace, format, args);
    va_end(args);
}
void Info(const char* format, ...) {
    va_list args;
    va_start(args, format);
    EmitFormat(Level::Info, format, args);
    va_end(args);
}
void Success(const char* format, ...) {
    va_list args;
    va_start(args, format);
    EmitFormat(Level::Success, format, args);
    va_end(args);
}
void Warning(const char* format, ...) {
    va_list args;
    va_start(args, format);
    EmitFormat(Level::Warning, format, args);
    va_end(args);
}
void Error(const char* format, ...) {
    va_list args;
    va_start(args, format);
    EmitFormat(Level::Error, format, args);
    va_end(args);
}

std::vector<Entry> Entries() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return {g_entries.begin(), g_entries.end()};
}

uint64_t Revision() { return g_revision.load(std::memory_order_relaxed); }

void Clear() {
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_entries.clear();
        Entry entry;
        entry.time = ClockStamp();
        entry.level = Level::Info;
        entry.text = "Log cleared in the interface. The file keeps every line.";
        g_entries.push_back(entry);
        AppendLineLocked(entry, "INFO");
    }
    g_revision.fetch_add(1, std::memory_order_relaxed);
}

const std::wstring& FilePath() { return g_path; }
} // namespace logging

// kdmapper reports through the Log( ... ) macro; vendor/kdmapper/include/utils.hpp
// forwards those lines here instead of discarding them.
namespace astra::log_sink {
void WriteKernelLine(const std::string& line) {
    logging::Write(logging::Level::Trace, "[kdmapper] " + line);
}
} // namespace astra::log_sink