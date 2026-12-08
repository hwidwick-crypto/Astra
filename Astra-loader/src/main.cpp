#include <windows.h>
#include <windowsx.h>
#include <d3d11.h>
#include <dwmapi.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <shellapi.h>
#include <array>
#include <algorithm>
#include <memory>
#include <filesystem>
#include <string>
#include <stdexcept>
#include "imgui.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_dx11.h"
#include "app.h"
#include "inject.h"
#include "log.h"

using Microsoft::WRL::ComPtr;
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND,UINT,WPARAM,LPARAM);
namespace {
ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;
ComPtr<IDXGISwapChain> swapchain;
ComPtr<ID3D11RenderTargetView> renderTarget;
UINT resizeW=0,resizeH=0;
float dpi=1,pendingDpi=0;
bool minimized=false;

void Check(HRESULT hr,const char* message) { if(FAILED(hr)) throw std::runtime_error(message); }
void CreateRenderTarget() {
    ComPtr<ID3D11Texture2D> back;
    Check(swapchain->GetBuffer(0,IID_PPV_ARGS(&back)),"Cannot acquire the DirectX back buffer.");
    Check(device->CreateRenderTargetView(back.Get(),nullptr,&renderTarget),"Cannot create a render target.");
}
void CreateDevice(HWND window,bool warp) {
    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount=2;sd.BufferDesc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;sd.OutputWindow=window;
    sd.SampleDesc.Count=1;sd.Windowed=TRUE;sd.SwapEffect=DXGI_SWAP_EFFECT_DISCARD;
    const D3D_FEATURE_LEVEL levels[]={D3D_FEATURE_LEVEL_11_0,D3D_FEATURE_LEVEL_10_0};
    D3D_FEATURE_LEVEL actual{};
    HRESULT result=D3D11CreateDeviceAndSwapChain(nullptr,warp?D3D_DRIVER_TYPE_WARP:D3D_DRIVER_TYPE_HARDWARE,
        nullptr,0,levels,2,D3D11_SDK_VERSION,&sd,&swapchain,&device,&actual,&context);
    if(FAILED(result)&&!warp) result=D3D11CreateDeviceAndSwapChain(nullptr,D3D_DRIVER_TYPE_WARP,
        nullptr,0,levels,2,D3D11_SDK_VERSION,&sd,&swapchain,&device,&actual,&context);
    Check(result,"DirectX 11 could not start. Check your display driver.");
    logging::Info("DirectX 11 device is ready (%s).",warp?"software WARP":"hardware");
    CreateRenderTarget();
}
struct Resource { void* data; DWORD size; };
Resource GetResource(int id) {
    const HMODULE module=GetModuleHandleW(nullptr);
    const HRSRC found=FindResourceW(module,MAKEINTRESOURCEW(id),RT_RCDATA);
    if(!found) throw std::runtime_error("A required embedded asset is missing.");
    HGLOBAL handle=LoadResource(module,found);
    void* data=LockResource(handle);
    if(!data) throw std::runtime_error("An embedded asset could not be loaded.");
    return {data,SizeofResource(module,found)};
}
ui::Fonts LoadFonts() {
    ui::Fonts fonts;
    // Load Windows' installed UI typefaces without redistributing system font files.
    const auto nativeFont=[](const wchar_t* filename) -> ImFont* {
        wchar_t windowsDir[MAX_PATH]{};
        const UINT length=GetWindowsDirectoryW(windowsDir,MAX_PATH);
        if(length==0||length>=MAX_PATH) return nullptr;
        const auto path=std::filesystem::path(windowsDir)/L"Fonts"/filename;
        if(GetFileAttributesW(path.c_str())==INVALID_FILE_ATTRIBUTES) return nullptr;
        ImFontConfig config;
        config.OversampleH=2;config.OversampleV=1;config.PixelSnapH=true;
        return ImGui::GetIO().Fonts->AddFontFromFileTTF(path.u8string().c_str(),16,&config);
    };
    const auto embeddedFont=[](int id) {
        const auto resource=GetResource(id);
        ImFontConfig config;
        config.FontDataOwnedByAtlas=false;
        config.OversampleH=2;config.OversampleV=1;config.PixelSnapH=true;
        return ImGui::GetIO().Fonts->AddFontFromMemoryTTF(resource.data,static_cast<int>(resource.size),16,&config);
    };
    fonts.regular=nativeFont(L"segoeui.ttf");fonts.semibold=nativeFont(L"seguisb.ttf");
    if(!fonts.regular) fonts.regular=embeddedFont(201);
    if(!fonts.semibold) fonts.semibold=embeddedFont(202);
    if(!fonts.regular||!fonts.semibold) throw std::runtime_error("The interface fonts could not be initialized.");
    ImGui::GetIO().FontDefault=fonts.regular;
    return fonts;
}
ComPtr<ID3D11ShaderResourceView> LoadLogo() {
    const auto r=GetResource(204);
    ComPtr<IWICImagingFactory> factory;
    Check(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory)),"WIC initialization failed.");
    ComPtr<IWICStream> stream;Check(factory->CreateStream(&stream),"Cannot create an image stream.");
    Check(stream->InitializeFromMemory(static_cast<BYTE*>(r.data),r.size),"Cannot open the embedded logo.");
    ComPtr<IWICBitmapDecoder> decoder;
    Check(factory->CreateDecoderFromStream(stream.Get(),nullptr,WICDecodeMetadataCacheOnLoad,&decoder),"Cannot decode the supplied logo.");
    ComPtr<IWICBitmapFrameDecode> frame;Check(decoder->GetFrame(0,&frame),"Cannot read the logo.");
    ComPtr<IWICFormatConverter> converter;Check(factory->CreateFormatConverter(&converter),"Cannot create a pixel converter.");
    Check(converter->Initialize(frame.Get(),GUID_WICPixelFormat32bppRGBA,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom),"Cannot convert logo pixels.");
    UINT w=0,h=0;Check(converter->GetSize(&w,&h),"Cannot read the logo dimensions.");
    std::vector<BYTE> pixels(static_cast<size_t>(w)*h*4);
    Check(converter->CopyPixels(nullptr,w*4,static_cast<UINT>(pixels.size()),pixels.data()),"Cannot read logo pixels.");
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width=w;desc.Height=h;desc.MipLevels=1;desc.ArraySize=1;
    desc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;desc.SampleDesc.Count=1;
    desc.Usage=D3D11_USAGE_IMMUTABLE;desc.BindFlags=D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA init{pixels.data(),w*4,0};
    ComPtr<ID3D11Texture2D> texture;Check(device->CreateTexture2D(&desc,&init,&texture),"Cannot create the logo texture.");
    ComPtr<ID3D11ShaderResourceView> view;
    Check(device->CreateShaderResourceView(texture.Get(),nullptr,&view),"Cannot create the logo resource.");
    return view;
}
LRESULT WINAPI WindowProc(HWND hwnd,UINT msg,WPARAM wParam,LPARAM lParam) {
    if(ImGui_ImplWin32_WndProcHandler(hwnd,msg,wParam,lParam)) return TRUE;
    switch(msg) {
    case WM_NCCALCSIZE: if(wParam) return 0;break;
    case WM_NCHITTEST: {
        POINT p{GET_X_LPARAM(lParam),GET_Y_LPARAM(lParam)};ScreenToClient(hwnd,&p);
        RECT client{};GetClientRect(hwnd,&client);
        const int edge=static_cast<int>(6*dpi);
        const bool left=p.x<edge,right=p.x>=client.right-edge,top=p.y<edge,bottom=p.y>=client.bottom-edge;
        if(top&&left)return HTTOPLEFT;if(top&&right)return HTTOPRIGHT;
        if(bottom&&left)return HTBOTTOMLEFT;if(bottom&&right)return HTBOTTOMRIGHT;
        if(left)return HTLEFT;if(right)return HTRIGHT;if(top)return HTTOP;if(bottom)return HTBOTTOM;
        // Navigation tabs occupy the header too; only its empty regions drag the window.
        if(p.y<static_cast<int>(54*dpi)&&
           (p.x<static_cast<int>(150*dpi)||
            (p.x>static_cast<int>(505*dpi)&&p.x<client.right-static_cast<int>(275*dpi))))return HTCAPTION;
        return HTCLIENT;
    }
    case WM_GETMINMAXINFO: {
        auto* info=reinterpret_cast<MINMAXINFO*>(lParam);
        info->ptMinTrackSize={static_cast<LONG>(900*dpi),static_cast<LONG>(640*dpi)};
        return 0;
    }
    case WM_SIZE:
        minimized=wParam==SIZE_MINIMIZED;
        if(!minimized) { resizeW=LOWORD(lParam);resizeH=HIWORD(lParam); } return 0;
    case WM_DPICHANGED: {
        pendingDpi=HIWORD(wParam)/96.f;
        const auto* rect=reinterpret_cast<RECT*>(lParam);
        SetWindowPos(hwnd,nullptr,rect->left,rect->top,rect->right-rect->left,rect->bottom-rect->top,SWP_NOZORDER|SWP_NOACTIVATE);
        return 0;
    }
    case WM_SYSCOMMAND: if((wParam&0xfff0)==SC_KEYMENU) return 0;break;
    case WM_DESTROY: PostQuitMessage(0);return 0;
    }
    return DefWindowProcW(hwnd,msg,wParam,lParam);
}
}
int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR,int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const HRESULT com=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    logging::Init();
    logging::Info("Astra loader started (%s).",inject::Elevated()?"elevated":"not elevated");
    if(!logging::FilePath().empty()) logging::Info("Log file: %ls",logging::FilePath().c_str());
    HWND window=nullptr;bool imgui=false,win32=false,dx=false;int result=0;
    try {
        bool warp=false;std::wstring showcase;
        int argc=0;LPWSTR* argv=CommandLineToArgvW(GetCommandLineW(),&argc);
        for(int i=1;i<argc;++i) {
            const std::wstring arg=argv[i];
            if(arg==L"--warp") warp=true;
            if(arg.rfind(L"--showcase=",0)==0) showcase=arg.substr(11);
        }
        LocalFree(argv);
        WNDCLASSEXW wc{sizeof(WNDCLASSEXW),CS_CLASSDC,WindowProc,0,0,instance,
            LoadIconW(instance,MAKEINTRESOURCEW(101)),LoadCursor(nullptr,IDC_ARROW),nullptr,nullptr,L"RageLoaderWorkspace",nullptr};
        RegisterClassExW(&wc);
        const HMONITOR monitor=MonitorFromPoint({0,0},MONITOR_DEFAULTTOPRIMARY);
        MONITORINFO mi{sizeof(mi)};GetMonitorInfoW(monitor,&mi);
        dpi=ImGui_ImplWin32_GetDpiScaleForMonitor(monitor);
        const int w=static_cast<int>(980*dpi),h=static_cast<int>(680*dpi);
        const int x=mi.rcWork.left+(mi.rcWork.right-mi.rcWork.left-w)/2;
        const int y=mi.rcWork.top+(mi.rcWork.bottom-mi.rcWork.top-h)/2;
        window=CreateWindowExW(WS_EX_APPWINDOW,wc.lpszClassName,L"Astra",
            WS_POPUP|WS_THICKFRAME|WS_MINIMIZEBOX|WS_MAXIMIZEBOX|WS_SYSMENU,
            x,y,w,h,nullptr,nullptr,instance,nullptr);
        if(!window) throw std::runtime_error("The application window could not be created.");
        SetWindowPos(window,nullptr,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_FRAMECHANGED);
        const DWM_WINDOW_CORNER_PREFERENCE corners=DWMWCP_ROUND;
        DwmSetWindowAttribute(window,DWMWA_WINDOW_CORNER_PREFERENCE,&corners,sizeof(corners));
        const BOOL dark=TRUE;
        DwmSetWindowAttribute(window,DWMWA_USE_IMMERSIVE_DARK_MODE,&dark,sizeof(dark));
        const COLORREF border=RGB(44,42,58);
        DwmSetWindowAttribute(window,DWMWA_BORDER_COLOR,&border,sizeof(border));
        CreateDevice(window,warp);
        IMGUI_CHECKVERSION();ImGui::CreateContext();imgui=true;
        auto& io=ImGui::GetIO();io.ConfigFlags|=ImGuiConfigFlags_NavEnableKeyboard;
        io.IniFilename=nullptr;io.LogFilename=nullptr;
        const auto fonts=LoadFonts();
        Check(ImGui_ImplWin32_Init(window)?S_OK:E_FAIL,"The Win32 backend could not start.");win32=true;
        Check(ImGui_ImplDX11_Init(device.Get(),context.Get())?S_OK:E_FAIL,"The DirectX backend could not start.");dx=true;
        auto logo=LoadLogo();
        App app(window,fonts,logo.Get(),dpi);app.showcase(showcase);
        ShowWindow(window,SW_SHOWDEFAULT);UpdateWindow(window);
        bool done=false;
        while(!done) {
            MSG msg{};
            while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
                TranslateMessage(&msg);DispatchMessageW(&msg);
                if(msg.message==WM_QUIT) done=true;
            }
            if(done) break;
            if(minimized) { WaitMessage();continue; }
            if(pendingDpi>0) { dpi=pendingDpi;pendingDpi=0;app.setDpi(dpi); }
            if(resizeW&&resizeH) {
                renderTarget.Reset();
                Check(swapchain->ResizeBuffers(0,resizeW,resizeH,DXGI_FORMAT_UNKNOWN,0),"Could not resize the rendering surface.");
                resizeW=resizeH=0;CreateRenderTarget();
            }
            ImGui_ImplDX11_NewFrame();ImGui_ImplWin32_NewFrame();ImGui::NewFrame();
            app.render(io.DeltaTime);
            ImGui::Render();
            const float clear[4]={.03f,.03f,.045f,1};
            ID3D11RenderTargetView* target=renderTarget.Get();
            context->OMSetRenderTargets(1,&target,nullptr);
            context->ClearRenderTargetView(target,clear);
            ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
            const HRESULT present=swapchain->Present(1,0);
            if(present==DXGI_STATUS_OCCLUDED) MsgWaitForMultipleObjects(0,nullptr,FALSE,80,QS_ALLINPUT);
            else Check(present,"The rendering device was lost. Restart the application.");
        }
    } catch(const std::exception& e) {
        logging::Error("Fatal error: %s",e.what());
        MessageBoxA(window,e.what(),"Astra",MB_OK|MB_ICONERROR);result=1;
    }
    if(dx) ImGui_ImplDX11_Shutdown();
    if(win32) ImGui_ImplWin32_Shutdown();
    if(imgui) ImGui::DestroyContext();
    renderTarget.Reset();swapchain.Reset();context.Reset();device.Reset();
    if(window&&IsWindow(window)) DestroyWindow(window);
    UnregisterClassW(L"RageLoaderWorkspace",instance);
    if(SUCCEEDED(com)) CoUninitialize();
    logging::Info("Astra loader stopped.");
    logging::Shutdown();
    return result;
}
