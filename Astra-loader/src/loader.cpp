#include "loader.h"
#include "inject.h"
#include "log.h"
#include <windows.h>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

namespace loader {
namespace {
std::string FormatElapsed(int elapsedMs) {
    const int seconds = elapsedMs / 1000;
    char buffer[32]{};
    snprintf(buffer, sizeof(buffer), "%d:%02d", seconds / 60, seconds % 60);
    return buffer;
}

std::string FormatPid(unsigned long pid) {
    char buffer[32]{};
    snprintf(buffer, sizeof(buffer), "%lu", pid);
    return buffer;
}
} // namespace

Session::~Session() {
    cancel_ = true;
    if (worker_.joinable()) worker_.join();
}

void Session::Start() {
    if (running_.exchange(true)) return;
    cancel_ = false;
    if (worker_.joinable()) worker_.join();
    {
        std::lock_guard<std::mutex> lock(mutex_);
        status_ = Status{};
    }
    worker_ = std::thread(&Session::Run, this);
}

void Session::Cancel() {
    if (!running_.load()) return;
    cancel_ = true;
    logging::Warning("Initialization cancellation requested.");
}

void Session::Run() {
    struct RunningGuard {
        std::atomic_bool& flag;
        ~RunningGuard() { flag = false; }
    } guard{running_};

    Status state;
    auto publish = [&] {
        std::lock_guard<std::mutex> lock(mutex_);
        status_ = state;
    };
    auto finish = [&](Stage stage, std::string headline, std::string detail) {
        state.busy = false;
        state.stage = stage;
        state.headline = std::move(headline);
        state.detail = std::move(detail);
        publish();
    };

    state.busy = true;
    state.stage = Stage::Preparing;
    state.headline = "Preparing";
    state.detail = "Checking privileges and the module image";
    publish();
    logging::Info("Initialization started.");

    // The module is read before anything else so a missing DLL is reported
    // immediately and shows up in the log even without elevation.
    std::vector<uint8_t> image = inject::LoadModuleImage();

    if (!inject::Elevated()) {
        logging::Error("The loader is not elevated; kernel mapping is impossible.");
        finish(Stage::Failed, "Administrator rights required",
            "Close the loader and start it as Administrator.");
        return;
    }
    logging::Info("Loader runs elevated.");

    if (cancel_) {
        finish(Stage::Cancelled, "Cancelled", "Initialization was cancelled.");
        return;
    }

    if (image.empty()) {
        finish(Stage::Failed, "Astra-Main.dll not found",
            "Place Astra-Main.dll next to the loader and initialize again.");
        return;
    }

    // Step 1: comm driver from expand-ragemp-v2.
    state.stage = Stage::Mapping;
    state.headline = "Mapping driver";
    state.detail = "Mapping the comm driver into the kernel";
    publish();
    const inject::Result driver = inject::EnsureDriver();
    state.driverLoaded = driver.ok && inject::DriverReady();
    if (!driver.ok) {
        finish(Stage::Failed, driver.headline, driver.detail);
        return;
    }

    if (cancel_) {
        finish(Stage::Cancelled, "Cancelled", "Initialization was cancelled.");
        return;
    }

    // Step 2: wait for GTA5.exe.
    state.stage = Stage::WaitingForGame;
    state.headline = "Waiting for GTA5.exe";
    state.detail = "Elapsed 0:00 - start GTA V or RAGE:MP";
    publish();
    logging::Info("Waiting for %ls (timeout %d min, poll %d ms).",
        inject::kTargetProcess, kWaitTimeoutMs / 60000, kPollIntervalMs);

    const auto waitStart = std::chrono::steady_clock::now();
    int lastReportedSecond = -10;
    bool detected = false;
    while (!cancel_) {
        const unsigned long pid = inject::FindProcessId(inject::kTargetProcess);
        if (pid) {
            state.gamePid = pid;
            state.gameDetected = true;
            detected = true;
            break;
        }

        const int elapsed = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - waitStart).count());
        state.elapsedMs = elapsed;
        state.detail = "Elapsed " + FormatElapsed(elapsed) + " - start GTA V or RAGE:MP";
        publish();

        if (elapsed / 1000 >= lastReportedSecond + 15) {
            lastReportedSecond = elapsed / 1000;
            logging::Info("Still waiting for GTA5.exe (%s elapsed).", FormatElapsed(elapsed).c_str());
        }

        if (elapsed >= kWaitTimeoutMs) {
            logging::Error("GTA5.exe did not start within %d minutes.", kWaitTimeoutMs / 60000);
            finish(Stage::Failed, "GTA5.exe was not found",
                "Start GTA V or RAGE:MP, then press Initialize again.");
            return;
        }

