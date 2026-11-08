#include "ui/MainFrame.h"
#include "ProfileRegistryFixture.h"
#include "ScreenReadback.h"
#include <cstdio>
#include <cstring>
#include <algorithm>

namespace aldibas {struct MonitorProfileTestAccess {
    static void loader(MainFrame& a,MonitorProfileLoader load,std::shared_ptr<MonitorProfileChanges> changes={}){a.io_=WicImageIO(std::move(load),std::move(changes));}
    static ImageDocument& doc(MainFrame& a){return *a.document_;}
    static void history(MainFrame& a){a.document_->transform(Transform::FlipH);a.document_->undo();a.setSelection({{1,1,5,4},true});a.refresh(true);}
    static View view(MainFrame& a){return a.view_;}
    static SelectionMask selection(MainFrame& a){return a.selectionMask();}
    static ComPtr<ID2D1Bitmap1> tile(MainFrame& a){return a.canvas_.tiles_.begin()->second;}
    static std::array<BYTE,4> gpu(MainFrame& a){
        auto& c=a.canvas_;c.draw(a.canvasWindow_,a.io_,a.document_->image(),a.view_,{});
        auto image=c.tiles_.begin()->second;
        const auto props=D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_CPU_READ|D2D1_BITMAP_OPTIONS_CANNOT_DRAW,image->GetPixelFormat(),96,96);
        ComPtr<ID2D1Bitmap1> cpu;check(c.context_->CreateBitmap(image->GetPixelSize(),nullptr,0,&props,&cpu),"readback create");check(cpu->CopyFromBitmap(nullptr,image.Get(),nullptr),"readback copy");
        D2D1_MAPPED_RECT mapped{};check(cpu->Map(D2D1_MAP_OPTIONS_READ,&mapped),"readback map");const auto result=test::screenSample16(mapped.bits);check(cpu->Unmap(),"readback unmap");return result;
    }
    static std::vector<BYTE> crop(MainFrame& a){
        a.rotatedCrop_=RotatedCrop{{0,0},9,7,0,9,7};
        auto dc=CreateCompatibleDC(nullptr);BITMAPINFO info{};info.bmiHeader={sizeof(BITMAPINFOHEADER),100,-100,1,32,BI_RGB};void* bits{};
        auto bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);auto old=SelectObject(dc,bitmap);
        DRAWITEMSTRUCT item{};item.hDC=dc;item.hwndItem=a.canvasWindow_;item.rcItem={0,0,100,100};a.drawRotatedCropPreview(item);
        SelectObject(dc,old);DeleteObject(bitmap);DeleteDC(dc);return a.cropPreviewPixels_;
    }
};}
using namespace aldibas;
namespace {
MainFrame* app{};HWND frame{};bool passed{};MonitorProfile selected,second;int loads{};
bool watchMode{};int watchStage{},previousLoads{};ULONGLONG deadline{},signaledAt{},maxLatency{};
std::unique_ptr<test::ProfileRegistryFixture> registry;
std::shared_ptr<MonitorProfileChanges> changes;
std::array<BYTE,4> firstGpu{},secondGpu{},firstSwatch{};
std::vector<BYTE> firstCrop;
ComPtr<ID2D1Bitmap1> firstTile,secondTile;
View originalView;SelectionMask originalSelection;std::uint64_t originalRevision{};
std::filesystem::path root,path;std::optional<PngImage> original;
void require(bool value,const char* text){if(!value)throw std::runtime_error(text);}
BOOL CALLBACK find(HWND h,LPARAM){wchar_t text[64]{};GetClassNameW(h,text,64);if(wcscmp(text,L"Aldibas.Frame")==0)frame=h;return TRUE;}
std::array<BYTE,4> swatch(HWND dialog) {
    auto dc=CreateCompatibleDC(nullptr);BITMAPINFO info{};info.bmiHeader={sizeof(BITMAPINFOHEADER),32,-32,1,32,BI_RGB};void* bits{};
    auto bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);auto old=SelectObject(dc,bitmap);
    DRAWITEMSTRUCT item{};item.CtlID=107;item.hDC=dc;item.hwndItem=GetDlgItem(dialog,107);item.rcItem={0,0,32,32};
    SendMessageW(dialog,WM_DRAWITEM,107,reinterpret_cast<LPARAM>(&item));GdiFlush();std::array<BYTE,4> result{};memcpy(result.data(),static_cast<BYTE*>(bits)+(16*32+16)*4,4);
    SelectObject(dc,old);DeleteObject(bitmap);DeleteDC(dc);return result;
}
void signal(int scope){registry->write(scope);previousLoads=loads;signaledAt=GetTickCount64();deadline=signaledAt+2000;}
void driveWatch(UINT_PTR timer) {
    auto& doc=MonitorProfileTestAccess::doc(*app);
    if(watchStage && GetTickCount64()>deadline)throw std::runtime_error("background profile UI timer timeout");
    switch(watchStage) {
    case 0:
        MonitorProfileTestAccess::history(*app);originalRevision=doc.revision();originalView=MonitorProfileTestAccess::view(*app);originalSelection=MonitorProfileTestAccess::selection(*app);
        firstGpu=MonitorProfileTestAccess::gpu(*app);firstTile=MonitorProfileTestAccess::tile(*app);firstCrop=MonitorProfileTestAccess::crop(*app);
        selected=second;signal(0);watchStage=1;return;
    case 1:
        if(MonitorProfileTestAccess::gpu(*app)==firstGpu)return;
        maxLatency=std::max(maxLatency,GetTickCount64()-signaledAt);secondGpu=MonitorProfileTestAccess::gpu(*app);secondTile=MonitorProfileTestAccess::tile(*app);
        require(secondTile!=firstTile && MonitorProfileTestAccess::crop(*app)!=firstCrop,"background ICC left GPU/crop cache stale");
        signal(1);watchStage=2;return;
    case 2:
        if(loads==previousLoads)return;
        require(MonitorProfileTestAccess::gpu(*app)==secondGpu && MonitorProfileTestAccess::tile(*app)==secondTile,"unchanged background ICC rebuilt GPU cache");
        deadline=GetTickCount64()+3000;watchStage=3;return;
    case 3:
        watchStage=4;SendMessageW(frame,WM_COMMAND,915,0);return;
    case 4:{
        auto popup=GetLastActivePopup(frame);require(popup!=frame && !IsWindowEnabled(frame),"paint colors was not modal");
        const int multiplier=doc.image().buffer.depth==16?257:1;
        for(int c=0;c<3;++c)SetDlgItemInt(popup,101+c,(64+c*64)*multiplier,FALSE);
        firstSwatch=swatch(popup);selected={};signal(1);watchStage=5;return;
    }
    case 5:{
        if(loads==previousLoads)return;
        maxLatency=std::max(maxLatency,GetTickCount64()-signaledAt);
        auto popup=GetLastActivePopup(frame);require(popup!=frame && !IsWindowEnabled(frame),"background update closed modal preview");
        require(MonitorProfileTestAccess::gpu(*app)!=secondGpu && swatch(popup)!=firstSwatch,"background update did not reach modal preview/disabled owner");
        watchStage=6;deadline=GetTickCount64()+2000;SendMessageW(popup,WM_COMMAND,IDCANCEL,0);return;
    }
    case 6:{
        require(doc.image().buffer.pixels==original->buffer.pixels && doc.image().icc==original->icc && doc.image().resolution==original->resolution && doc.path()==path && !doc.dirty() && doc.canRedo() && doc.revision()==originalRevision,"background ICC changed native document/history");
        const auto view=MonitorProfileTestAccess::view(*app);require(view.x==originalView.x && view.y==originalView.y && view.scale==originalView.scale && sameSelection(originalSelection,MonitorProfileTestAccess::selection(*app)),"background ICC changed view/selection");
        printf("Background registry/UI timer and modal preview passed, maximum observed latency=%llu ms.\n",maxLatency);
        passed=true;KillTimer(nullptr,timer);DestroyWindow(frame);return;
    }
    }
}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD) {
    EnumThreadWindows(GetCurrentThreadId(),find,0);if(!frame)return;
    try {
        if(watchMode){driveWatch(timer);return;}
        auto& doc=MonitorProfileTestAccess::doc(*app);MonitorProfileTestAccess::history(*app);
        const auto revision=doc.revision();const auto view=MonitorProfileTestAccess::view(*app);const auto selection=MonitorProfileTestAccess::selection(*app);
        const auto before=MonitorProfileTestAccess::gpu(*app);auto tile=MonitorProfileTestAccess::tile(*app);const auto crop=MonitorProfileTestAccess::crop(*app);require(!crop.empty(),"crop preview empty");const int initialLoads=loads;
        selected=second;
        SendMessageW(frame,WM_MOVE,0,0);
        require(MonitorProfileTestAccess::gpu(*app)==before && loads==initialLoads,"same-monitor move reloaded profile");
        SendMessageW(frame,WM_DISPLAYCHANGE,0,0);
        const auto changed=MonitorProfileTestAccess::gpu(*app);require(changed!=before && loads>initialLoads && MonitorProfileTestAccess::tile(*app)!=tile,"monitor change left old GPU cache");
        require(MonitorProfileTestAccess::crop(*app)!=crop,"monitor change left old crop cache");
        auto changedTile=MonitorProfileTestAccess::tile(*app);
        SendMessageW(frame,WM_SETTINGCHANGE,0,0);
        require(MonitorProfileTestAccess::gpu(*app)==changed && MonitorProfileTestAccess::tile(*app)==changedTile,"unchanged ICC rebuilt GPU cache");
        selected={};SendMessageW(frame,WM_SYSCOLORCHANGE,0,0);
        const auto srgb=MonitorProfileTestAccess::gpu(*app);require(srgb!=changed,"no-profile fallback did not invalidate cache");
        selected=second;SendMessageW(frame,WM_ACTIVATE,WA_ACTIVE,0);
        require(MonitorProfileTestAccess::gpu(*app)==changed,"activation did not re-query profile");
        WicImageIO plain;std::array<BYTE,4> expected{};auto standard=plain.exportTileSrgb(*original,{0,0,1,1},true);check(standard->CopyPixels(nullptr,4,4,expected.data()),"legacy sRGB pixel");require(srgb==expected,"fallback GPU differs from sRGB");
        const auto afterView=MonitorProfileTestAccess::view(*app);
        require(doc.image().buffer.pixels==original->buffer.pixels && doc.image().icc==original->icc && doc.image().resolution==original->resolution && doc.image().buffer.depth==original->buffer.depth && doc.image().hasAlpha==original->hasAlpha,"monitor changed native image");
        require(doc.path()==path && !doc.dirty() && doc.canRedo() && doc.revision()==revision,"monitor changed document/history");
        require(view.x==afterView.x && view.y==afterView.y && view.scale==afterView.scale && sameSelection(selection,MonitorProfileTestAccess::selection(*app)),"monitor changed view/selection");
        plain.save(root/L"ui-saved.png",doc.image());require(plain.load(root/L"ui-saved.png").buffer.pixels==original->buffer.pixels,"monitor changed saved pixels");
        puts("GPU profile replacement, OS notifications, crop cache and document protection passed.");passed=true;KillTimer(nullptr,timer);DestroyWindow(frame);
    }catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());KillTimer(nullptr,timer);PostQuitMessage(1);}
}
}
int wmain(int argc,wchar_t** argv) {
    if((argc!=4 && argc!=5) || FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;
    try {
        SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);root=argv[1];path=root/L"ui-source.png";
        selected=loadMonitorProfileFile(root/L"linear.icc");second=loadMonitorProfileFile(root/L"gamma.icc");
        PngImage image{ImageBuffer(9,7,_wtoi(argv[2])),_wtoi(argv[3])!=0,{}};image.resolution=ImageResolution{300,150};
        const int unit=image.buffer.depth/8;for(int y=0;y<7;++y)for(int x=0;x<9;++x){WORD values[]{WORD(32*257),WORD(128*257),WORD(192*257),WORD(image.hasAlpha?32768:65535)};for(int c=0;c<4;++c){const WORD value=unit==1?WORD((unsigned(values[c])+128)/257):values[c];memcpy(image.buffer.row(y)+size_t(x)*image.buffer.pixelBytes()+c*unit,&value,unit);}}
        WicImageIO io;io.save(path,image);original=io.load(path);
        watchMode=argc==5;
        if(watchMode){registry=std::make_unique<test::ProfileRegistryFixture>();changes=std::make_shared<MonitorProfileChanges>(registry->locations());}
        MainFrame main;app=&main;MonitorProfileTestAccess::loader(main,[](HMONITOR){++loads;return selected;},changes);
        SetTimer(nullptr,0,100,drive);const auto result=main.run(GetModuleHandleW(nullptr),SW_HIDE,path.c_str());CoUninitialize();return passed?result:1;
    }catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());CoUninitialize();return 1;}
}
