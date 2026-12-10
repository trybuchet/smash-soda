// Dear ImGui: standalone example application for DirectX 11
// If you are new to Dear ImGui, read documentation from the docs/ folder + read the top of imgui.cpp.
// Read online: https://github.com/ocornut/imgui/tree/master/docs

#define _WINSOCKAPI_

#include "ImGui/imgui.h"
#include "ImGui/imgui_impl_win32.h"
#include "ImGui/imgui_impl_dx11.h"
#include "ImGui/imgui_colors.h"
#include "ImGui/implot.h"
#include <d3d11.h>
#include <tchar.h>
#include <Windows.h>
#include <WinINet.h>
#include <iostream>
#include <cstdio>
#include <string>
#include <SDL.h>
#include "resource.h"
#include "Hosting.h"
#include "Texture.h"
#include "Globals/AppIcons.h"
#include "Globals/AppFonts.h"
#include "Globals/AppColors.h"
#include "Widgets/LoginWidget.h"
#include "Widgets/NavBar.h"
#include "Widgets/HostInfoWidget.h"
#include "Widgets/HostSettingsWidget.h"
#include "Widgets/ChatWidget.h"
#include "Widgets/LogWidget.h"
#include "Widgets/GuestListWidget.h"
#include "Widgets/GuestConnectionWidget.h"
#include "Widgets/GamepadsWidget.h"
#include "Widgets/StylePickerWidget.h"
#include "Widgets/AudioSettingsWidget.h"
#include "Widgets/VideoWidget.h"
#include "Widgets/InfoWidget.h"
#include "Widgets/VersionWidget.h"
#include "Widgets/MasterOfPuppetsWidget.h"
#include "Widgets/SettingsWidget.h"
#include "Widgets/ButtonLockWidget.h"
#include "Widgets/LibraryWidget.h"
#include "Widgets/OverlayWidget.h"
#include "Widgets/HotseatWidget.h"
#include "Widgets/KeyboardMapWidget.h"
#include "Widgets/DeveloperWidget.h"
#include "Widgets/BackgroundWidget.h"
#include "widgets/StreamingWidget.h"
#include "widgets/ArcadeAccountWidget.h"
#include "services/ThemeController.h"
#include "services/ScreenshotService.h"
#include "services/InputControlService.h"

using namespace std;

// Data
static ID3D11Device* g_pd3dDevice = NULL;
static ID3D11DeviceContext* g_pd3dDeviceContext = NULL;
static IDXGISwapChain* g_pSwapChain = NULL;
static ID3D11RenderTargetView* g_mainRenderTargetView = NULL;
Hosting g_hosting;
static HHOOK g_keyboardHook = NULL;
static HHOOK g_mouseHook = NULL;
static HANDLE g_hookThread = NULL;
static DWORD g_hookThreadId = 0;
static HANDLE g_hookReadyEvent = NULL;
static float g_uiScale = 1.0f;

// Lightweight debug logging for window state transitions.
// Forward declarations of helper functions
bool CreateDeviceD3D(HWND hWnd);
void CleanupDeviceD3D();
void CreateRenderTarget();
void CleanupRenderTarget();
bool StartInputHooks();
void StopInputHooks();
void ApplyWindowDpiScale(HWND hWnd);
DWORD WINAPI InputHookThreadProc(LPVOID);
LRESULT WINAPI WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);
LRESULT CALLBACK LowLevelKeyboardProc(int nCode, WPARAM wParam, LPARAM lParam);
LRESULT CALLBACK LowLevelMouseProc(int nCode, WPARAM wParam, LPARAM lParam);

