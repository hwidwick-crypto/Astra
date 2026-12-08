#include "inject.h"
#include "log.h"
#include <windows.h>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <thread>

// kdmapper (vendored with the loader) maps the driver from the expand project.
#include <kdmapper.hpp>

// Injection chain from expand-ragemp-v2.
#include "comm.h"
#include "dec_base.h"
#include "driver_sys.h"
#include "hijack.h"
#include "map.h"

namespace inject {
namespace {
constexpr int kMapAttempts = 600;
constexpr int kMapRetryMs = 100;
constexpr int kHijackAttempts = 60;
constexpr int kHijackTimeoutMs = 2000;

Result Fail(const char* headline, const std::string& detail) {
    logging::Error("%s: %s", headline, detail.c_str());
    return {false, headline, detail};
}

Result Succeed(const char* headline, const std::string& detail) {
    logging::Success("%s: %s", headline, detail.c_str());
    return {true, headline, detail};
}

std::string Hex(unsigned long long value) {
    char buffer[32]{};
    snprintf(buffer, sizeof(buffer), "0x%llX", value);
    return buffer;
}

bool ResolveComm() {
    // Comm::Setup only resolves the ntdll export the driver hooks; doing it
    // once keeps the idle probe from re-loading the module every second.
    static const bool resolved = Comm::Setup();
    return resolved;
}

bool QueryStatus(Comm::DRIVER_STATUS& status) {
    if (!ResolveComm()) return false;
    Comm::Process self(GetCurrentProcessId());
    if (!self.Valid()) return false;
    Comm::DRIVER_STATUS local{};
    if (self.Status(&local) != ERROR_SUCCESS) return false;
    status = local;
    return true;
}
} // namespace

bool Elevated() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
    TOKEN_ELEVATION elevation{};
    DWORD returned = 0;
    const bool ok = GetTokenInformation(token, TokenElevation, &elevation,
        sizeof(elevation), &returned) != FALSE;
    CloseHandle(token);
    return ok && elevation.TokenIsElevated != 0;
}

bool DriverReady() {
    Comm::DRIVER_STATUS status{};
    if (!QueryStatus(status)) return false;
    return status.HookInstalled != 0;
}

Result EnsureDriver() {
    Comm::DRIVER_STATUS status{};
    if (QueryStatus(status) && status.HookInstalled) {
        logging::Info("Driver already answers the comm channel (build %lu, patterns %lu).",
            status.BuildNumber, status.PatternsFound);
        if (status.Version != DRIVER_VERSION)
            logging::Warning("Driver version %lu differs from the expected %d; mapping a fresh one.",
                status.Version, DRIVER_VERSION);
        else
            return Succeed("Driver already loaded", "The comm channel responded.");
    }

    if (!Elevated())
        return Fail("Administrator rights required", "Restart the loader as Administrator.");

    if (intel_driver::IsRunning())
        return Fail("Intel driver is already in use",
            "Another mapping is running. Restart Windows and try again.");

    logging::Info("Mapping the expand comm driver through kdmapper.");
    HANDLE iqvw64e = intel_driver::Load();
    if (iqvw64e == INVALID_HANDLE_VALUE) {
        const std::string reason = intel_driver::last_load_error.empty()
            ? std::string("NtLoadDriver failed.")
            : intel_driver::last_load_error;
        return Fail("Driver load failed", reason);
    }

    NTSTATUS entryStatus = 0;
    PBYTE driverImage = driver_sys::get();
    const bool mapped = kdmapper::MapDriver(iqvw64e, driverImage, 0, 0, false, true,
        kdmapper::AllocationMode::AllocatePool, false, nullptr, &entryStatus);
    if (!mapped) {
        logging::Error("kdmapper could not map the comm driver.");
        intel_driver::Unload(iqvw64e);
        return Fail("Driver mapping failed", "kdmapper could not map the expand driver.");
    }
    if (entryStatus != 0) {
        logging::Error("DriverEntry returned %s.", Hex(static_cast<unsigned int>(entryStatus)).c_str());
        intel_driver::Unload(iqvw64e);
        return Fail("DriverEntry failed",
            "DriverEntry returned " + Hex(static_cast<unsigned int>(entryStatus)) +
            ". A leftover driver object may block it; restart Windows.");
    }

    // Loader tables are watched by anticheats; clear our entries while the
    // Intel driver is still able to touch kernel memory.
    if (!intel_driver::ClearMmUnloadedDrivers(iqvw64e))
        logging::Warning("MmUnloadedDrivers cleanup failed.");
    if (!intel_driver::ClearPiDDBCacheTable(iqvw64e))
        logging::Warning("PiDDBCache cleanup failed.");
    if (!intel_driver::ClearKernelHashBucketList(iqvw64e))
        logging::Warning("Kernel hash list cleanup failed.");

    if (!intel_driver::Unload(iqvw64e))
        logging::Warning("Intel driver unload failed, but the comm driver was mapped.");

    // The driver installs its hook asynchronously; give it a few seconds.
    for (int attempt = 0; attempt < 15; ++attempt) {
        if (QueryStatus(status) && status.HookInstalled) {
            logging::Info("Comm channel is up (build %lu, patterns %lu).",
                status.BuildNumber, status.PatternsFound);
            return Succeed("Driver mapped", "The comm channel is ready.");
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1000));
    }

    return Fail("Driver did not start",
        "The driver image was mapped but the comm hook never answered.");
}