        for (int slept = 0; slept < kPollIntervalMs && !cancel_; slept += 50)
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }

    if (cancel_ || !detected) {
        if (!detected) logging::Info("Waiting for GTA5.exe stopped.");
        finish(Stage::Cancelled, "Cancelled", "Initialization was cancelled.");
        return;
    }

    logging::Success("GTA5.exe detected (pid %lu).", state.gamePid);

    // The driver walks PEB->Ldr with no null check, and launchers start the game
    // suspended: at that moment Ldr is NULL and a module request bugchecks the
    // machine (0x1E, read at 0x10). Wait until the process is really up.
    // RAGE:MP denies user-mode module enumeration, so a window counts as proof.
    state.headline = "GTA5.exe is starting";
    state.detail = "Waiting for the game to initialize";
    publish();
    bool initialized = false;
    int nextReport = 10;
    const auto readyStart = std::chrono::steady_clock::now();
    while (!cancel_) {
        if (inject::TargetInitialized(state.gamePid)) {
            initialized = true;
            break;
        }
        const int waited = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - readyStart).count());
        if (waited >= 180000) break;
        state.detail = "Waiting for the game to initialize (" + FormatElapsed(waited) + ")";
        publish();
        if (waited / 1000 >= nextReport) {
            nextReport += 10;
            logging::Info("GTA5.exe is not initialized yet (%s).", FormatElapsed(waited).c_str());
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }

    if (cancel_) {
        finish(Stage::Cancelled, "Cancelled", "Initialization was cancelled.");
        return;
    }
    if (!initialized) {
        finish(Stage::Failed, "GTA5.exe did not initialize",
            "The process is running but neither its module list nor its window appeared. Restart the game.");
        return;
    }
    logging::Info("GTA5.exe is initialized; driver requests are safe now.");

    // The engine is not usable until it has a window; injecting into the
    // launcher phase leaves a half-initialized process behind.
    state.headline = "Waiting for the game window";
    state.detail = "The game is loading its graphics";
    publish();
    const auto windowStart = std::chrono::steady_clock::now();
    bool windowReady = false;
    while (!cancel_) {
        if (inject::HasGameWindow(state.gamePid)) {
            windowReady = true;
            break;
        }
        const int waited = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - windowStart).count());
        if (waited >= 120000) break;
        state.detail = "Waiting for the game window (" + FormatElapsed(waited) + ")";
        publish();
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }
    if (cancel_) {
        finish(Stage::Cancelled, "Cancelled", "Initialization was cancelled.");
        return;
    }
    if (windowReady) {
        logging::Info("Game window found; letting the scene settle.");
        std::this_thread::sleep_for(std::chrono::milliseconds(2500));
    } else {
        logging::Warning("No game window after 120 s; injecting anyway.");
    }

    uint64_t base = 0;
    if (inject::ModuleBase(state.gamePid, L"GTA5.exe", base)) {
        state.gameBase = base;
        logging::Info("GTA5.exe image base: 0x%llX.", static_cast<unsigned long long>(base));
    } else {
        logging::Warning("GTA5.exe base address is unavailable through the driver.");
    }

    if (cancel_) {
        finish(Stage::Cancelled, "Cancelled", "Initialization was cancelled.");
        return;
    }

    // Step 3: map Astra-Main.dll into the game and start it.
    state.stage = Stage::Injecting;
    state.headline = "Injecting module";
    state.detail = "Mapping Astra-Main.dll into GTA5.exe";
    publish();
    const inject::Result injection = inject::Inject(image, state.gamePid);
    // The mapped copy is in the game; wipe the local buffer.
    if (!image.empty()) SecureZeroMemory(image.data(), image.size());
    if (!injection.ok) {
        finish(Stage::Failed, injection.headline, injection.detail);
        return;
    }

    std::string detail = "GTA5.exe pid " + FormatPid(state.gamePid);
    if (state.gameBase) {
        char address[32]{};
        snprintf(address, sizeof(address), "0x%llX", static_cast<unsigned long long>(state.gameBase));
        detail += std::string(" - base ") + address;
    }
    finish(Stage::Ready, "Module injected", detail);
    logging::Success("Initialization finished: %s.", detail.c_str());
}

Status Session::Snapshot() {
    if (!running_.load()) {
        const auto now = std::chrono::steady_clock::now();
        if (now - lastProbe_ >= std::chrono::seconds(1)) {
            lastProbe_ = now;
            // Cheap idle probe: keeps the Driver/Target rows honest even before
            // the user presses Initialize.
            const bool driver = inject::DriverReady();
            const unsigned long pid = inject::FindProcessId(inject::kTargetProcess);
            std::lock_guard<std::mutex> lock(mutex_);
            status_.driverLoaded = driver;
            status_.gameDetected = pid != 0;
            status_.gamePid = pid;
            if (status_.stage == Stage::Idle) {
                status_.headline = "Ready to initialize";
                status_.detail = driver
                    ? "Driver loaded - press Initialize to inject"
                    : "Driver and target are checked on Initialize";
            } else if (status_.stage == Stage::Ready && pid == 0) {
                status_.stage = Stage::Idle;
                status_.gameDetected = false;
                status_.gamePid = 0;
                status_.gameBase = 0;
                status_.elapsedMs = 0;
                status_.headline = "Waiting for GTA5.exe";
                status_.detail = "The driver is active - start GTA V or RAGE:MP";
            }
        }
    }
    std::lock_guard<std::mutex> lock(mutex_);
    return status_;
}
} // namespace loader