// Persist window rectangle only when the window is actually visible (not minimized) to avoid bogus coords.
static void PersistWindowRect(HWND hWnd, bool savePosition, bool saveSize) {
    if (hWnd == nullptr) {
        return;
    }

    WINDOWPLACEMENT placement = {};
    placement.length = sizeof(WINDOWPLACEMENT);
    if (!GetWindowPlacement(hWnd, &placement)) {
        return;
    }

    // Windows reports -32000 coords when minimized; skip persisting in that state.
    if (placement.showCmd == SW_SHOWMINIMIZED || IsIconic(hWnd)) {
        return;
    }

    RECT windowRect = {};
    if (!GetWindowRect(hWnd, &windowRect)) {
        return;
    }

    constexpr LONG kMinWidth = 320;
    constexpr LONG kMinHeight = 240;

    if (savePosition) {
        Config::cfg.video.windowX = windowRect.left;
        Config::cfg.video.windowY = windowRect.top;
    }

    if (saveSize) {
        const LONG width = windowRect.right - windowRect.left;
        const LONG height = windowRect.bottom - windowRect.top;
        Config::cfg.video.windowW = max(width, kMinWidth);
        Config::cfg.video.windowH = max(height, kMinHeight);
    }
}

// Ensure the loaded window rectangle is on-screen and reasonable before creating the window.
static void SanitizeInitialWindowRect() {
    constexpr LONG kMinWidth = 320;
    constexpr LONG kMinHeight = 240;
    constexpr LONG kDefaultWidth = 1280;
    constexpr LONG kDefaultHeight = 720;

    const LONG virtualLeft = GetSystemMetrics(SM_XVIRTUALSCREEN);
    const LONG virtualTop = GetSystemMetrics(SM_YVIRTUALSCREEN);
    const LONG virtualWidth = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    const LONG virtualHeight = GetSystemMetrics(SM_CYVIRTUALSCREEN);

    LONG width = Config::cfg.video.windowW;
    LONG height = Config::cfg.video.windowH;
    if (width < kMinWidth) width = kDefaultWidth;
    if (height < kMinHeight) height = kDefaultHeight;

    // Clamp to available virtual screen size.
    if (virtualWidth > 0) width = min(width, virtualWidth);
    if (virtualHeight > 0) height = min(height, virtualHeight);

    LONG x = Config::cfg.video.windowX;
    LONG y = Config::cfg.video.windowY;

    // Treat extreme negative coords (minimized) or off-screen values as invalid.
    const bool invalidX = (x < virtualLeft - 1000) || (x > virtualLeft + virtualWidth - 50);
    const bool invalidY = (y < virtualTop - 1000) || (y > virtualTop + virtualHeight - 50);

    if (invalidX || invalidY || virtualWidth <= 0 || virtualHeight <= 0) {
        x = virtualLeft + 50;
        y = virtualTop + 50;
    }

    // Ensure the window stays within the virtual screen bounds with a small margin.
    if (virtualWidth > 0) {
        const LONG maxX = virtualLeft + virtualWidth - width;
        x = max(virtualLeft, min(x, maxX));
    }
    if (virtualHeight > 0) {
        const LONG maxY = virtualTop + virtualHeight - height;
        y = max(virtualTop, min(y, maxY));
    }

    Config::cfg.video.windowX = x;
    Config::cfg.video.windowY = y;
    Config::cfg.video.windowW = width;
    Config::cfg.video.windowH = height;
}

