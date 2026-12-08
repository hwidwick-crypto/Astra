#include "overlay.h"
#include "log.h"
#include <windows.h>
#include <psapi.h>
#define DIRECTINPUT_VERSION 0x0800
#include <dinput.h>
#include <d3d11.h>
#include <dxgi.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>
#include <string>
#include "imgui.h"
#include "imgui_impl_dx11.h"
#include "imgui_impl_win32.h"

using Microsoft::WRL::ComPtr;

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);

namespace overlay {
namespace {
using PresentFn = HRESULT(WINAPI*)(IDXGISwapChain*, UINT, UINT);

PresentFn g_present = nullptr;
constexpr int kMaxVtables = 8;
void** g_patchedVtables[kMaxVtables] = {};
int g_patchedCount = 0;
HWND g_window = nullptr;
WNDPROC g_originalWndProc = nullptr;
ComPtr<ID3D11Device> g_device;
ComPtr<ID3D11DeviceContext> g_context;
ComPtr<ID3D11RenderTargetView> g_renderTarget;
UINT g_width = 0;
UINT g_height = 0;
bool g_ready = false;
bool g_menuOpen = false;   // the game stays fully playable until Insert is pressed
bool g_insertDown = false;
bool g_noRender = false;
unsigned long long g_frames = 0;
unsigned g_keyMessages = 0;   // keyboard messages the window received at all

bool FlagExists(const wchar_t* name) {
    wchar_t base[MAX_PATH]{};
    if (GetEnvironmentVariableW(L"LOCALAPPDATA", base, MAX_PATH) == 0) return false;
    const std::wstring path = std::wstring(base) + L"\\RageLoader\\" + name;
    return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}
float g_animAccent[4] = {0.64f, 0.60f, 0.89f, 1.f};

// --- Input ---------------------------------------------------------------
// GTA5 registers raw input and polls the keyboard, so classic window messages
// are not enough: mouse deltas, buttons and the wheel are taken from WM_INPUT,
// and the keyboard is blocked at the import level while the menu is open.
struct PendingInput {
    long dx = 0;
    long dy = 0;
    int wheel = 0;
    int left = -1;    // -1 no event, 0 release, 1 press
    int right = -1;
    int middle = -1;
};

std::mutex g_inputMutex;
PendingInput g_pending;
float g_cursorX = 0.f;
float g_cursorY = 0.f;
bool g_buttonState[3] = {false, false, false};

bool ReadRawMouse(LPARAM lparam, PendingInput& out) {
    UINT size = 0;
    if (GetRawInputData(reinterpret_cast<HRAWINPUT>(lparam), RID_INPUT, nullptr, &size, sizeof(RAWINPUTHEADER)) != 0)
        return false;
    if (size == 0 || size > 1024) return false;

    alignas(8) BYTE buffer[1024];
    if (GetRawInputData(reinterpret_cast<HRAWINPUT>(lparam), RID_INPUT, buffer, &size, sizeof(RAWINPUTHEADER)) != size)
        return false;

    const auto* raw = reinterpret_cast<const RAWINPUT*>(buffer);
    if (raw->header.dwType != RIM_TYPEMOUSE) return false;

    const RAWMOUSE& mouse = raw->data.mouse;
    if (!(mouse.usFlags & MOUSE_MOVE_ABSOLUTE)) {
        out.dx += mouse.lLastX;
        out.dy += mouse.lLastY;
    }

    const USHORT flags = mouse.usButtonFlags;
    if (flags & RI_MOUSE_LEFT_BUTTON_DOWN) out.left = 1;
    if (flags & RI_MOUSE_LEFT_BUTTON_UP) out.left = 0;
    if (flags & RI_MOUSE_RIGHT_BUTTON_DOWN) out.right = 1;
    if (flags & RI_MOUSE_RIGHT_BUTTON_UP) out.right = 0;
    if (flags & RI_MOUSE_MIDDLE_BUTTON_DOWN) out.middle = 1;
    if (flags & RI_MOUSE_MIDDLE_BUTTON_UP) out.middle = 0;
    if (flags & RI_MOUSE_WHEEL) out.wheel += static_cast<short>(mouse.usButtonData);
    return true;
}

void MergePending(PendingInput extra) {
    std::lock_guard<std::mutex> lock(g_inputMutex);
    g_pending.dx += extra.dx;
    g_pending.dy += extra.dy;
    g_pending.wheel += extra.wheel;
    if (extra.left >= 0) g_pending.left = extra.left;
    if (extra.right >= 0) g_pending.right = extra.right;
    if (extra.middle >= 0) g_pending.middle = extra.middle;
}

void CenterCursor() {
    g_cursorX = g_width * 0.5f;
    g_cursorY = g_height * 0.5f;
    std::lock_guard<std::mutex> lock(g_inputMutex);
    g_pending = PendingInput{};
}

// Insert toggles the menu. Runs from a window timer (see WndProc) so it works
// even when the game does not present frames.
void PollInsert() {
    const bool down = (GetAsyncKeyState(VK_INSERT) & 0x8000) != 0;
    if (down == g_insertDown) return;
    g_insertDown = down;
    if (!down) return;

    g_menuOpen = !g_menuOpen;
    if (g_menuOpen) {
        ClipCursor(nullptr);
        ReleaseCapture();
        CenterCursor();
    }
    module_log::Line("Insert: menu %s", g_menuOpen ? "open" : "closed");
}

// Keyboard polling: GTA5 calls GetAsyncKeyState/GetKeyState directly, which is
// a global state - that is why WASD moved the character even with the menu up
// and the game minimized. The imports are redirected while the menu is open.
using GetAsyncKeyStateFn = SHORT(WINAPI*)(int);
using GetKeyStateFn = SHORT(WINAPI*)(int);
using GetKeyboardStateFn = BOOL(WINAPI*)(PBYTE);

GetAsyncKeyStateFn g_realGetAsyncKeyState = nullptr;
GetKeyStateFn g_realGetKeyState = nullptr;
GetKeyboardStateFn g_realGetKeyboardState = nullptr;

SHORT WINAPI HookedGetAsyncKeyState(int vk) {
    if (g_menuOpen) return 0;
    return g_realGetAsyncKeyState ? g_realGetAsyncKeyState(vk) : 0;
}

SHORT WINAPI HookedGetKeyState(int vk) {
    if (g_menuOpen) return 0;
    return g_realGetKeyState ? g_realGetKeyState(vk) : 0;
}

BOOL WINAPI HookedGetKeyboardState(PBYTE state) {
    if (g_menuOpen) {
        if (state) ZeroMemory(state, 256);
        return TRUE;
    }
    return g_realGetKeyboardState ? g_realGetKeyboardState(state) : FALSE;
}

void PatchImport(HMODULE module, const char* dllName, const char* funcName, void* replacement, void** original) {
    auto* base = reinterpret_cast<BYTE*>(module);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return;
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return;

    const auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress) return;

