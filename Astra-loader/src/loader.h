#pragma once
#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>

// Runs the initialization sequence off the UI thread: map the comm driver,
// wait for GTA5.exe, inject Astra-Main.dll through the driver. The UI polls
// Snapshot() each frame.
namespace loader {
enum class Stage { Idle, Preparing, Mapping, WaitingForGame, Injecting, Ready, Failed, Cancelled };

struct Status {
    Stage stage = Stage::Idle;
    bool busy = false;
    bool driverLoaded = false;
    bool gameDetected = false;
    unsigned long gamePid = 0;
    unsigned long long gameBase = 0;
    int elapsedMs = 0;
    std::string headline;
    std::string detail;
};

class Session {
public:
    Session() = default;
    ~Session();
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    // Starts a new attempt. Does nothing while an attempt is already running.
    void Start();
    // Stops the wait loop (mapping calls cannot be interrupted).
    void Cancel();
    // Copies the current status and refreshes driver/game flags while idle.
    Status Snapshot();

    static constexpr int kPollIntervalMs = 300;
    static constexpr int kWaitTimeoutMs = 10 * 60 * 1000;

private:
    void Run();

    mutable std::mutex mutex_;
    Status status_;
    std::thread worker_;
    std::atomic_bool cancel_{false};
    std::atomic_bool running_{false};
    std::chrono::steady_clock::time_point lastProbe_{};
};
} // namespace loader