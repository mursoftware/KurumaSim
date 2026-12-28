
#include "Pch.h"
#include "Main.h"
#include "GameManager.h"
#include "InputManager.h"

#include <atomic>
#include <shellapi.h>
#include "GameScene.h"
#include "Model.h"
#pragma comment(lib, "shell32.lib")

struct TelemetryOptions
{
    std::wstring path;
    int seconds = 75;
    int hz = 60;
    int physicsHz = 600;
    bool automatic = false;
    int assists = 7;
    int profile = 0;
    int throttlePercent = 100;
    bool rivals = false;
    GameScene::TrafficTest trafficTest = GameScene::TrafficTest::Normal;

    bool Parse(int argc, wchar_t** argv)
    {
        for (int i = 1; i < argc; i += 2)
        {
            if (i + 1 >= argc) return false;
            const std::wstring key = argv[i];
            if (key == L"--telemetry")
            {
                path = argv[i + 1];
                continue;
            }
            if (key == L"--rivals")
            {
                const std::wstring mode = argv[i + 1];
                if (mode != L"on" && mode != L"off") return false;
                rivals = mode == L"on";
                continue;
            }
            if (key == L"--traffic-test")
            {
                const std::wstring mode = argv[i + 1];
                if (mode == L"normal") trafficTest = GameScene::TrafficTest::Normal;
                else if (mode == L"brake-check") trafficTest = GameScene::TrafficTest::BrakeCheck;
                else if (mode == L"late-brake-check") trafficTest = GameScene::TrafficTest::LateBrakeCheck;
                else if (mode == L"rejoin") trafficTest = GameScene::TrafficTest::Rejoin;
				else if (mode == L"pass-check") trafficTest = GameScene::TrafficTest::PassCheck;
                else return false;
                continue;
            }
            if (key == L"--transmission")
            {
                const std::wstring mode = argv[i + 1];
                if (mode != L"at" && mode != L"mt") return false;
                automatic = mode == L"at";
                continue;
            }
            if (key == L"--assists")
            {
                const std::wstring mode = argv[i + 1];
                if (mode == L"all") assists = 7;
                else if (mode == L"off") assists = 0;
                else if (mode == L"abs") assists = 1;
                else if (mode == L"tcs") assists = 2;
                else if (mode == L"esc") assists = 4;
                else return false;
                continue;
            }
            if (key == L"--profile")
            {
                const std::wstring mode = argv[i + 1];
                if (mode == L"normal") profile = 0;
                else if (mode == L"gentle") profile = 1;
                else if (mode == L"straight") profile = 2;
                else if (mode == L"capped") profile = 3;
                else if (mode == L"slow") profile = 4;
                else if (mode == L"straight-full") profile = 5;
                else return false;
                continue;
            }
            wchar_t* end = nullptr;
            const long value = wcstol(argv[i + 1], &end, 10);
            if (key == L"--throttle-cap")
            {
                if (end == argv[i + 1] || *end || value < 0 || value > 100) return false;
                throttlePercent = static_cast<int>(value);
                continue;
            }
            if (*end || value < 1 || value > 3600) return false;
            if (key == L"--seconds") seconds = value;
            else if (key == L"--hz" && 600 % value == 0) hz = value;
            else if (key == L"--physics-hz" && (value == 300 || value == 600)) physicsHz = value;
            else return false;
        }
        return (argc == 1 || !path.empty()) && physicsHz % hz == 0
            && (trafficTest == GameScene::TrafficTest::Normal || rivals);
    }
};



#define APP_NAME "KurumaSimulator  [F1]DebugWindow  [F11]FullScreen"
#define CLASS_NAME "KurumaSimulator"




const wchar_t* capturePath{};
int captureView{};
HINSTANCE   g_Instance{};
HWND        g_Window{};
bool        g_FullWindow{};
int         g_WindowWidth{};
int         g_WindowHeight{};
static std::atomic<bool> g_RestartRequested{false};

HWND GetWindow()
{
    return g_Window;
}

void RequestRestart()
{
    g_RestartRequested.store(true);
    PostMessage(g_Window, WM_CLOSE, 0, 0);
}

static bool RestartApplication()
{
    std::wstring executable(32768, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, &executable[0], static_cast<DWORD>(executable.size()));
    if (length == 0 || length >= executable.size())
        return false;

    std::wstring commandLine = GetCommandLineW();
    STARTUPINFOW startupInfo{};
    startupInfo.cb = sizeof(startupInfo);
    PROCESS_INFORMATION processInfo{};
    if (!CreateProcessW(executable.c_str(), &commandLine[0], nullptr, nullptr, FALSE, 0,
        nullptr, nullptr, &startupInfo, &processInfo))
        return false;

    CloseHandle(processInfo.hThread);
    CloseHandle(processInfo.hProcess);
    return true;
}

LRESULT CALLBACK    WndProc(HWND, UINT, WPARAM, LPARAM);
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);