    auto* descriptor = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress);
    for (; descriptor->Name; ++descriptor) {
        const char* moduleName = reinterpret_cast<const char*>(base + descriptor->Name);
        if (_stricmp(moduleName, dllName) != 0) continue;
        if (!descriptor->OriginalFirstThunk || !descriptor->FirstThunk) continue;

        auto* thunk = reinterpret_cast<IMAGE_THUNK_DATA*>(base + descriptor->OriginalFirstThunk);
        auto* iat = reinterpret_cast<IMAGE_THUNK_DATA*>(base + descriptor->FirstThunk);
        for (; thunk->u1.AddressOfData; ++thunk, ++iat) {
            if (IMAGE_SNAP_BY_ORDINAL(thunk->u1.Ordinal)) continue;
            const auto* import = reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + thunk->u1.AddressOfData);
            if (strcmp(reinterpret_cast<const char*>(import->Name), funcName) != 0) continue;

            if (original && !*original)
                *original = reinterpret_cast<void*>(iat->u1.Function);

            DWORD oldProtect = 0;
            if (VirtualProtect(&iat->u1.Function, sizeof(void*), PAGE_READWRITE, &oldProtect)) {
                iat->u1.Function = reinterpret_cast<ULONG_PTR>(replacement);
                VirtualProtect(&iat->u1.Function, sizeof(void*), oldProtect, &oldProtect);
            }
        }
    }
}

