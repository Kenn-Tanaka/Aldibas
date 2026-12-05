#include "ui/MainFrame.h"
#ifdef ALDIBAS_RESVG_TRIAL
#include "io/SvgImport.h"
#endif
#include <shellapi.h>

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(hr)) return 1;
    int argc{};
    auto argv = CommandLineToArgvW(GetCommandLineW(), &argc);
#ifdef ALDIBAS_RESVG_TRIAL
    if(const auto worker=aldibas::runSvgWorker(argc,argv)) {
        if(argv) LocalFree(argv);
        CoUninitialize();
        return *worker;
    }
#endif
    int result{};
    {
        std::filesystem::path settings;
        try{settings=aldibas::appSettingsPath();}
        catch(const std::exception&){MessageBoxW(nullptr,L"設定の保存場所を取得できません。設定保存なしで起動します。",L"Aldibas",MB_OK|MB_ICONWARNING);}
        aldibas::MainFrame frame(std::move(settings));
        result = frame.run(instance, show, argv && argc > 1 ? argv[1] : nullptr);
    }
    if (argv) LocalFree(argv);
    CoUninitialize();
    return result;
}