// Main code
int CALLBACK WinMain(_In_ HINSTANCE hInstance, _In_ HINSTANCE hPrevInstance, _In_ LPSTR lpCmdLine, _In_ int nShowCmd)
{

    // Create application window
    ImGui_ImplWin32_EnableDpiAwareness();

    // Load config
    Config::cfg.Load();
    SanitizeInitialWindowRect();

    WNDCLASSEX wc;
    wc.cbSize = sizeof(WNDCLASSEX);
    wc.style = CS_CLASSDC;
    wc.lpfnWndProc = WndProc;
    wc.cbClsExtra = 0L;
    wc.cbWndExtra = 0L;
    wc.hInstance = hInstance;
    wc.hIcon = LoadIcon(hInstance, MAKEINTRESOURCE(IDI_ICON1));
    wc.hCursor = NULL;
    wc.hbrBackground = NULL;
    wc.lpszMenuName = NULL;
    wc.lpszClassName = _T("Smash Soda");
    wc.hIconSm = NULL;
    ::RegisterClassEx(&wc);
    HWND hwnd = ::CreateWindow(
        wc.lpszClassName, _T("Smash Soda"), WS_OVERLAPPEDWINDOW,
        Config::cfg.video.windowX, Config::cfg.video.windowY,
        Config::cfg.video.windowW, Config::cfg.video.windowH,
        NULL, NULL, wc.hInstance, NULL
    );

    g_hosting.mainWindow = hwnd;

    // Initialize Direct3D
    if (!CreateDeviceD3D(hwnd))
    {
        CleanupDeviceD3D();
        ::UnregisterClass(wc.lpszClassName, wc.hInstance);
        return 1;
    }

    // Show the window
    ::ShowWindow(hwnd, SW_SHOWDEFAULT);
    ::UpdateWindow(hwnd);

    StartInputHooks();

    // Setup Dear ImGui context
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImPlot::CreateContext();
    ImGuiIO& io = ImGui::GetIO(); (void)io;
    io.ConfigWindowsMoveFromTitleBarOnly = true;
    //io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;     // Enable Keyboard Controls
    //io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;      // Enable Gamepad Controls

    // Setup Dear ImGui style
    ImGui::StyleColorsDark();
    //ImGui::StyleColorsClassic();

    // Setup Platform/Renderer backends
    ImGui_ImplWin32_Init(hwnd);
    ImGui_ImplDX11_Init(g_pd3dDevice, g_pd3dDeviceContext);

    // =====================================================================
    // 
    //  Initialize modules
    // 
    // =====================================================================
    AppIcons::init(g_pd3dDevice);
    AppFonts::init(io);
    AppColors::init();
    g_hosting.init();

    // Apply default theme
    ThemeController::getInstance().applyTheme(Config::cfg.general.theme);
    ApplyWindowDpiScale(hwnd);

    HostSettingsWidget hostSettingsWindow(g_hosting, [&hwnd](bool isRunning) {
        SetWindowTextW(hwnd, isRunning ? L"⚫ [LIVE] Smash Soda" : L"Smash Soda");
        });
    LoginWidget loginWindow(g_hosting, hostSettingsWindow);
    LogWidget logWindow(g_hosting);
    GuestListWidget guestsWindow(g_hosting);
    GuestConnectionWidget guestConnectionWindow(g_hosting);
    GamepadsWidget gamepadsWindow(g_hosting);
    AudioSettingsWidget audioSettingswidget(g_hosting);
    VideoWidget videoWidget(g_hosting);
    HostInfoWidget hostInfoWidget(g_hosting);
    MasterOfPuppetsWidget masterOfPuppets;
    SettingsWidget settingsWidget(g_hosting);
    ButtonLockWidget buttonLockWidget(g_hosting);
    LibraryWidget libraryWidget(g_hosting);
    OverlayWidget overlayWidget(g_hosting);
    HotseatWidget hotseatWidget(g_hosting);
    VersionWidget versionWidget([&hostSettingsWindow]() {
        hostSettingsWindow.updateSecretLink();
    });
    DeveloperWidget developerWidget(g_hosting);
    BackgroundWidget backgroundWidget;
    StreamingWidget streamingWidget;
    ArcadeAccountWidget arcadeAccountWidget;

    //ChatWidget chatWindow(g_hosting);
    KeyboardMapWidget keyMapWidget(g_hosting); //-- CodeSomnia Add Start--

    FLASHWINFO fi;
    fi.cbSize = sizeof(FLASHWINFO);
    fi.hwnd = hwnd;
    fi.dwFlags = FLASHW_ALL | FLASHW_TIMERNOFG;
    fi.uCount = 0;
    fi.dwTimeout = 0;
    ChatWidget chatWindow(g_hosting, [&hwnd, &fi]() {
        if (Config::cfg.general.flashWindow) {
            FlashWindowEx(&fi);
        };

        if (Config::cfg.chat.messageNotification) {
            try {
                PlaySound(TEXT("./SFX/new_message.wav"), NULL, SND_FILENAME | SND_NODEFAULT | SND_ASYNC);
            }
            catch (const std::exception&) {}
        }
    });

    //ITaskbarList3* m_pTaskBarlist;
    //CoCreateInstance(
    //    CLSID_TaskbarList, NULL, CLSCTX_ALL,
    //    IID_ITaskbarList3, (void**)&m_pTaskBarlist);
    //m_pTaskBarlist->SetProgressState(hwnd, TBPF_ERROR);
    //m_pTaskBarlist->SetProgressValue(hwnd, 1, 2);

    ImVec4 clear_color = ImVec4(0.08f, 0.08f, 0.08f, 1.00f);
    //clear_color = ImGui::loadStyle(0);

    bool showHostSettings = Config::cfg.widgets.host;
    bool showChat = Config::cfg.widgets.chat;
    bool showLog = Config::cfg.widgets.log;
    bool showGuests = Config::cfg.widgets.guests;
    bool showGamepads = Config::cfg.widgets.gamepads;
    bool showMasterOfPuppets = Config::cfg.widgets.masterOfPuppets;
    bool showAudio = Config::cfg.widgets.audio;
    bool showVideo = Config::cfg.widgets.video;
    bool showStyles = true;
    bool showInfo = false;
    bool showLogin = Cache::cache.showParsecLogin;
    bool showSettings = Config::cfg.widgets.settings;
    bool showButtonLock = Config::cfg.widgets.buttonLock;
    bool showLibrary = Config::cfg.widgets.library;
    bool showOverlay = Config::cfg.widgets.overlay;
    bool showHotseat = Config::cfg.widgets.hotseat;
    bool showKeyMap = Config::cfg.widgets.keyMapper; //-- CodeSomnia Add --
    bool showDevTools = Config::cfg.widgets.devTools;
	bool showStream = Config::cfg.widgets.stream;

    auto syncWidgetVisibility = [](bool show, bool& cfgValue) {
        if (cfgValue != show) {
            cfgValue = show;
            return true;
        }
        return false;
    };

    // =====================================================================
    //  Soda Arcade
    // =====================================================================
    if (Arcade::instance.loadCredentials()) {
        // Validates the session, loads the account state and, once the account is
        // fully set up, its artwork (so custom preview is ready in Host Settings).
        Arcade::instance.checkToken(Arcade::instance.credentials.token);
    }

    if (!Config::cfg.developer.skipUpdateCheck && Cache::cache.checkForUpdates()) {
        versionWidget.showUpdate = true;
    }

    // =====================================================================
    //  Register Hotkeys
    // =====================================================================
    for (int i = 0; i < Config::cfg.hotkeys.keys.size(); i++) {
        RegisterHotKey(hwnd, i, MOD_CONTROL|MOD_NOREPEAT, Config::cfg.hotkeys.keys[i].key);
    }

    // =====================================================================

    // Main loop
    bool done = false;
    while (!done)
    {
        // Poll and handle messages (inputs, window resize, etc.)
        // You can read the io.WantCaptureMouse, io.WantCaptureKeyboard flags to tell if dear imgui wants to use your inputs.
        // - When io.WantCaptureMouse is true, do not dispatch mouse input data to your main application.
        // - When io.WantCaptureKeyboard is true, do not dispatch keyboard input data to your main application.
        // Generally you may always pass all inputs to dear imgui, and hide them from your application based on those two flags.
        MSG msg;
        while (::PeekMessage(&msg, NULL, 0U, 0U, PM_REMOVE))
        {
            ::TranslateMessage(&msg);
            ::DispatchMessage(&msg);
            if (msg.message == WM_QUIT)
                done = true;

            // Hotkeys
            if (msg.message == WM_HOTKEY) {
                const int hotkeyId = static_cast<int>(msg.wParam);
                if (hotkeyId >= 0 && hotkeyId < static_cast<int>(Config::cfg.hotkeys.keys.size())) {
					g_hosting.sendHostMessage(Config::cfg.hotkeys.keys[hotkeyId].command.c_str());
				}
            }

        }
        if (done)
            break;

        // Start the Dear ImGui frame
        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();

        // =====================================================================
        // 
        //  Window rendering
        // 
        // =====================================================================
        ImGui::SetMouseCursor(ImGuiMouseCursor_Arrow);

        versionWidget.render();
        
        if (Cache::cache.showParsecLogin) {
            loginWindow.render(Cache::cache.showParsecLogin);
        }
        else if (versionWidget.showUpdate) {
            if (versionWidget.renderUpdateWindow()) {
                ::PostMessage(hwnd, WM_CLOSE, 0, 0);
            }
        }
        else if (Config::cfg.arcade.showLogin) {
            versionWidget.renderLoginWindow();
        }
        else if (Arcade::instance.showOnboarding) {
            // Soda Arcade account setup (date of birth / updated Terms) before rooms can be listed.
            arcadeAccountWidget.renderOnboarding();
        }
        else
        {
            if (showHostSettings)       hostSettingsWindow.render(showHostSettings, hwnd);
            if (showChat)               chatWindow.render(showChat);
            if (showLog)                logWindow.render(showLog);
            if (showGuests)             guestsWindow.render(showGuests);
            guestConnectionWindow.render(); // Opened from the guest list; hides itself when closed
            if (showGamepads)           gamepadsWindow.render(showGamepads);
            if (showMasterOfPuppets)    masterOfPuppets.render(showMasterOfPuppets);
            if (showAudio)              audioSettingswidget.render(showAudio);
            if (showVideo)              videoWidget.render(showVideo);
            if (showInfo)               InfoWidget::render(showInfo);
            if (showSettings)           settingsWidget.render(showSettings);
            if (showButtonLock)         buttonLockWidget.render(showButtonLock);
            if (showLibrary)            libraryWidget.render(showLibrary);
            if (showOverlay)            overlayWidget.render(showOverlay);
            if (showHotseat)            hotseatWidget.render(showHotseat);
            if (showDevTools)           developerWidget.render(showDevTools);
			if (showStream)             streamingWidget.render(showStream);
            if (Arcade::instance.showHostingRules) arcadeAccountWidget.renderHostingRules();

            //-- CodeSomnia Add Start--
            if (showKeyMap)
                keyMapWidget.render(showKeyMap);
            //-- CodeSomnia Add End--
            // 
            //-- CodeSomnia Moidified Start--

            NavBar::render(
                g_hosting,
                showLogin, showHostSettings, showGamepads, showMasterOfPuppets, showChat,
                showGuests, showLog, showAudio, showVideo, showInfo, showSettings,
                showButtonLock, showLibrary, showOverlay, showHotseat,
			    showKeyMap, showDevTools, showStream
            );

            //-- CodeSomnia Moidified End--
            hostInfoWidget.render();

            backgroundWidget.render();

            bool widgetsChanged = false;
            widgetsChanged |= syncWidgetVisibility(showHostSettings, Config::cfg.widgets.host);
            widgetsChanged |= syncWidgetVisibility(showChat, Config::cfg.widgets.chat);
            widgetsChanged |= syncWidgetVisibility(showLog, Config::cfg.widgets.log);
            widgetsChanged |= syncWidgetVisibility(showGuests, Config::cfg.widgets.guests);
            widgetsChanged |= syncWidgetVisibility(showGamepads, Config::cfg.widgets.gamepads);
            widgetsChanged |= syncWidgetVisibility(showMasterOfPuppets, Config::cfg.widgets.masterOfPuppets);
            widgetsChanged |= syncWidgetVisibility(showAudio, Config::cfg.widgets.audio);
            widgetsChanged |= syncWidgetVisibility(showVideo, Config::cfg.widgets.video);
            widgetsChanged |= syncWidgetVisibility(showSettings, Config::cfg.widgets.settings);
            widgetsChanged |= syncWidgetVisibility(showButtonLock, Config::cfg.widgets.buttonLock);
            widgetsChanged |= syncWidgetVisibility(showLibrary, Config::cfg.widgets.library);
            widgetsChanged |= syncWidgetVisibility(showOverlay, Config::cfg.widgets.overlay);
            widgetsChanged |= syncWidgetVisibility(showHotseat, Config::cfg.widgets.hotseat);
            widgetsChanged |= syncWidgetVisibility(showKeyMap, Config::cfg.widgets.keyMapper);
            widgetsChanged |= syncWidgetVisibility(showDevTools, Config::cfg.widgets.devTools);
            widgetsChanged |= syncWidgetVisibility(showStream, Config::cfg.widgets.stream);

            if (widgetsChanged) {
                Config::cfg.Save();
            }
        }

        //if (showStyles)         StylePickerWidget::render();

        //ImGui::ShowDemoWindow();

        // =====================================================================
        // Rendering
        ImGui::Render();
        const float clear_color_with_alpha[4] = { clear_color.x * clear_color.w, clear_color.y * clear_color.w, clear_color.z * clear_color.w, clear_color.w };
        g_pd3dDeviceContext->OMSetRenderTargets(1, &g_mainRenderTargetView, NULL);
        g_pd3dDeviceContext->ClearRenderTargetView(g_mainRenderTargetView, clear_color_with_alpha);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());

        //g_pSwapChain->Present(1, 0); // Present with vsync
        //g_pSwapChain->Present(0, 0); // Present without vsync
        static UINT presentFlags = 0;
        if (g_pSwapChain->Present(1, presentFlags) == DXGI_STATUS_OCCLUDED) {
            presentFlags = DXGI_PRESENT_TEST;
            Sleep(4);
        }
        else {
            presentFlags = 0;
        }
    }

    // Cleanup
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImPlot::DestroyContext();
    ImGui::DestroyContext();

    // Make sure all pads completely removed
    GamepadClient::instance.disconnectAllGamepads();

    StopInputHooks();

    CleanupDeviceD3D();
    ::DestroyWindow(hwnd);
    ::UnregisterClass(wc.lpszClassName, wc.hInstance);

    // Unregister Hotkeys
    for (int i = 0; i < Config::cfg.hotkeys.keys.size(); i++) {
		UnregisterHotKey(hwnd, i);
	}

    return 0;
}