void PatchKeyboardPolling() {
    HMODULE modules[512]{};
    DWORD needed = 0;
    if (!EnumProcessModules(GetCurrentProcess(), modules, sizeof(modules), &needed)) {
        module_log::Line("input: EnumProcessModules failed (%lu)", GetLastError());
        return;
    }

    const int count = static_cast<int>(needed / sizeof(HMODULE));
    for (int i = 0; i < count; ++i) {
        PatchImport(modules[i], "USER32.dll", "GetAsyncKeyState",
            reinterpret_cast<void*>(&HookedGetAsyncKeyState),
            reinterpret_cast<void**>(&g_realGetAsyncKeyState));
        PatchImport(modules[i], "USER32.dll", "GetKeyState",
            reinterpret_cast<void*>(&HookedGetKeyState),
            reinterpret_cast<void**>(&g_realGetKeyState));
        PatchImport(modules[i], "USER32.dll", "GetKeyboardState",
            reinterpret_cast<void*>(&HookedGetKeyboardState),
            reinterpret_cast<void**>(&g_realGetKeyboardState));
    }
    module_log::Line("input: keyboard polling patched in %d modules", count);
}

// GTA5 reads the keyboard through DirectInput8, which ignores both window
// messages and the user32 polling state - that is why WASD kept working with
// the menu open. The device vtable is the same for every object created from
// dinput8.dll, so patching slot 9 (GetDeviceState) covers the game's devices.
using GetDeviceStateFn = HRESULT(WINAPI*)(IDirectInputDevice8W*, DWORD, LPVOID);
GetDeviceStateFn g_realGetDeviceState = nullptr;

HRESULT WINAPI HookedGetDeviceState(IDirectInputDevice8W* device, DWORD cbData, LPVOID data) {
    if (g_menuOpen) {
        if (data && cbData) ZeroMemory(data, cbData);
        return DI_OK;
    }
    return g_realGetDeviceState ? g_realGetDeviceState(device, cbData, data) : DIERR_NOTACQUIRED;
}

