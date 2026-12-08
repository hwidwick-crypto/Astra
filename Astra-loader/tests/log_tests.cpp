#include "log.h"
#include "log_sink.hpp"
#include <windows.h>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
void Require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }

bool Contains(const std::vector<logging::Entry>& entries, const std::string& text) {
    for (const auto& entry : entries)
        if (entry.text.find(text) != std::string::npos) return true;
    return false;
}

int CountLevel(const std::vector<logging::Entry>& entries, logging::Level level) {
    int count = 0;
    for (const auto& entry : entries)
        if (entry.level == level) ++count;
    return count;
}
} // namespace

int main() {
    try {
        // Keep the test away from the log of a real session.
        wchar_t scratch[MAX_PATH]{};
        const DWORD length = GetTempPathW(MAX_PATH, scratch);
        if (length > 0 && length < MAX_PATH) {
            std::wstring folder(scratch);
            folder += L"astra_log_tests";
            _wputenv_s(L"ASTRA_LOG_DIR", folder.c_str());
        }
        logging::Init();
        Require(!logging::FilePath().empty(), "The log file path is not resolved");
        logging::Clear();
        const std::uint64_t before = logging::Revision();

        logging::Info("driver mapping started for %d", 42);
        logging::Success("device connected");
        logging::Warning("blocklist is enabled");
        logging::Error("GTA5.exe was not found");

        const auto entries = logging::Entries();
        Require(Contains(entries, "driver mapping started for 42"), "A formatted line is missing");
        Require(CountLevel(entries, logging::Level::Info) >= 1, "The info level is not recorded");
        Require(CountLevel(entries, logging::Level::Success) >= 1, "The success level is not recorded");
        Require(CountLevel(entries, logging::Level::Warning) >= 1, "The warning level is not recorded");
        Require(CountLevel(entries, logging::Level::Error) >= 1, "The error level is not recorded");
        Require(logging::Revision() > before, "The revision does not grow with new entries");
        for (const auto& entry : entries)
            Require(entry.time.size() == 8 && entry.time[2] == ':', "An entry has no HH:MM:SS stamp");

        // A multi-line kernel message becomes one entry per line.
        const size_t single = logging::Entries().size();
        logging::Write(logging::Level::Trace, "first line\nsecond line\n");
        const auto split = logging::Entries();
        Require(split.size() == single + 2, "A multi-line message is not split into entries");

        // kdmapper's Log( ... ) macro must reach the same log.
        Log("[-] Can't load " << "iqvw64e" << ' ' << 7 << std::endl);
        const auto bridged = logging::Entries();
        Require(Contains(bridged, "[kdmapper] [-] Can't load iqvw64e 7"),
            "kdmapper diagnostics are not forwarded to the log");

        // A very long formatted line must not be truncated.
        std::string longText(4000, 'x');
        logging::Info("%s", longText.c_str());
        Require(Contains(logging::Entries(), longText), "A long message is truncated");

        // Entries are bounded so a long session cannot grow without limit.
        for (int i = 0; i < 1200; ++i) logging::Info("entry %d", i);
        Require(logging::Entries().size() <= 600, "The log buffer is not bounded");

        // The file keeps the lines, including the kdmapper bridge.
        {
            std::ifstream file(logging::FilePath());
            Require(file.good(), "The log file cannot be reopened");
            std::ostringstream content;
            content << file.rdbuf();
            Require(content.str().find("driver mapping started for 42") != std::string::npos,
                "The log file does not contain the written line");
            Require(content.str().find("[kdmapper]") != std::string::npos,
                "The log file does not contain the kdmapper bridge line");
        }

        logging::Clear();
        Require(logging::Entries().size() == 1, "Clear leaves previous entries behind");
        logging::Shutdown();

        std::cout << "PASS: log levels, formatting, multi-line split, kdmapper bridge, "
                     "buffer bound, file output, clear\n";
        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}