// Helper functions

bool StartInputHooks()
{
    if (g_hookThread != NULL) {
        return true;
    }

    g_hookReadyEvent = CreateEvent(NULL, TRUE, FALSE, NULL);
    if (g_hookReadyEvent == NULL) {
        return false;
    }

    g_hookThread = CreateThread(NULL, 0, InputHookThreadProc, NULL, 0, &g_hookThreadId);
    if (g_hookThread == NULL) {
        CloseHandle(g_hookReadyEvent);
        g_hookReadyEvent = NULL;
        g_hookThreadId = 0;
        return false;
    }

    const DWORD waitResult = WaitForSingleObject(g_hookReadyEvent, 5000);
    CloseHandle(g_hookReadyEvent);
    g_hookReadyEvent = NULL;

    if (waitResult != WAIT_OBJECT_0 || g_keyboardHook == NULL || g_mouseHook == NULL) {
        StopInputHooks();
        return false;
    }

    return true;
}

void StopInputHooks()
{
    if (g_hookThreadId != 0) {
        PostThreadMessage(g_hookThreadId, WM_QUIT, 0, 0);
    }

    if (g_hookThread != NULL) {
        WaitForSingleObject(g_hookThread, 2000);
        CloseHandle(g_hookThread);
        g_hookThread = NULL;
    }

    g_hookThreadId = 0;

    if (g_keyboardHook != NULL) {
        UnhookWindowsHookEx(g_keyboardHook);
        g_keyboardHook = NULL;
    }

    if (g_mouseHook != NULL) {
        UnhookWindowsHookEx(g_mouseHook);
        g_mouseHook = NULL;
    }
}