void PatchDirectInput() {
    HMODULE dinput = LoadLibraryW(L"dinput8.dll");
    if (!dinput) {
        module_log::Line("input: dinput8.dll not available (%lu)", GetLastError());
        return;
    }

    using DirectInput8CreateFn = HRESULT(WINAPI*)(HINSTANCE, DWORD, REFIID, LPVOID*, LPUNKNOWN);
    auto create = reinterpret_cast<DirectInput8CreateFn>(GetProcAddress(dinput, "DirectInput8Create"));
    if (!create) {
        module_log::Line("input: DirectInput8Create not found");
        return;
    }

    IDirectInput8W* di8 = nullptr;
    if (FAILED(create(GetModuleHandleW(nullptr), DIRECTINPUT_VERSION, IID_IDirectInput8W,
            reinterpret_cast<LPVOID*>(&di8), nullptr)) || !di8) {
        module_log::Line("input: DirectInput8Create failed");
        return;
    }

    IDirectInputDevice8W* keyboard = nullptr;
    if (SUCCEEDED(di8->CreateDevice(GUID_SysKeyboard, &keyboard, nullptr)) && keyboard) {
        void** vtable = *reinterpret_cast<void***>(keyboard);
        if (!g_realGetDeviceState)
            g_realGetDeviceState = reinterpret_cast<GetDeviceStateFn>(vtable[9]);

        DWORD oldProtect = 0;
        if (VirtualProtect(&vtable[9], sizeof(void*), PAGE_READWRITE, &oldProtect)) {
            vtable[9] = reinterpret_cast<void*>(&HookedGetDeviceState);
            VirtualProtect(&vtable[9], sizeof(void*), oldProtect, &oldProtect);
            module_log::Line("input: DirectInput8 GetDeviceState hooked");
        } else {
            module_log::Line("input: DirectInput8 VirtualProtect failed (%lu)", GetLastError());
        }
        keyboard->Release();
    }
    di8->Release();
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    // Insert is polled from the window's own message thread (throttled), not
    // from Present: the toggle must work even when the game stopped presenting
    // frames (minimized, loading, alt-tab). A timer would fire on the thread
    // that created it - the render thread - which does not pump messages.
    static DWORD lastPoll = 0;
    const DWORD now = GetTickCount();
    if (now - lastPoll >= 30) {
        lastPoll = now;
        PollInsert();
    }

    if (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) ++g_keyMessages;

    // Focus transitions are logged: they explain the "game feels minimized"
    // reports (GTA5 muffles voice chat when it believes it lost focus).
    if (msg == WM_ACTIVATEAPP || msg == WM_ACTIVATE || msg == WM_SETFOCUS || msg == WM_KILLFOCUS)
        module_log::Line("focus: msg 0x%X wparam %llu", msg, static_cast<unsigned long long>(wparam));

    // Menu closed: the game owns both the mouse and the keyboard.
    if (!g_menuOpen || !ImGui::GetCurrentContext())
        return CallWindowProcW(g_originalWndProc, hwnd, msg, wparam, lparam);

    if (msg == WM_INPUT) {
        PendingInput pending;
        if (ReadRawMouse(lparam, pending)) MergePending(pending);
        return TRUE; // the game never sees the mouse while the menu is up
    }

    ImGui_ImplWin32_WndProcHandler(hwnd, msg, wparam, lparam);

    PendingInput key{};
    switch (msg) {
    case WM_MOUSEMOVE: {
        // Position comes from raw deltas; legacy moves are not used.
        return TRUE;
    }
    case WM_LBUTTONDOWN: key.left = 1; MergePending(key); return TRUE;
    case WM_LBUTTONUP: key.left = 0; MergePending(key); return TRUE;
    case WM_RBUTTONDOWN: key.right = 1; MergePending(key); return TRUE;
    case WM_RBUTTONUP: key.right = 0; MergePending(key); return TRUE;
    case WM_MBUTTONDOWN: key.middle = 1; MergePending(key); return TRUE;
    case WM_MBUTTONUP: key.middle = 0; MergePending(key); return TRUE;
    case WM_MOUSEWHEEL: {
        PendingInput wheel;
        wheel.wheel = GET_WHEEL_DELTA_WPARAM(wparam);
        MergePending(wheel);
        return TRUE;
    }
    case WM_KEYDOWN: case WM_KEYUP: case WM_SYSKEYDOWN: case WM_SYSKEYUP:
    case WM_CHAR: case WM_SYSCHAR: case WM_SETCURSOR:
        return TRUE;
    default:
        break;
    }
    return CallWindowProcW(g_originalWndProc, hwnd, msg, wparam, lparam);
}