Result Inject(std::vector<uint8_t>& image, unsigned long pid) {
    if (image.empty())
        return Fail("Module image unavailable", "Astra-Main.dll was not found next to the loader.");

    if (!ResolveComm())
        return Fail("Comm channel unavailable", "The driver hook could not be resolved.");
    Comm::Process process(pid);
    if (!process.Valid())
        return Fail("Target process is gone", "GTA5.exe closed before the injection.");
    if (!ModulesReady(pid) && !HasGameWindow(pid))
        return Fail("Target is not initialized",
            "The game has neither a module list nor a window yet; the driver cannot be asked for it.");

    logging::Info("Mapping %zu bytes into GTA5.exe (pid %lu).", image.size(), pid);

    PBYTE entry = nullptr;
    PBYTE base = nullptr;
    bool mapped = false;
    for (int attempt = 1; attempt <= kMapAttempts; ++attempt) {
        if (Map::ExtendMap(process, image.data(), entry, base)) {
            mapped = true;
            break;
        }
        if (attempt % 50 == 0) {
            logging::Info("Still mapping the module (attempt %d).", attempt);
            // ExtendMap asks the driver for modules; never do that on a process
            // that lost its loader list (closed or not initialized).
            if (!TargetInitialized(pid))
                return Fail("Target process is gone", "GTA5.exe closed while the module was mapped.");
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(kMapRetryMs));
    }
    if (!mapped)
        return Fail("Module mapping failed", "ExtendMap did not finish; the game may have closed.");

    logging::Success("Module image mapped at %s (entry %s).",
        Hex(reinterpret_cast<unsigned long long>(base)).c_str(),
        Hex(reinterpret_cast<unsigned long long>(entry)).c_str());

    for (int attempt = 1; attempt <= kHijackAttempts; ++attempt) {
        if (!process.Valid())
            return Fail("Target process is gone", "GTA5.exe closed before the module started.");
        if (Hijack::HijackViaHook(process, entry, base, kHijackTimeoutMs)) {
            logging::Success("Module entry point executed.");
            return Succeed("Module injected", "The DLL entry point is running in GTA5.exe.");
        }
        if (attempt % 3 == 0)
            logging::Info("Waiting for a live game thread (attempt %d).", attempt);
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }

    return Fail("Module did not start",
        "The image is in the game but no game thread reached the entry point.");
}