void ApplyWindowDpiScale(HWND hWnd)
{
    if (hWnd == NULL || ImGui::GetCurrentContext() == nullptr) {
        return;
    }

    const float dpiScale = ImGui_ImplWin32_GetDpiScaleForHwnd(hWnd);
    if (dpiScale <= 0.0f) {
        return;
    }

    g_uiScale = dpiScale;

    ImGuiIO& io = ImGui::GetIO();
    io.FontGlobalScale = g_uiScale;

    ThemeController::getInstance().setUiScale(g_uiScale);
}

DWORD WINAPI InputHookThreadProc(LPVOID)
{
    MSG msg;
    PeekMessage(&msg, NULL, WM_USER, WM_USER, PM_NOREMOVE);

    const HMODULE module = GetModuleHandle(NULL);
    g_keyboardHook = SetWindowsHookEx(WH_KEYBOARD_LL, LowLevelKeyboardProc, module, 0);
    g_mouseHook = SetWindowsHookEx(WH_MOUSE_LL, LowLevelMouseProc, module, 0);

    if (g_hookReadyEvent != NULL) {
        SetEvent(g_hookReadyEvent);
    }

    while (GetMessage(&msg, NULL, 0, 0) > 0) {
    }

    if (g_keyboardHook != NULL) {
        UnhookWindowsHookEx(g_keyboardHook);
        g_keyboardHook = NULL;
    }

    if (g_mouseHook != NULL) {
        UnhookWindowsHookEx(g_mouseHook);
        g_mouseHook = NULL;
    }

    return 0;
}