void ApplyStyle() {
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 8.f;
    style.FrameRounding = 5.f;
    style.GrabRounding = 4.f;
    style.WindowBorderSize = 1.f;
    style.FramePadding = {12.f, 8.f};
    style.ItemSpacing = {10.f, 10.f};
    ImVec4* colors = style.Colors;
    colors[ImGuiCol_WindowBg] = {0.098f, 0.098f, 0.098f, 0.98f};
    colors[ImGuiCol_Border] = {0.21f, 0.21f, 0.21f, 1.f};
    colors[ImGuiCol_TitleBg] = {0.12f, 0.12f, 0.12f, 1.f};
    colors[ImGuiCol_TitleBgActive] = {0.14f, 0.14f, 0.14f, 1.f};
    colors[ImGuiCol_Button] = {0.15f, 0.15f, 0.15f, 1.f};
    colors[ImGuiCol_ButtonHovered] = {0.24f, 0.22f, 0.32f, 1.f};
    colors[ImGuiCol_ButtonActive] = {0.28f, 0.25f, 0.40f, 1.f};
    colors[ImGuiCol_CheckMark] = {g_animAccent[0], g_animAccent[1], g_animAccent[2], 1.f};
    colors[ImGuiCol_SliderGrab] = {g_animAccent[0], g_animAccent[1], g_animAccent[2], 1.f};
    colors[ImGuiCol_SliderGrabActive] = {g_animAccent[0], g_animAccent[1], g_animAccent[2], 1.f};
    colors[ImGuiCol_Header] = {0.18f, 0.18f, 0.18f, 1.f};
    colors[ImGuiCol_HeaderHovered] = {0.24f, 0.22f, 0.32f, 1.f};
}

void DrawMenu() {
    const ImGuiIO& io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(80.f, 80.f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(420.f, 300.f), ImGuiCond_FirstUseEver);
    ImGui::Begin("Astra", &g_menuOpen);
    ImGui::TextUnformatted("Injected module");
    ImGui::Separator();
    ImGui::Text("%.1f FPS  (%.2f ms)", io.Framerate, io.Framerate > 0.f ? 1000.f / io.Framerate : 0.f);
    ImGui::Spacing();

    static bool a = true;
    static bool b = false;
    static float value = 0.5f;
    ImGui::Checkbox("Sample feature A", &a);
    ImGui::Checkbox("Sample feature B", &b);
    ImGui::SliderFloat("Sample value", &value, 0.f, 1.f);

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::TextDisabled("Insert - toggle menu");
    ImGui::End();
}

void CreateRenderTarget(IDXGISwapChain* swapchain) {
    ComPtr<ID3D11Texture2D> backBuffer;
    if (FAILED(swapchain->GetBuffer(0, IID_PPV_ARGS(&backBuffer)))) return;
    if (FAILED(g_device->CreateRenderTargetView(backBuffer.Get(), nullptr, g_renderTarget.ReleaseAndGetAddressOf())))
        module_log::Line("render target creation failed");
}

