#include "overlay.h"
#include "log.h"
#include <windows.h>
#include <d3d11.h>
#include <dxgi.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <cmath>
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
bool g_menuOpen = true;
bool g_insertDown = false;
bool g_noRender = false;
unsigned long long g_frames = 0;

bool FlagExists(const wchar_t* name) {
    wchar_t base[MAX_PATH]{};
    if (GetEnvironmentVariableW(L"LOCALAPPDATA", base, MAX_PATH) == 0) return false;
    const std::wstring path = std::wstring(base) + L"\\RageLoader\\" + name;
    return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}
float g_animAccent[4] = {0.64f, 0.60f, 0.89f, 1.f};

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    const bool imguiHandled =
        ImGui::GetCurrentContext() && ImGui_ImplWin32_WndProcHandler(hwnd, msg, wparam, lparam);

    // While the menu is open the game must not receive input: GTA5 reads the
    // mouse through raw input (WM_INPUT) and polls the keyboard, so both the
    // ImGui handler and the game's own window proc have to be cut off.
    if (g_menuOpen && ImGui::GetCurrentContext()) {
        switch (msg) {
        case WM_INPUT:
        case WM_MOUSEMOVE:
        case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_LBUTTONDBLCLK:
        case WM_RBUTTONDOWN: case WM_RBUTTONUP: case WM_RBUTTONDBLCLK:
        case WM_MBUTTONDOWN: case WM_MBUTTONUP: case WM_MBUTTONDBLCLK:
        case WM_MOUSEWHEEL: case WM_MOUSEHWHEEL:
        case WM_XBUTTONDOWN: case WM_XBUTTONUP:
        case WM_KEYDOWN: case WM_KEYUP: case WM_SYSKEYDOWN: case WM_SYSKEYUP:
        case WM_CHAR: case WM_SYSCHAR:
        case WM_SETCURSOR:
            return TRUE;
        default:
            break;
        }
    }

    if (imguiHandled) return TRUE;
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
        g_width = desc.BufferDesc.Width;
        g_height = desc.BufferDesc.Height;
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

    const bool down = (GetAsyncKeyState(VK_INSERT) & 0x8000) != 0;
    if (down && !g_insertDown) {
        g_menuOpen = !g_menuOpen;
        if (g_menuOpen) {
            // Take the mouse away from the game for as long as the menu is up.
            ClipCursor(nullptr);
            ReleaseCapture();
        }
        module_log::Line("Insert: menu %s", g_menuOpen ? "open" : "closed");
    }
    g_insertDown = down;

    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();

    if (g_menuOpen) {
        // The game hides the system cursor and reads the mouse as raw input, so
        // WM_MOUSEMOVE is not reliable: draw our own cursor and feed the
        // position from GetCursorPos. The clip rect is cleared every frame
        // because the game re-applies it while it captures the mouse.
        ImGuiIO& io = ImGui::GetIO();
        io.MouseDrawCursor = true;
        POINT point{};
        if (GetCursorPos(&point) && ScreenToClient(g_window, &point))
            io.AddMousePosEvent(static_cast<float>(point.x), static_cast<float>(point.y));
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
        module_log::Line("frame %llu: draw lists %d, menu %s",
            g_frames, ImGui::GetDrawData()->CmdListsCount, g_menuOpen ? "open" : "closed");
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

    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"AstraMainProbe", WS_OVERLAPPEDWINDOW,
        0, 0, 64, 64, nullptr, nullptr, wc.hInstance, nullptr);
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