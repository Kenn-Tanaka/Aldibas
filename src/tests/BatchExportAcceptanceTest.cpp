#include "ui/BatchExportDialog.h"
#include <commctrl.h>
#include <psapi.h>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <format>
#include <fstream>
#include <algorithm>
using namespace aldibas;
using Clock=std::chrono::steady_clock;
namespace {
std::atomic_int injected{-1},encodings{},reached{-1};
int selectedFault=-1,width{},height{},depth{},stage{},ticks{};
bool performance{},cancelRun{},cancelSent{},measuring{},passed{};
HWND settings{};
std::filesystem::path folder;
std::vector<ImageDocument> documents;
std::vector<BatchDialogSource> sources;
BatchExportPlan firstPlan,retryPlan;
std::vector<std::vector<char>> earlierOutputs;
struct Saved {
    uint64_t hash,revision;int depth;bool alpha,dirty,undo,redo;
    std::vector<BYTE> icc;std::optional<ImageResolution> resolution;
    std::filesystem::path path;JpegOptions options;
};
std::vector<Saved> originals;
Clock::time_point began,lastTick,cancelAt;
double maximumGap{},cancelAck{};
uint64_t cpuStart{},baselinePrivate{},baselinePeak{};
void require(bool value,const char* text){if(!value)throw std::runtime_error(text);}
double milliseconds(Clock::duration d){return std::chrono::duration<double,std::milli>(d).count();}
uint64_t hash(const std::vector<BYTE>& pixels){uint64_t value=14695981039346656037ull;for(auto b:pixels){value^=b;value*=1099511628211ull;}return value;}
std::vector<char> bytes(const std::filesystem::path& p){std::ifstream f(p,std::ios::binary);require(bool(f),"output missing");return {std::istreambuf_iterator<char>(f),{}};}
uint64_t cpuTime(){FILETIME a{},b{},kernel{},user{};require(GetProcessTimes(GetCurrentProcess(),&a,&b,&kernel,&user)!=FALSE,"CPU query");auto value=[](FILETIME t){return (uint64_t(t.dwHighDateTime)<<32)|t.dwLowDateTime;};return value(kernel)+value(user);}
PROCESS_MEMORY_COUNTERS_EX memory(){PROCESS_MEMORY_COUNTERS_EX m{};m.cb=sizeof(m);require(GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m),sizeof(m))!=FALSE,"memory query");return m;}
std::wstring cell(HWND h,int row,int column){wchar_t text[4096]{};ListView_GetItemText(GetDlgItem(h,101),row,column,text,4096);return text;}
void clean(){for(const auto& entry:std::filesystem::directory_iterator(folder/L"out"))require(!entry.path().filename().wstring().starts_with(L".aldibas-export-"),"unfinished temporary file leaked");}
void unchanged(){
    for(size_t i=0;i<documents.size();++i){const auto& doc=documents[i];const auto& s=originals[i];
        require(hash(doc.image().buffer.pixels)==s.hash&&doc.image().buffer.depth==s.depth&&doc.image().hasAlpha==s.alpha&&doc.image().icc==s.icc&&doc.image().resolution==s.resolution,"image pixels/metadata changed");
        require(doc.revision()==s.revision&&doc.path()==s.path&&doc.dirty()==s.dirty&&doc.canUndo()==s.undo&&doc.canRedo()==s.redo&&doc.jpegOptions.quality==s.options.quality&&doc.jpegOptions.sampling==s.options.sampling&&doc.jpegOptions.progressive==s.options.progressive&&doc.jpegOptions.background==s.options.background,"document/history/settings changed");
    }
    if(!performance){require(bytes(folder/L"A/image.jpg")==std::vector<char>({'s','o','u','r','c','e','A'}),"first input changed");require(bytes(folder/L"B/image.jpg")==std::vector<char>({'s','o','u','r','c','e','B'}),"second input changed");require(bytes(folder/L"out/image.jpg")==std::vector<char>({'e','x','i','s','t','i','n','g'}),"existing output changed");}
}
BatchExportPlan plan(){std::vector<BatchExportSource> items;for(const auto& s:sources)items.push_back(s.source);return planBatchJpegExport(folder/L"out",items);}
void inspectResults(HWND child,const BatchExportPlan& expected,bool failed){
    require(ListView_GetItemCount(GetDlgItem(child,101))==3,"result count");
    for(int i=0;i<3;++i){const bool failure=failed&&i==1;
        require(cell(child,i,0)==(failure?L"失敗":L"成功"),"wrong terminal result / processing did not continue");
        require(cell(child,i,2)==expected.items[i].output.wstring(),"result output changed");
        require(std::filesystem::exists(expected.items[i].output)!=failure,"result/output mismatch");
        if(failure){require(!cell(child,i,3).empty(),"missing failure detail");const wchar_t* details[]{L"メモリ",L"Output file write error",L"完了できません",L"閉じられません",L"ディスク"};require(cell(child,i,3).find(details[selectedFault])!=std::wstring::npos,"wrong failure detail");}
        else{WicImageIO io;auto decoded=io.load(expected.items[i].output);const auto& source=*sources[i].image;require(decoded.buffer.width==source.buffer.width&&decoded.buffer.height==source.buffer.height&&decoded.icc==source.icc&&decoded.resolution==source.resolution,"successful JPEG metadata changed");}
    }
    clean();unchanged();
}
void measureEnd(HWND child){
    const auto now=Clock::now();const auto m=memory();const double wall=milliseconds(now-began),cpu=double(cpuTime()-cpuStart)/10000;
    const uint64_t extra=m.PeakPagefileUsage>baselinePeak?m.PeakPagefileUsage-baselinePeak:0;
    const uint64_t limit=64ull*1024*1024+4ull*width*height;
    size_t success{},cancelled{},unprocessed{};uintmax_t outputBytes{};
    for(int i=0;i<3;++i){const auto status=cell(child,i,0);const auto path=std::filesystem::path(cell(child,i,2));
        if(status==L"成功"){++success;require(std::filesystem::exists(path),"successful output missing");outputBytes+=std::filesystem::file_size(path);}
        else if(status==L"中止"){++cancelled;require(!std::filesystem::exists(path),"cancelled output published");}
        else if(status==L"未処理"){++unprocessed;require(!std::filesystem::exists(path),"unprocessed output published");}
        else throw std::runtime_error("performance run failed / unfinished result");
    }
    printf("METRIC {\"width\":%d,\"height\":%d,\"depth\":%d,\"cancel\":%s,\"wall_ms\":%.3f,\"cpu_ms\":%.3f,\"ui_max_ms\":%.3f,\"cancel_ack_ms\":%.3f,\"cancel_wait_ms\":%.3f,\"baseline_private\":%llu,\"peak_private\":%llu,\"extra_peak\":%llu,\"extra_limit\":%llu,\"success\":%zu,\"cancelled\":%zu,\"unprocessed\":%zu,\"output_bytes\":%llu}\n",width,height,depth,cancelRun?"true":"false",wall,cpu,maximumGap,cancelAck,cancelSent?milliseconds(now-cancelAt):0,baselinePrivate,uint64_t(m.PeakPagefileUsage),extra,limit,success,cancelled,unprocessed,uint64_t(outputBytes));fflush(stdout);
    require(maximumGap<=250&&cancelAck<=250,"UI response exceeded 250ms");require(extra<=limit,"working memory exceeded predeclared limit");
    require(cancelRun?(cancelSent&&unprocessed>0&&success+cancelled+unprocessed==3):success==3,"completion/cancellation failed");clean();
}
BOOL CALLBACK find(HWND h,LPARAM){if(GetDlgItem(h,114)&&GetDlgItem(h,105))settings=h;return TRUE;}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD){
    try{
        require(++ticks<6000,"acceptance timeout");EnumThreadWindows(GetCurrentThreadId(),find,0);if(!settings)return;
        if(measuring){auto now=Clock::now();maximumGap=std::max(maximumGap,milliseconds(now-lastTick));lastTick=now;}
        const auto child=GetLastActivePopup(settings);
        switch(stage++){
        case 0:SetDlgItemTextW(settings,101,(folder/L"out").c_str());break;
        case 1:
            if(!IsWindowEnabled(GetDlgItem(settings,114))){--stage;break;}
            firstPlan=plan();encodings=0;reached=-1;injected=selectedFault;
            if(performance){auto m=memory();baselinePrivate=m.PrivateUsage;baselinePeak=m.PeakPagefileUsage;cpuStart=cpuTime();began=lastTick=Clock::now();measuring=true;}
            SendMessageW(settings,WM_COMMAND,114,0);break;
        case 2:
            require(child!=settings&&GetDlgItem(child,101),"progress dialog absent");
            if(performance&&cancelRun&&!cancelSent){cancelAt=Clock::now();SendMessageW(child,WM_CLOSE,0,0);cancelAck=milliseconds(Clock::now()-cancelAt);cancelSent=true;require(IsWindow(child),"close destroyed running dialog");}
            if(!IsWindowEnabled(GetDlgItem(child,IDOK))){--stage;break;}
            if(performance){measuring=false;measureEnd(child);}
            else{require(reached==selectedFault,"fault not reached");inspectResults(child,firstPlan,true);earlierOutputs={bytes(firstPlan.items[0].output),{},bytes(firstPlan.items[2].output)};}
            injected=-1;SendMessageW(child,WM_COMMAND,IDOK,0);break;
        case 3:
            if(performance){passed=true;KillTimer(nullptr,timer);SendMessageW(settings,WM_COMMAND,IDOK,0);break;}
            if(!IsWindowEnabled(GetDlgItem(settings,114))){--stage;break;}
            retryPlan=plan();for(const auto& item:retryPlan.items)require(item.output!=firstPlan.items[0].output&&item.output!=firstPlan.items[2].output,"retry reused a successful output name");
            SendMessageW(settings,WM_COMMAND,114,0);break;
        case 4:
            if(!IsWindowEnabled(GetDlgItem(child,IDOK))){--stage;break;}
            inspectResults(child,retryPlan,false);require(bytes(firstPlan.items[0].output)==earlierOutputs[0]&&bytes(firstPlan.items[2].output)==earlierOutputs[2],"retry replaced earlier successful output");
            SendMessageW(child,WM_COMMAND,IDOK,0);break;
        case 5:passed=true;KillTimer(nullptr,timer);SendMessageW(settings,WM_COMMAND,IDOK,0);break;
        }
    }catch(const std::exception& e){fprintf(stderr,"acceptance stage %d: %s\n",stage,e.what());injected=-1;KillTimer(nullptr,timer);PostQuitMessage(1);}
}
PngImage fixture(int w,int h,int bits,bool alpha){
    PngImage im{ImageBuffer(w,h,bits),alpha,{}};const int unit=bits/8;uint32_t random=0x12345678;
    for(int y=0;y<h;++y)for(int x=0;x<w;++x){random^=random<<13;random^=random>>17;random^=random<<5;
        for(int c=0;c<4;++c){uint16_t v=uint16_t(c==3?(alpha?((x+y)%3)*(bits==16?32767:127):(bits==16?65535:255)):((random>>(8*c))&255)*(bits==16?257:1));memcpy(im.buffer.row(y)+size_t(x)*im.buffer.pixelBytes()+c*unit,&v,unit);}}
    im.resolution=ImageResolution{300,150};wchar_t root[MAX_PATH]{};GetWindowsDirectoryW(root,MAX_PATH);std::ifstream f(std::filesystem::path(root)/L"System32/spool/drivers/color/sRGB Color Space Profile.icm",std::ios::binary);im.icc.assign(std::istreambuf_iterator<char>(f),{});require(im.icc.size()>128,"ICC fixture");return im;
}
void saveState(){for(const auto& d:documents)originals.push_back({hash(d.image().buffer.pixels),d.revision(),d.image().buffer.depth,d.image().hasAlpha,d.dirty(),d.canUndo(),d.canRedo(),d.image().icc,d.image().resolution,d.path(),d.jpegOptions});}
}
namespace aldibas {
int testBatchOutput(int step,int result){
    const int fault=injected.load();if(fault<0)return result;
    if(step==0)++encodings;
    if(step!=fault||encodings!=2)return result;
    reached=step;
    if(step==0)throw std::bad_alloc();
    if(step==1)return 1; // Exercise IJG's actual JERR_FILE_WRITE error handler.
    if(step==4){SetLastError(ERROR_DISK_FULL);return FALSE;}
    return EOF; // Real fflush/fclose has already run; simulate its failure result.
}
}
int wmain(int argc,wchar_t** argv){
    if(argc<2||FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;
    try{
        SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_LISTVIEW_CLASSES|ICC_PROGRESS_CLASS|ICC_BAR_CLASSES};InitCommonControlsEx(&controls);
        performance=std::wstring(argv[1])==L"--perf";
        if(performance){require(argc==6,"performance arguments");width=_wtoi(argv[2]);height=_wtoi(argv[3]);depth=_wtoi(argv[4]);cancelRun=_wtoi(argv[5])!=0;}
        else{selectedFault=_wtoi(argv[1]);require(selectedFault>=0&&selectedFault<=4,"fault index");}
        folder=std::filesystem::temp_directory_path()/std::format(L"aldibas-batch-accept-{}",GetCurrentProcessId());std::filesystem::create_directories(folder/L"out");
        struct Cleanup{std::filesystem::path p;~Cleanup(){std::error_code error;std::filesystem::remove_all(p,error);}}cleanup{folder};
        if(performance){documents.emplace_back(fixture(width,height,depth,true),std::filesystem::path{});for(uint64_t i=1;i<=3;++i)sources.push_back({{i,{},true},std::format(L"性能確認 [{}]",i),&documents[0].image()});}
        else{
            std::filesystem::create_directories(folder/L"A");std::filesystem::create_directories(folder/L"B");std::ofstream(folder/L"A/image.jpg")<<"sourceA";std::ofstream(folder/L"B/image.jpg")<<"sourceB";std::ofstream(folder/L"out/image.jpg")<<"existing";
            for(int i=0;i<3;++i){auto image=fixture(17+i,13,i==0?8:16,i==2);if(i==1){image.icc.clear();image.resolution.reset();}ImageDocument d(std::move(image),i==2?std::filesystem::path{}:folder/(i==0?L"A/image.jpg":L"B/image.jpg"));d.transform(Transform::FlipH);d.undo();d.jpegOptions={90-i,1,false,{9,8,7}};documents.push_back(std::move(d));}
            for(size_t i=0;i<documents.size();++i)sources.push_back({{i+1,documents[i].path(),true},std::format(L"混在画像 [{}]",i+1),&documents[i].image()});
        }
        saveState();JpegOptions options{75,2,true,{17,77,141}};
        require(SetTimer(nullptr,0,20,drive)!=0,"test timer");
        showBatchJpegExport(nullptr,sources,options,[](HWND,uint64_t,const PngImage&,const JpegOptions&)->std::optional<BatchPreviewSummary>{return {};});
        require(passed,"acceptance workflow did not finish");unchanged();clean();
        CoUninitialize();return 0;
    }catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());CoUninitialize();return 1;}
}