HRESULT WINAPI HookedPresent(IDXGISwapChain* swapchain, UINT syncInterval, UINT flags) {
    // Diagnostic stage: the hook is installed but nothing is drawn.
    if (g_noRender) {
        ++g_frames;
        if (g_frames <= 3 || g_frames % 600 == 0)
            module_log::Line("norender frame %llu", g_frames);
        return g_present(swapchain, syncInterval, flags);
    }

    if (!g_ready) {
        if (FAILED(swapchain->GetDevice(IID_PPV_ARGS(&g_device))))
            return g_present(swapchain, syncInterval, flags);
        g_device->GetImmediateContext(&g_context);

        DXGI_SWAP_CHAIN_DESC desc{};
        swapchain->GetDesc(&desc);
        g_window = desc.OutputWindow;

        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        ApplyStyle();
        ImGui_ImplWin32_Init(g_window);
        ImGui_ImplDX11_Init(g_device.Get(), g_context.Get());
        g_originalWndProc = reinterpret_cast<WNDPROC>(
            SetWindowLongPtrW(g_window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&WndProc)));
        PatchKeyboardPolling();
        PatchDirectInput();
        g_width = desc.BufferDesc.Width;
        g_height = desc.BufferDesc.Height;
        CenterCursor();
        // The probe window and the device may have disturbed activation; hand
        // the foreground back so the game keeps rendering audio and input.
        SetForegroundWindow(g_window);
        SetActiveWindow(g_window);
        CreateRenderTarget(swapchain);
        g_ready = true;
        module_log::Line("overlay ready: hwnd %p, %ux%u", g_window, g_width, g_height);
    }

    DXGI_SWAP_CHAIN_DESC desc{};
    swapchain->GetDesc(&desc);
    if (desc.BufferDesc.Width != g_width || desc.BufferDesc.Height != g_height) {
        g_width = desc.BufferDesc.Width;
        g_height = desc.BufferDesc.Height;
        g_renderTarget.Reset();
        CreateRenderTarget(swapchain);
        module_log::Line("swapchain resized to %ux%u", g_width, g_height);
    }

    PollInsert();
    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();

    if (g_menuOpen) {
        ImGuiIO& io = ImGui::GetIO();
        io.MouseDrawCursor = true;

        // Raw deltas drive a virtual cursor: the game hides and clips the system
        // one, so GetCursorPos stays in the middle of the screen.
        PendingInput pending;
        {
            std::lock_guard<std::mutex> lock(g_inputMutex);
            pending = g_pending;
            g_pending = PendingInput{};
        }

        const float maxX = static_cast<float>(g_width > 0 ? g_width - 1 : 0);
        const float maxY = static_cast<float>(g_height > 0 ? g_height - 1 : 0);
        g_cursorX = std::clamp(g_cursorX + static_cast<float>(pending.dx), 0.f, maxX);
        g_cursorY = std::clamp(g_cursorY + static_cast<float>(pending.dy), 0.f, maxY);
        io.AddMousePosEvent(g_cursorX, g_cursorY);

        const int events[3] = {pending.left, pending.right, pending.middle};
        for (int button = 0; button < 3; ++button) {
            if (events[button] < 0) continue;
            g_buttonState[button] = events[button] != 0;
            io.AddMouseButtonEvent(button, g_buttonState[button]);
        }
        if (pending.wheel)
            io.AddMouseWheelEvent(0.f, static_cast<float>(pending.wheel) / WHEEL_DELTA);

        ClipCursor(nullptr);
    } else {
        ImGui::GetIO().MouseDrawCursor = false;
    }

    ImGui::NewFrame();
    const bool trace = g_frames < 2;
    if (g_menuOpen) DrawMenu();
    ImGui::Render();
    if (trace) module_log::Line("trace: ImGui::Render done");

    if (g_renderTarget) {
        ID3D11RenderTargetView* target = g_renderTarget.Get();
        g_context->OMSetRenderTargets(1, &target, nullptr);
        if (trace) module_log::Line("trace: RenderDrawData");
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    }
    if (trace) module_log::Line("trace: first frame drawn");

    ++g_frames;
    if (g_frames <= 3 || g_frames % 300 == 0) {
        module_log::Line("frame %llu: draw lists %d, menu %s, focused %d, iconic %d, keys %u",
            g_frames, ImGui::GetDrawData()->CmdListsCount, g_menuOpen ? "open" : "closed",
            GetForegroundWindow() == g_window ? 1 : 0, IsIconic(g_window) ? 1 : 0, g_keyMessages);
    }

    const HRESULT present = g_present(swapchain, syncInterval, flags);
    if (FAILED(present) && (g_frames <= 3 || g_frames % 300 == 0))
        module_log::Line("Present returned 0x%08X", static_cast<unsigned int>(present));
    return present;
}

