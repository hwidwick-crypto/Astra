#pragma once
#include <cstdint>
#include <string>
#include <vector>

// DLL injection through the kernel driver, ported from expand-ragemp-v2:
//   vendor/expand/mapper/{modmap,bytes} (comm, ExtendMap, Hijack, driver blob)
// The driver from that project is mapped with kdmapper and provides the comm
// channel used to extend a module VAD and write the image into the target.
namespace inject {
struct Result {
    bool ok = false;
    std::string headline;
    std::string detail;
};

bool Elevated();

// True when the driver answers the comm channel and its hook is installed.
bool DriverReady();
// Maps the expand driver into the kernel if it is not answering yet.
Result EnsureDriver();

// Extends a module in the target, writes the DLL image and starts its entry
// point through a user-mode hot export. The buffer is modified in place
// (relocations, imports, headers), so it must stay writable.
Result Inject(std::vector<uint8_t>& image, unsigned long pid);

// Reads Astra-Main.dll next to the loader (or from the build tree).
std::vector<uint8_t> LoadModuleImage();

unsigned long FindProcessId(const wchar_t* exeName);
bool ModuleBase(unsigned long pid, const wchar_t* moduleName, uint64_t& base);

// The driver walks PEB->Ldr without a null check. For a process that is still
// starting (launchers create GTA5.exe suspended) Ldr is NULL, and asking the
// driver for a module would bugcheck the machine. Toolhelp enumerates the same
// list from user mode, so a successful enumeration proves the list is usable.
bool ModulesReady(unsigned long pid);

// True when the process already owns a visible window of a sane size.
bool HasGameWindow(unsigned long pid);

// Safe to hand the target to the driver. RAGE:MP protects GTA5.exe, so
// user-mode module enumeration is denied even to an elevated loader; a visible
// window is then the proof that the process finished initializing.
bool TargetInitialized(unsigned long pid);

inline constexpr wchar_t kTargetProcess[] = L"GTA5.exe";
} // namespace inject