bool CreateDeviceD3D(HWND hWnd)
{
    // Setup swap chain
    DXGI_SWAP_CHAIN_DESC sd;
    ZeroMemory(&sd, sizeof(sd));
    sd.BufferCount = 2;
    sd.BufferDesc.Width = 0;
    sd.BufferDesc.Height = 0;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferDesc.RefreshRate.Numerator = 60;
    sd.BufferDesc.RefreshRate.Denominator = 1;
    sd.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hWnd;
    sd.SampleDesc.Count = 1;
    sd.SampleDesc.Quality = 0;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    UINT createDeviceFlags = 0;
    //createDeviceFlags |= D3D11_CREATE_DEVICE_DEBUG;
    D3D_FEATURE_LEVEL featureLevel;
    const D3D_FEATURE_LEVEL featureLevelArray[2] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0, };
    if (D3D11CreateDeviceAndSwapChain(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, createDeviceFlags, featureLevelArray, 2, D3D11_SDK_VERSION, &sd, &g_pSwapChain, &g_pd3dDevice, &featureLevel, &g_pd3dDeviceContext) != S_OK)
        return false;

    CreateRenderTarget();
    return true;
}

void CleanupDeviceD3D()
{
    CleanupRenderTarget();
    if (g_pSwapChain) { g_pSwapChain->Release(); g_pSwapChain = NULL; }
    if (g_pd3dDeviceContext) { g_pd3dDeviceContext->Release(); g_pd3dDeviceContext = NULL; }
    if (g_pd3dDevice) { g_pd3dDevice->Release(); g_pd3dDevice = NULL; }
}