std::vector<uint8_t> LoadModuleImage() {
    std::vector<std::filesystem::path> candidates;
    wchar_t exePath[MAX_PATH]{};
    if (GetModuleFileNameW(nullptr, exePath, MAX_PATH)) {
        const auto exeDir = std::filesystem::path(exePath).parent_path();
        candidates.push_back(exeDir / L"Astra-Main.dll");
#ifdef _DEBUG
        candidates.push_back(exeDir / L".." / L".." / L".." / L"Astra-Main" / L"bin" / L"Debug" / L"Astra-Main.dll");
#else
        candidates.push_back(exeDir / L".." / L".." / L".." / L"Astra-Main" / L"bin" / L"Release" / L"Astra-Main.dll");
#endif
    }
    candidates.push_back(std::filesystem::current_path() / L"Astra-Main.dll");

    for (const auto& candidate : candidates) {
        std::error_code ec;
        if (!std::filesystem::exists(candidate, ec)) continue;
        std::ifstream file(candidate, std::ios::binary);
        if (!file) continue;
        std::vector<uint8_t> image((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        if (image.size() < sizeof(IMAGE_DOS_HEADER)) continue;
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(image.data());
        if (dos->e_magic != IMAGE_DOS_SIGNATURE) {
            logging::Warning("Module candidate %ls is not a PE image.", candidate.wstring().c_str());
            continue;
        }
        logging::Info("Module image: %ls (%zu bytes).", candidate.wstring().c_str(), image.size());
        return image;
    }

    logging::Error("Astra-Main.dll was not found (looked next to the loader and in the build tree).");
    return {};
}

unsigned long FindProcessId(const wchar_t* exeName) {
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return 0;
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    unsigned long pid = 0;
    if (Process32FirstW(snapshot, &entry)) {
        do {
            if (_wcsicmp(entry.szExeFile, exeName) == 0) {
                pid = entry.th32ProcessID;
                break;
            }
        } while (Process32NextW(snapshot, &entry));
    }
    CloseHandle(snapshot);
    return pid;
}

bool ModulesReady(unsigned long pid) {
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    if (snapshot == INVALID_HANDLE_VALUE) return false;
    MODULEENTRY32W entry{sizeof(entry)};
    const bool ok = Module32FirstW(snapshot, &entry) != FALSE;
    CloseHandle(snapshot);
    return ok;
}

bool HasGameWindow(unsigned long pid) {
    struct Search {
        DWORD pid;
        bool found;
    } search{static_cast<DWORD>(pid), false};

    EnumWindows([](HWND hwnd, LPARAM param) -> BOOL {
        auto* state = reinterpret_cast<Search*>(param);
        DWORD owner = 0;
        GetWindowThreadProcessId(hwnd, &owner);
        if (owner != state->pid || !IsWindowVisible(hwnd)) return TRUE;
        RECT rect{};
        if (!GetClientRect(hwnd, &rect)) return TRUE;
        if (rect.right - rect.left < 64 || rect.bottom - rect.top < 64) return TRUE;
        state->found = true;
        return FALSE;
    }, reinterpret_cast<LPARAM>(&search));

    return search.found;
}

bool TargetInitialized(unsigned long pid) {
    if (ModulesReady(pid)) return true;
    // RAGE:MP denies user-mode module enumeration of GTA5.exe (access denied),
    // so fall back to the window: it can only exist after the loader ran.
    return HasGameWindow(pid);
}

bool ModuleBase(unsigned long pid, const wchar_t* moduleName, uint64_t& base) {
    base = 0;
    // Never reach the driver before the target's Ldr exists.
    if (!TargetInitialized(pid)) return false;
    if (!ResolveComm()) return false;
    Comm::Process process(pid);
    if (!process.Valid()) return false;
    PBYTE moduleBase = nullptr;
    DWORD moduleSize = 0;
    if (process.Module(moduleName, &moduleBase, &moduleSize) != ERROR_SUCCESS) return false;
    base = reinterpret_cast<uint64_t>(moduleBase);
    return base != 0;
}
} // namespace inject