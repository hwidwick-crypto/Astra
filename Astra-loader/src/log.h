#pragma once
#include <cstdint>
#include <string>
#include <vector>

// Session log shared by the loader UI and the driver/kernel layer.
// Everything is written to %LOCALAPPDATA%\RageLoader\logs\loader.log and to the
// in-memory ring buffer behind the Logs page, so a failed mapping can be
// diagnosed after the window is closed.
namespace logging {
enum class Level { Trace, Info, Success, Warning, Error };

struct Entry {
    std::string time;   // local HH:MM:SS
    Level level = Level::Info;
    std::string text;
};

// Creates the log directory, rotates a large file and writes a session header.
void Init();
void Shutdown();

void Write(Level level, const std::string& text);
void Trace(const char* format, ...);
void Info(const char* format, ...);
void Success(const char* format, ...);
void Warning(const char* format, ...);
void Error(const char* format, ...);

// Snapshot of the ring buffer, oldest first. Callers cache it by Revision().
std::vector<Entry> Entries();
uint64_t Revision();
void Clear();

// Absolute path of the active log file; empty when logging failed to start.
const std::wstring& FilePath();
}