void CreateRenderTarget()
{
    ID3D11Texture2D* pBackBuffer;
    g_pSwapChain->GetBuffer(0, IID_PPV_ARGS(&pBackBuffer));
    g_pd3dDevice->CreateRenderTargetView(pBackBuffer, NULL, &g_mainRenderTargetView);
    pBackBuffer->Release();
}

void CleanupRenderTarget()
{
    if (g_mainRenderTargetView) { g_mainRenderTargetView->Release(); g_mainRenderTargetView = NULL; }
}

// Forward declare message handler from imgui_impl_win32.cpp
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

// Win32 message handler
LRESULT WINAPI WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam))
        return true;
    switch (msg)
    {
    case WM_MOVE:
        if (g_hosting.mainWindow == hWnd) {
            PersistWindowRect(hWnd, /*savePosition=*/true, /*saveSize=*/false);
        }
        break;
    case WM_SIZE:
        if (wParam == SIZE_MINIMIZED) {
            return 0; // Don't resize or persist while minimized.
        }

        if (g_pd3dDevice != NULL)
        {
            CleanupRenderTarget();
            g_pSwapChain->ResizeBuffers(0, (UINT)LOWORD(lParam), (UINT)HIWORD(lParam), DXGI_FORMAT_UNKNOWN, 0);
            CreateRenderTarget();
        }

        if (g_hosting.mainWindow == hWnd && (wParam == SIZE_RESTORED || wParam == SIZE_MAXIMIZED)) {
            PersistWindowRect(hWnd, /*savePosition=*/true, /*saveSize=*/true);
        }
        return 0;
    case WM_DPICHANGED:
        if (lParam != 0) {
            const RECT* suggestedRect = reinterpret_cast<RECT*>(lParam);
            ::SetWindowPos(
                hWnd, NULL,
                suggestedRect->left, suggestedRect->top,
                suggestedRect->right - suggestedRect->left,
                suggestedRect->bottom - suggestedRect->top,
                SWP_NOZORDER | SWP_NOACTIVATE
            );
        }

        ApplyWindowDpiScale(hWnd);
        return 0;
    case WM_ACTIVATEAPP:
        if (g_hosting.mainWindow == hWnd && wParam == TRUE) {
            // If taskbar activated us while minimized/hidden, force a restore + foreground.
            if (IsIconic(hWnd) || !IsWindowVisible(hWnd)) {
                ShowWindow(hWnd, SW_RESTORE);
                SetForegroundWindow(hWnd);
                UpdateWindow(hWnd);
            }
        }
        break;
    case WM_SYSCOMMAND:
        if ((wParam & 0xfff0) == SC_KEYMENU) // Disable ALT application menu
            return 0;
        break;
    case WM_QUIT:
    case WM_DESTROY:
        g_hosting.release();
        RECT windowRect;
        /*if (GetWindowRect(hWnd, &windowRect))
        {
            Config::cfg.video.windowX = windowRect.left;
            Config::cfg.video.windowY = windowRect.top;
            Config::cfg.video.windowW = windowRect.right - windowRect.left;
            Config::cfg.video.windowH = windowRect.bottom - windowRect.top;
            Config::cfg.Save();
        }*/
        Config::cfg.Save();
        Sleep(1000);
        ::PostQuitMessage(0);
        return 0;
    }
    return ::DefWindowProc(hWnd, msg, wParam, lParam);
}