int APIENTRY wWinMain(  _In_ HINSTANCE hInstance,
                        _In_opt_ HINSTANCE hPrevInstance,
                        _In_ LPWSTR    lpCmdLine,
                        _In_ int       nCmdShow)
{

    UNREFERENCED_PARAMETER(hPrevInstance);
    UNREFERENCED_PARAMETER(lpCmdLine);


    TelemetryOptions telemetry;
    int argc = 0;
    auto argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return 2;
    if (argc == 3 && wcscmp(argv[1], L"--generate-car-lods") == 0)
    {
        BOOL usedDefault = FALSE;
        const int length = WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS, argv[2], -1,
            nullptr, 0, nullptr, &usedDefault);
        std::string source(length > 0 ? length : 0, '\0');
        const bool converted = length > 0 && !usedDefault
            && WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS, argv[2], -1,
                &source[0], length, nullptr, &usedDefault) > 0 && !usedDefault;
        LocalFree(argv);
        if (!converted) return 2;
        source.pop_back();
        return Model::EnsureCarLods(source) ? 0 : 1;
    }
    const bool valid = telemetry.Parse(argc, argv);
    LocalFree(argv);
    if (!valid) return 2;

    static wchar_t path[32768];
    DWORD count = GetEnvironmentVariableW(L"KURUMA_CAPTURE", path, _countof(path));
    if (count && count < _countof(path))
    {
        if (!telemetry.path.empty()) return 2;
        capturePath = path;
        wchar_t view[8]{};
        GetEnvironmentVariableW(L"KURUMA_VIEW", view, _countof(view));
        captureView = _wtoi(view) - 1;
        if (captureView < 0 || captureView >= 8) return 2;
    }
    g_Instance = hInstance;
    g_FullWindow = false;


    int windowWidth{}, windowHeight{};
    {
        std::string path;
        path = ".\\Setting.ini";

        windowWidth = GetPrivateProfileInt("WINDOW", "WIDTH", 0, path.c_str());
        windowHeight = GetPrivateProfileInt("WINDOW", "HEIGHT", 0, path.c_str());

    }


    {
        WNDCLASSEX wcex{};
        wcex.cbSize = sizeof(WNDCLASSEX);
        wcex.style = 0;
        wcex.lpfnWndProc = WndProc;
        wcex.cbClsExtra = 0;
        wcex.cbWndExtra = 0;
        wcex.hInstance = g_Instance;
        wcex.hIcon = nullptr;
        wcex.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wcex.hbrBackground = nullptr;
        wcex.lpszMenuName = nullptr;
        wcex.lpszClassName = CLASS_NAME;
        wcex.hIconSm = nullptr;

        RegisterClassEx(&wcex);


        RECT rc = { 0, 0, (LONG)windowWidth, (LONG)windowHeight };
        AdjustWindowRect(&rc, WS_OVERLAPPEDWINDOW, FALSE);

        g_WindowWidth = rc.right - rc.left;
        g_WindowHeight = rc.bottom - rc.top;

        g_Window = CreateWindow(CLASS_NAME, APP_NAME, WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
            rc.right - rc.left, rc.bottom - rc.top, nullptr, nullptr, g_Instance, nullptr);
    }





    {


        if (!telemetry.path.empty())
        {
            GameManager simulation(true);
            return simulation.SetScene<GameScene>(false, telemetry.rivals)->RunTelemetry(
                telemetry.path.c_str(), telemetry.seconds, telemetry.hz, telemetry.automatic,
                telemetry.assists, telemetry.profile, telemetry.throttlePercent, telemetry.physicsHz, telemetry.trafficTest);
        }
        GameManager gameManager;

        if (!capturePath) ShowWindow(g_Window, SW_SHOW);




        MSG msg{};
        while (GetMessage(&msg, nullptr, 0, 0) > 0)
        {
            InputManager::GetInstance()->CaptureKeyboardState();
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }
    }



    if (g_RestartRequested.load())
    {
        if (IsWindow(g_Window))
            DestroyWindow(g_Window);
        if (!RestartApplication())
        {
            MessageBoxW(nullptr, L"The GPU setting was saved. Start KurumaSimulator again to apply it.",
                L"KurumaSimulator could not restart", MB_OK | MB_ICONERROR);
            return 1;
        }
    }

    return 0;
}






void ChangeFullWindow()
{
    g_FullWindow = !g_FullWindow;

    if (g_FullWindow)
    {
        SetWindowLong(g_Window, GWL_STYLE, WS_POPUP);
        ShowWindow(g_Window, SW_MAXIMIZE);
    }
    else
    {
        SetWindowLong(g_Window, GWL_STYLE, WS_OVERLAPPEDWINDOW);

        SetWindowPos(g_Window, NULL, 0, 0, g_WindowWidth, g_WindowHeight, (SWP_NOMOVE | SWP_NOZORDER | SWP_FRAMECHANGED));
        ShowWindow(g_Window, SW_NORMAL);
    }

    //SetWindowPos(g_Window, NULL, 0, 0, 0, 0, (SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED));
}



LRESULT CALLBACK WndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    if (message == WM_LBUTTONDOWN || message == WM_LBUTTONDBLCLK)
    {
        if (InputManager* input = InputManager::GetInstance())
            input->QueueLeftClick({ static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam)) });
    }

    if (ImGui_ImplWin32_WndProcHandler(hWnd, message, wParam, lParam))
        return true;

    switch (message)
    {

    case WM_DESTROY:
        PostQuitMessage(0);
        break;

    case WM_KEYDOWN:
        switch (wParam)
        {
        case VK_ESCAPE:
            DestroyWindow(hWnd);
            break;
        case VK_F11:
            ChangeFullWindow();
            break;
        }
        break;

    default:
        return DefWindowProc(hWnd, message, wParam, lParam);

    }

    return 0;
}