void PatchVtable(void* object, const char* tag) {
    if (!object) return;

    // IDXGISwapChain::Present is slot 8. Every interface version (SwapChain,
    // SwapChain1..4) has its own vtable, so each one the game may use is
    // patched, and a vtable is never patched twice.
    void** vtable = *reinterpret_cast<void***>(object);
    for (void** patched : g_patchedVtables)
        if (patched == vtable) return;

    if (!g_present) g_present = reinterpret_cast<PresentFn>(vtable[8]);

    DWORD oldProtect = 0;
    if (!VirtualProtect(&vtable[8], sizeof(void*), PAGE_READWRITE, &oldProtect)) {
        module_log::Line("%s: VirtualProtect failed (%lu)", tag, GetLastError());
        return;
    }
    vtable[8] = reinterpret_cast<void*>(&HookedPresent);
    VirtualProtect(&vtable[8], sizeof(void*), oldProtect, &oldProtect);

    if (g_patchedCount < kMaxVtables)
        g_patchedVtables[g_patchedCount++] = vtable;
    module_log::Line("%s: vtable %p patched", tag, vtable);
}

bool InstallHook() {
    module_log::Line("creating probe window and device");
    WNDCLASSEXW wc{sizeof(WNDCLASSEXW)};
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"AstraMainProbe";
    RegisterClassExW(&wc);

    // Never activatable: a hidden probe window must not pull focus away from
    // the game, otherwise GTA5 pauses and mutes its audio.
    HWND hwnd = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, wc.lpszClassName, L"AstraMainProbe",
        WS_POPUP, 0, 0, 64, 64, nullptr, nullptr, wc.hInstance, nullptr);
    if (!hwnd) {
        module_log::Line("probe window failed (%lu)", GetLastError());
        UnregisterClassW(wc.lpszClassName, wc.hInstance);
        return false;
    }

    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 1;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hwnd;
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    D3D_FEATURE_LEVEL level{};
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGISwapChain> swapchain;
    HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0,
        nullptr, 0, D3D11_SDK_VERSION, &sd, &swapchain, &device, &level, &context);
    if (FAILED(hr)) {
        // Software rasterizer as a fallback, the only thing needed is the vtable.
        hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0,
            nullptr, 0, D3D11_SDK_VERSION, &sd, &swapchain, &device, &level, &context);
    }
    if (FAILED(hr) || !swapchain) {
        module_log::Line("probe device failed (0x%08X)", static_cast<unsigned int>(hr));
        DestroyWindow(hwnd);
        UnregisterClassW(wc.lpszClassName, wc.hInstance);
        return false;
    }

    PatchVtable(swapchain.Get(), "SwapChain");
    ComPtr<IDXGISwapChain1> chain1;
    if (SUCCEEDED(swapchain.As(&chain1))) PatchVtable(chain1.Get(), "SwapChain1");
    ComPtr<IDXGISwapChain2> chain2;
    if (SUCCEEDED(swapchain.As(&chain2))) PatchVtable(chain2.Get(), "SwapChain2");
    ComPtr<IDXGISwapChain3> chain3;
    if (SUCCEEDED(swapchain.As(&chain3))) PatchVtable(chain3.Get(), "SwapChain3");

    if (g_patchedCount == 0) {
        module_log::Line("no swapchain vtable was patched");
        swapchain.Reset();
        context.Reset();
        device.Reset();
        DestroyWindow(hwnd);
        UnregisterClassW(wc.lpszClassName, wc.hInstance);
        return false;
    }
    module_log::Line("Present hooked, %d vtable(s), original %p", g_patchedCount, g_present);

    swapchain.Reset();
    context.Reset();
    device.Reset();
    DestroyWindow(hwnd);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    return true;
}
} // namespace

bool Start() {
    if (g_present) return true;

    // Diagnostics (files in %LOCALAPPDATA%\RageLoader):
    //   astra-main-nohook    - module loads, nothing is hooked at all
    //   astra-main-norender  - Present is hooked, but no ImGui frame is drawn
    if (FlagExists(L"astra-main-nohook")) {
        module_log::Line("hook disabled by astra-main-nohook flag");
        return true;
    }
    if (FlagExists(L"astra-main-norender")) {
        g_noRender = true;
        module_log::Line("render disabled by astra-main-norender flag");
    }

    return InstallHook();
}

void Stop() {
    // The module lives for the game's lifetime; nothing is uninstalled yet.
}
} // namespace overlay