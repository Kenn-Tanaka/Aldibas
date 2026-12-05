#include "io/SvgImport.h"
#include "io/WicImageIO.h"
#include "ui/SvgImportDialog.h"
#include "core/BackgroundJob.h"
#include <algorithm>
#include <objbase.h>
#include <windowsx.h>
#include <fstream>
#include <cstdio>
#include <thread>

using namespace aldibas;
namespace {
void require(bool condition,const char* reason) {
    if(!condition) throw std::runtime_error(reason);
}
void writeSvg(const std::filesystem::path& path,std::string_view contents) {
    std::ofstream output(path,std::ios::binary);
    output.write(contents.data(),std::streamsize(contents.size()));
    require(bool(output),"could not write SVG fixture");
}
void checkSvg(const std::filesystem::path& path) {
    writeSvg(path,R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 30 10">
        <rect width="10" height="10" fill="#ffffff"/>
        <rect x="20" width="10" height="10" fill="#ffffff"/>
        <rect x="22" y="2" width="5" height="5" fill="#ff0000" opacity="0.5"/>
    </svg>)");
    const auto source=readSvg(path);
    require(source.width==30 && source.height==10,"viewBox dimensions");
    bool oversizeRejected=false;
    try { renderSvg(source,SvgMaxEdge+1,20); }
    catch(const std::invalid_argument&) { oversizeRejected=true; }
    require(oversizeRejected,"SVG dimensions exceeded the output limit");
    const auto image=renderSvg(source,60,20);
    const auto* row=image.buffer.row(5);
    require(row[4*5+3]==255 && row[4*30+3]==0 && row[4*45+3]==255,"SVG raster or transparency");
    for(const int tolerance:{0,100}) {
        const auto keyed=removeSvgBackground(image,5,5,tolerance);
        require(keyed.buffer.width==60 && keyed.buffer.height==20,"background removal changed dimensions");
        require(keyed.buffer.row(5)[4*5+3]==0,"background remains opaque");
        require(keyed.buffer.row(5)[4*45+3]==255,"background selection crossed transparent barrier");
    }
    require(image.buffer.row(5)[4*5+3]==255,"background removal mutated source");
    writeSvg(path,R"(<svg xmlns="http://www.w3.org/2000/svg" width="1in" height="12pt">
        <rect width="96" height="16" fill="#ff0000" opacity="0.5"/>
    </svg>)");
    const auto half=renderSvg(readSvg(path),96,16);
    const auto* red=half.buffer.row(5)+40;
    require(red[0]==0 && red[1]==0 && red[2]==255 && red[3]>=127 && red[3]<=128,"straight alpha conversion");
    writeSvg(path,R"svg(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 40 20">
        <defs>
            <linearGradient id="ramp">
                <stop offset="0" stop-color="#ff0000"/>
                <stop offset="1" stop-color="#0000ff"/>
            </linearGradient>
            <clipPath id="left"><path d="M 0,0 H 30 V 20 H 0 Z"/></clipPath>
            <clipPath id="right"><path d="M 30,0 H 40 V 20 H 30 Z"/></clipPath>
        </defs>
        <rect width="40" height="20" fill="url(#ramp)" clip-path="url(#left)"/>
    </svg>)svg");
    const auto icon=renderSvg(readSvg(path),80,40);
    const auto* gradient=icon.buffer.row(20);
    require(gradient[4*5+2]>gradient[4*5] && gradient[4*50]>gradient[4*50+2] &&
        gradient[4*50+3]==255 && gradient[4*65+3]==0,"SVG gradient or clip was omitted");
    for(const auto sample:{
#ifndef ALDIBAS_RESVG_TRIAL
        R"(<svg xmlns="http://www.w3.org/2000/svg"><rect/><text>missing</text></svg>)",
#else
        R"svg(<svg xmlns="http://www.w3.org/2000/svg"><text onclick="alert(1)">text</text></svg>)svg",
        R"svg(<svg xmlns="http://www.w3.org/2000/svg" style="background-image:url(other.svg)"><text>text</text></svg>)svg",
        R"(<svg xmlns="http://www.w3.org/2000/svg"><image href="other.svg"/></svg>)",
        R"svg(<svg xmlns="http://www.w3.org/2000/svg"><path d="M1 1 L5 5" marker-end="url(#missing)"/></svg>)svg",
        R"svg(<svg xmlns="http://www.w3.org/2000/svg"><path id="shape" d="M1 1 L5 5" filter="url(#shape)"/></svg>)svg",
        R"svg(<svg xmlns="http://www.w3.org/2000/svg"><text id="duplicate">A</text><text id="duplicate">B</text></svg>)svg",
#endif
        R"svg(<svg xmlns="http://www.w3.org/2000/svg"><rect fill="url(https://example.test/p.svg#p)"/></svg>)svg",
        R"svg(<svg xmlns="http://www.w3.org/2000/svg"><defs><clipPath id="cycle"><rect clip-path="url(#cycle)"/></clipPath></defs></svg>)svg",
        R"(< !DOCTYPE svg><svg xmlns="http://www.w3.org/2000/svg"/>)",
        R"(<!DOCTYPE svg [<!ENTITY x "test">]><svg xmlns="http://www.w3.org/2000/svg"/>)"}) {
        writeSvg(path,sample);
        bool rejected=false;
        try { readSvg(path); } catch(const std::exception&) { rejected=true; }
        require(rejected,"unsupported SVG accepted");
    }
}

enum class DialogAction { Commit, CancelBackground, CancelDrawing };
struct DialogDriver {
    HWND owner{};
    DialogAction action{DialogAction::Commit};
    bool selected{},timedOut{},activeProgress{},idleProgress{};
    int ticks{};
};
DialogDriver* driver{};
struct DiagnosticDriver {
    HWND owner{};
    int ticks{};
    bool worker{},opened{},closedDetails{};
    bool verified{};
};
DiagnosticDriver* diagnosticDriver{};

void CALLBACK driveDiagnostics(HWND,UINT,UINT_PTR,DWORD) {
    auto dialog=GetLastActivePopup(diagnosticDriver->owner);
    if(dialog==diagnosticDriver->owner) return;
    if(++diagnosticDriver->ticks>240) {
        PostMessageW(dialog,WM_COMMAND,IDCANCEL,0);
        return;
    }
    if(diagnosticDriver->worker && GetDlgItem(dialog,109)) {
        if(diagnosticDriver->closedDetails) {
            PostMessageW(dialog,WM_COMMAND,IDCANCEL,0);
            return;
        }
        const auto nested=GetLastActivePopup(dialog);
        if(nested!=dialog) dialog=nested;
        else {
            if(!diagnosticDriver->opened && IsWindowEnabled(GetDlgItem(dialog,109))) {
                diagnosticDriver->opened=true;
                PostMessageW(dialog,WM_COMMAND,MAKEWPARAM(109,BN_CLICKED),0);
            }
            return;
        }
    }
    const auto detail=GetDlgItem(dialog,101);
    if(!detail) return;
    std::wstring text(size_t(GetWindowTextLengthW(detail))+1,L'\0');
    if(detail) GetWindowTextW(detail,text.data(),int(text.size()));
    diagnosticDriver->verified=diagnosticDriver->worker ?
        text.find(L"Error during path parsing")!=text.npos && text.find(L"broken-path")!=text.npos :
        text.find(L"<image>")!=text.npos && text.find(L"ID=画像")!=text.npos &&
        text.find(L"<foreignObject>")!=text.npos && text.find(L"行 2")!=text.npos && text.find(L"行 3")!=text.npos;
    diagnosticDriver->closedDetails=true;
    PostMessageW(dialog,WM_COMMAND,IDOK,0);
}

void checkDiagnosticDialog(const std::filesystem::path& path,bool worker=false) {
    const auto svg=worker ? R"(<svg xmlns="http://www.w3.org/2000/svg" width="20" height="10" font-family="Meiryo">
<rect width="10" height="10" fill="red"/>
<path id="broken-path" d="M 10 3 Q"/>
</svg>)" : R"(<svg xmlns="http://www.w3.org/2000/svg" width="20" height="10">
<image id="画像"/>
<foreignObject id="foreign"/>
</svg>)";
    writeSvg(path,svg);
    DiagnosticDriver test;
    test.worker=worker;
    test.owner=CreateWindowExW(0,L"STATIC",L"",WS_POPUP,0,0,400,300,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    require(test.owner!=nullptr,"SVG diagnostics owner");
    diagnosticDriver=&test;
    const auto timer=SetTimer(nullptr,0,25,driveDiagnostics);
    require(timer!=0,"SVG diagnostic timer");
    const auto image=importSvg(test.owner,path);
    KillTimer(nullptr,timer);
    DestroyWindow(test.owner);
    diagnosticDriver=nullptr;
    require(test.verified && !image,"SVG diagnosis did not show all elements or opened an incomplete image");
}
void CALLBACK driveImport(HWND,UINT,UINT_PTR,DWORD) {
    const auto dlg=GetLastActivePopup(driver->owner);
    if(dlg==driver->owner || !GetDlgItem(dlg,106)) return;
    if(++driver->ticks>250) {
        driver->timedOut=true;
        PostMessageW(dlg,WM_COMMAND,IDCANCEL,0);
        return;
    }
    if(!IsWindowEnabled(GetDlgItem(dlg,IDOK))) return;
    const auto progress=GetDlgItem(dlg,108);
    driver->idleProgress=progress && !(GetWindowLongPtrW(progress,GWL_STYLE)&WS_VISIBLE);
    if(driver->selected) {
        PostMessageW(dlg,WM_COMMAND,IDOK,0);
        return;
    }
    if(driver->action==DialogAction::CancelDrawing) {
        SetDlgItemInt(dlg,101,60,FALSE);
        SendMessageW(dlg,WM_TIMER,2,0);
    } else {
        const auto preview=GetDlgItem(dlg,106);
        RECT rect{};
        GetClientRect(preview,&rect);
        CheckDlgButton(dlg,104,BST_CHECKED);
        SendMessageW(dlg,WM_COMMAND,MAKEWPARAM(104,BN_CLICKED),0);
        SendMessageW(preview,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(rect.right/6,rect.bottom/2));
    }
    driver->selected=true;
    wchar_t caption[16]{};
    GetDlgItemTextW(dlg,IDCANCEL,caption,16);
    driver->activeProgress=progress && (GetWindowLongPtrW(progress,GWL_STYLE)&WS_VISIBLE) &&
        std::wstring_view(caption)==L"中止" && !IsWindowEnabled(GetDlgItem(dlg,IDOK));
    if(driver->action!=DialogAction::Commit) SendMessageW(dlg,WM_COMMAND,IDCANCEL,0);
}
void checkDialog(const std::filesystem::path& path,DialogAction action,bool extended=false) {
    const std::string original=R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 30 10")" +
        std::string(extended?R"( font-family="Meiryo">)":">") + R"(
        <rect width="10" height="10" fill="white"/>
        <rect x="20" width="10" height="10" fill="white"/>
    </svg>)";
    writeSvg(path,original);
    DialogDriver test;
    test.action=action;
    test.owner=CreateWindowExW(0,L"STATIC",L"",WS_POPUP,0,0,400,300,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    require(test.owner!=nullptr,"SVG dialog owner");
    driver=&test;
    const auto timer=SetTimer(nullptr,0,25,driveImport);
    require(timer!=0,"SVG dialog timer");
    const auto output=importSvg(test.owner,path);
    KillTimer(nullptr,timer);
    DestroyWindow(test.owner);
    driver=nullptr;
    require(!test.timedOut && test.selected && test.activeProgress && test.idleProgress,
        "SVG dialog progress did not follow the operation");
    std::ifstream input(path,std::ios::binary);
    require(std::string(std::istreambuf_iterator<char>(input),{})==original,"SVG input changed");
    if(action!=DialogAction::Commit) {
        require(!output,"cancelled SVG import returned an image");
        return;
    }
    require(output.has_value(),"SVG dialog did not commit");
    require(output->buffer.row(5)[4*5+3]==0 && output->buffer.row(5)[4*25+3]==255,
        "SVG dialog did not apply selected background");
    WicImageIO io;
    const auto saved=path.parent_path()/L"output.png";
    io.save(saved,*output);
    const auto decoded=io.load(saved);
    require(decoded.hasAlpha && decoded.buffer.width==30 && decoded.buffer.height==10 &&
        decoded.buffer.pixels==output->buffer.pixels,"imported SVG PNG did not round trip");
}

#ifdef ALDIBAS_RESVG_TRIAL
void checkExtendedComposition(const std::filesystem::path& path) {
    writeSvg(path,R"(<svg xmlns="http://www.w3.org/2000/svg" width="20" height="10" font-family="Meiryo">
        <rect width="10" height="10" fill="#ff0000" opacity="0.5"/>
    </svg>)");
    const auto transparent=renderSvg(readSvg(path),20,10);
    const auto* row=transparent.buffer.row(5);
    require(row[2]==255 && row[3]>=127 && row[3]<=128 && row[4*15+3]==0,
        "resvg straight alpha or channel order");
    writeSvg(path,R"(<svg xmlns="http://www.w3.org/2000/svg" width="20" height="10" style="background-color:#ffffff">
        <rect width="10" height="10" fill="#ff0000" opacity="0.5"/>
    </svg>)");
    const auto white=renderSvg(readSvg(path),20,10);
    row=white.buffer.row(5);
    require(row[2]==255 && row[3]==255 && row[0]>=127 && row[0]<=128 &&
        row[4*15]==255 && row[4*15+3]==255,"resvg SVG root background");
}

void checkIncompleteSvg(const std::filesystem::path& path) {
    writeSvg(path,R"(<svg xmlns="http://www.w3.org/2000/svg" width="20" height="10" font-family="Meiryo">
        <rect width="10" height="10" fill="#ff0000"/>
        <path d="M 10 3 Q" fill="#0000ff"/>
    </svg>)");
    bool diagnosed=false;
    try { renderSvg(readSvg(path),20,10); }
    catch(const SvgDiagnosticError& error) {
        diagnosed=std::string_view(error.what())=="SVGの一部を解釈できないため、取り込めません。" &&
            error.details().find("Error during path parsing")!=std::string::npos;
    }
    require(diagnosed,"resvg silently accepted an SVG with an incomplete path");
}

void checkExtendedStructure(const std::filesystem::path& path) {
    constexpr std::string_view root=R"(<svg xmlns="http://www.w3.org/2000/svg" width="100" height="60" font-family="Meiryo">)";
    for(const auto body:{
        R"(<rect width="25" height="25"><path d="M35 4 H90 V40 H35Z"/></rect>)",
        R"(<tspan x="40" y="25">Text</tspan>)",
        R"(<feDropShadow dx="5" dy="5" stdDeviation="2"/>)",
        R"(<stop offset="0" stop-color="blue"/>)",
        R"(<text x="40" y="25"><rect width="25" height="25"/></text>)",
        R"(<title><path d="M35 4 H90 V40 H35Z"/></title>)",
        R"(<g>Text directly under a group</g>)",
        R"(<![CDATA[Text directly under the root]]>)",
    }) {
        writeSvg(path,std::string(root)+body+"</svg>");
        bool diagnosed=false;
        try { readSvg(path); }
        catch(const std::runtime_error& error) {
            diagnosed=std::string_view(error.what())=="SVGに対応外の要素や文字の配置があります。";
        }
        require(diagnosed,"SVG passed a silently omitted element placement");
    }
    writeSvg(path,std::string(root)+R"svg(
        <defs><marker id="a"><path d="M1 1 L5 5" marker-end="url(#b)"/></marker>
        <marker id="b"><path d="M1 1 L5 5" marker-end="url(#a)"/></marker></defs>
        <path d="M5 5 L30 30" marker-end="url(#a)"/>
    </svg>)svg");
    bool recursiveMarker=false;
    try { readSvg(path); }
    catch(const std::runtime_error& error) {
        recursiveMarker=std::string_view(error.what())=="SVGのマーカー内でマーカーを参照できません。";
    }
    require(recursiveMarker,"recursive marker references accepted");

    writeSvg(path,std::string(root)+R"svg(
        <defs>
            <filter id="shadow" filterUnits="userSpaceOnUse" x="0" y="0" width="50" height="32">
                <feDropShadow dx="14" dy="0" stdDeviation="1"/>
            </filter>
            <marker id="end" markerWidth="8" markerHeight="8" markerUnits="userSpaceOnUse">
                <rect width="8" height="8" fill="blue"/>
            </marker>
        </defs>
        <rect x="5" y="5" width="10" height="10" fill="green" filter="url(#shadow)"/>
        <text x="36" y="27" font-size="20"><tspan>SVG</tspan></text>
        <line x1="10" y1="42" x2="60" y2="42" stroke="red" marker-end="url(#end)"/>
        <rect x="80" y="40" width="10" height="10" display="none"/>
    </svg>)svg");
    const auto image=renderSvg(readSvg(path),100,60);
    const auto& pixels=image.buffer;
    const auto* marker=pixels.row(45)+4*63;
    require(marker[0]==255 && marker[3]==255,"SVG marker was omitted");
    require(pixels.row(10)[4*24+3]>50,"SVG drop shadow was omitted");
    bool textVisible=false;
    for(int y=8;y<30;++y)
        for(int x=35;x<90;++x) textVisible|=pixels.row(y)[4*x+3]>0;
    require(textVisible,"SVG nested text was omitted");
    require(pixels.row(45)[4*85+3]==0,"SVG failed to respect display:none");
}

void checkVta(int count,wchar_t** paths) {
    require(count==8,"expected six VTA fixture paths");
    for(int index=2;index<count;++index) {
        const auto source=readSvg(paths[index]);
        require(source.extended,"VTA fixture did not select resvg");
        const int width=int(source.width),height=int(source.height);
        std::string warnings;
        const auto image=renderSvg(source,width,height,{},&warnings);
        require(image.buffer.width==width && image.buffer.height==height,"VTA output dimensions");
        size_t visible{};
        uint8_t minAlpha=255;
        for(int y=0;y<height;++y) {
            const auto* pixel=image.buffer.row(y);
            for(int x=0;x<width;++x,pixel+=4) {
                minAlpha=std::min(minAlpha,pixel[3]);
                if(pixel[3] && std::min({pixel[0],pixel[1],pixel[2]})<220) ++visible;
            }
        }
        require(visible>100,"VTA output was blank");
        std::printf("VTA %d: %d x %d, minimum alpha %u, warning bytes %zu\n",
            index-1,width,height,unsigned(minAlpha),warnings.size());
        if(width==2090 && height==4412) {
            std::stop_source stop;
            std::jthread cancel([&] {
                std::this_thread::sleep_for(std::chrono::milliseconds(250));
                stop.request_stop();
            });
            bool cancelled{};
            try { renderSvg(source,width,height,stop.get_token()); }
            catch(const OperationCancelled&) { cancelled=true; }
            require(cancelled,"in-flight resvg cancellation failed");
        }
    }
}
#endif
}

#ifdef ALDIBAS_RESVG_TRIAL
int wmain(int argc,wchar_t** argv) {
#else
int main() {
#endif
    if(FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED))) return 2;
    int result=1;
    std::filesystem::path path;
    bool owns=false;
    try {
#ifdef ALDIBAS_RESVG_TRIAL
        if(const auto worker=runSvgWorker(argc,argv)) {
            CoUninitialize();
            return *worker;
        }
        if(argc>1 && std::wstring_view(argv[1])==L"--vta-acceptance") {
            checkVta(argc,argv);
            CoUninitialize();
            return 0;
        }
#endif
        path=std::filesystem::temp_directory_path()/(L"aldibas-svg-"+std::to_wstring(GetCurrentProcessId()));
        owns=std::filesystem::create_directory(path);
        require(owns,"test directory already existed");
        checkSvg(path/L"input.svg");
        checkDiagnosticDialog(path/L"input.svg");
        checkDialog(path/L"input.svg",DialogAction::Commit);
        checkDialog(path/L"input.svg",DialogAction::CancelDrawing);
        checkDialog(path/L"input.svg",DialogAction::CancelBackground);
#ifdef ALDIBAS_RESVG_TRIAL
        checkExtendedComposition(path/L"input.svg");
        checkIncompleteSvg(path/L"input.svg");
        checkDiagnosticDialog(path/L"input.svg",true);
        checkExtendedStructure(path/L"input.svg");
        checkDialog(path/L"input.svg",DialogAction::Commit,true);
        checkDialog(path/L"input.svg",DialogAction::CancelDrawing,true);
#endif
        result=0;
    } catch(const std::exception& error) { std::fprintf(stderr,"%s\n",error.what()); }
    if(owns) {
        std::error_code ignored;
        std::filesystem::remove(path/L"input.svg",ignored);
        std::filesystem::remove(path/L"output.png",ignored);
        std::filesystem::remove(path,ignored);
    }
    CoUninitialize();
    return result;
}