LRESULT CALLBACK LowLevelKeyboardProc(int nCode, WPARAM wParam, LPARAM lParam)
{
    if (nCode == HC_ACTION && g_hosting.isRunning()) {
        const KBDLLHOOKSTRUCT* keyboard = reinterpret_cast<KBDLLHOOKSTRUCT*>(lParam);
        if (keyboard != nullptr &&
            (keyboard->flags & LLKHF_INJECTED) == 0 &&
            (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN || wParam == WM_KEYUP || wParam == WM_SYSKEYUP)) {
            InputControlService::instance().noteHostPhysicalInput();
        }
    }

    return CallNextHookEx(g_keyboardHook, nCode, wParam, lParam);
}

LRESULT CALLBACK LowLevelMouseProc(int nCode, WPARAM wParam, LPARAM lParam)
{
    static ULONGLONG lastHostMoveNote = 0;
    static const ULONGLONG HOST_MOVE_NOTE_INTERVAL_MS = 8;

    if (nCode == HC_ACTION && g_hosting.isRunning()) {
        const MSLLHOOKSTRUCT* mouse = reinterpret_cast<MSLLHOOKSTRUCT*>(lParam);
        if (mouse != nullptr && (mouse->flags & LLMHF_INJECTED) == 0) {
            switch (wParam) {
            case WM_MOUSEMOVE:
            {
                const ULONGLONG now = GetTickCount64();
                if (now - lastHostMoveNote >= HOST_MOVE_NOTE_INTERVAL_MS) {
                    lastHostMoveNote = now;
                    InputControlService::instance().noteHostPhysicalInput();
                }
                break;
            }
            case WM_LBUTTONDOWN:
            case WM_LBUTTONUP:
            case WM_RBUTTONDOWN:
            case WM_RBUTTONUP:
            case WM_MBUTTONDOWN:
            case WM_MBUTTONUP:
            case WM_XBUTTONDOWN:
            case WM_XBUTTONUP:
            case WM_MOUSEWHEEL:
            case WM_MOUSEHWHEEL:
                InputControlService::instance().noteHostPhysicalInput();
                break;
            default:
                break;
            }
        }
    }

    return CallNextHookEx(g_mouseHook, nCode, wParam, lParam);
}
