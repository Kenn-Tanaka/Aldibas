#include "ui/AppSettings.h"
#include <windows.h>
#include <cstdio>
#include <fstream>
#include <format>
using namespace aldibas;
namespace {
void require(bool value,const char* message){if(!value)throw std::runtime_error(message);}
std::string read(const std::filesystem::path& p){std::ifstream in(p,std::ios::binary);return {std::istreambuf_iterator<char>(in),{}};}
void write(const std::filesystem::path& p,const std::string& s){std::ofstream out(p,std::ios::binary|std::ios::trunc);out<<s;require(bool(out),"fixture write");}
std::wstring eventName(const std::wstring& prefix,const wchar_t* type,int index){return prefix+type+std::to_wstring(index);}
std::vector<std::wstring> favorites() {
    std::vector<std::wstring> values;
    for(size_t i=0;i<MaxFavoriteTextFonts;++i) values.push_back(L"フォント "+std::to_wstring(i+1));
    return values;
}
struct Handle{HANDLE h{};~Handle(){if(h && h!=INVALID_HANDLE_VALUE)CloseHandle(h);}Handle()=default;explicit Handle(HANDLE value):h(value){} Handle(const Handle&)=delete;Handle& operator=(const Handle&)=delete;};
int worker(const std::filesystem::path& folder,const std::wstring& prefix,int index,const std::wstring& action){
    try{
        auto path=folder/L"settings.ini";auto before=loadAppSettings(path);auto next=before;RecentChange history;std::vector<std::string> explicitFields;
        if(action==L"q37" || action==L"qexpectfail")next.save.jpeg.quality=37;
        else if(action==L"explicit90")explicitFields.push_back("jpeg.quality");
        else if(action==L"remember")history={RecentChangeKind::Remember,folder/L"new image.png"};
        else if(action==L"clear")history={RecentChangeKind::Configure,{},false,true};
        else if(action==L"disable"){next.recent.limit=0;next.recent.paths.clear();history={RecentChangeKind::Configure,{},true,false};}
        else if(action==L"fonts")next.textFonts=favorites();
        else if(action==L"fontA")next.textFonts.push_back(L"Meiryo");
        else if(action==L"fontB")next.textFonts.push_back(L"Yu Gothic UI");
        else if(action!=L"noop")throw std::runtime_error("unknown worker action");
        Handle ready(OpenEventW(EVENT_MODIFY_STATE,FALSE,eventName(prefix,L"ready",index).c_str()));
        Handle go(OpenEventW(SYNCHRONIZE,FALSE,eventName(prefix,L"go",index).c_str()));require(ready.h && go.h,"worker events");SetEvent(ready.h);require(WaitForSingleObject(go.h,10000)==WAIT_OBJECT_0,"worker start timeout");
        if(action==L"qexpectfail"){bool failed{};try{updateAppSettings(path,before,next,history,explicitFields);}catch(const std::exception&){failed=true;}require(failed,"invalid latest accepted");}
        else{auto result=updateAppSettings(path,before,next,history,explicitFields);if(action==L"noop")require(!result.written,"unchanged session wrote");}
        return 0;
    }catch(const std::exception& e){std::ofstream out(folder/(L"worker-error-"+std::to_wstring(index)+L".txt"));out<<e.what();return 1;}
}
struct Pair {
    Handle ready0,ready1,go0,go1,process0,process1;std::wstring prefix;std::filesystem::path folder_;
    Pair(const std::filesystem::path& folder,const wchar_t* a,const wchar_t* b){
        folder_=folder;std::filesystem::remove(folder/L"worker-error-0.txt");std::filesystem::remove(folder/L"worker-error-1.txt");
        static int counter{};prefix=std::format(L"Local\\AldibasSettingsTest-{}-{}-",GetCurrentProcessId(),++counter);
        ready0.h=CreateEventW(nullptr,TRUE,FALSE,eventName(prefix,L"ready",0).c_str());ready1.h=CreateEventW(nullptr,TRUE,FALSE,eventName(prefix,L"ready",1).c_str());
        go0.h=CreateEventW(nullptr,TRUE,FALSE,eventName(prefix,L"go",0).c_str());go1.h=CreateEventW(nullptr,TRUE,FALSE,eventName(prefix,L"go",1).c_str());require(ready0.h&&ready1.h&&go0.h&&go1.h,"create events");
        wchar_t exe[32768]{};require(GetModuleFileNameW(nullptr,exe,32768)!=0,"executable path");
        auto spawn=[&](int n,const wchar_t* action,Handle& result){auto command=std::format(L"\"{}\" --worker \"{}\" \"{}\" {} {}",exe,folder.wstring(),prefix,n,action);STARTUPINFOW si{sizeof(si)};PROCESS_INFORMATION pi{};require(CreateProcessW(exe,command.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,nullptr,&si,&pi)!=FALSE,"create worker");CloseHandle(pi.hThread);result.h=pi.hProcess;};
        spawn(0,a,process0);spawn(1,b,process1);HANDLE ready[]{ready0.h,ready1.h};require(WaitForMultipleObjects(2,ready,TRUE,10000)==WAIT_OBJECT_0,"workers not ready");
    }
    void wait(Handle& p){require(WaitForSingleObject(p.h,10000)==WAIT_OBJECT_0,"worker timeout");DWORD code{};require(GetExitCodeProcess(p.h,&code),"worker exit status");if(code!=0){auto error=read(folder_/(L"worker-error-"+std::to_wstring(&p==&process0?0:1)+L".txt"));fprintf(stderr,"worker exit %lu: %s\n",static_cast<unsigned long>(code),error.c_str());throw std::runtime_error("worker failed");}}
    void both(){SetEvent(go0.h);SetEvent(go1.h);wait(process0);wait(process1);}
    void ordered(){SetEvent(go0.h);wait(process0);SetEvent(go1.h);wait(process1);}
};
}
int wmain(int argc,wchar_t** argv){
    if(FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;
    struct ComGuard{~ComGuard(){CoUninitialize();}} com;
    if(argc==6 && std::wstring(argv[1])==L"--worker")return worker(argv[2],argv[3],_wtoi(argv[4]),argv[5]);
    if(argc!=1)return 2;
    try{
        auto folder=std::filesystem::temp_directory_path()/(L"aldibas-settings-transaction-"+std::to_wstring(GetCurrentProcessId()));require(std::filesystem::create_directory(folder),"fixture exists");
        struct Cleanup{std::filesystem::path p;~Cleanup(){std::error_code e;std::filesystem::remove_all(p,e);}}cleanup{folder};auto path=folder/L"settings.ini";
        AppSettings initial;rememberRecentFile(initial.recent,folder/L"old.png");saveAppSettings(path,initial);
        {Pair pair(folder,L"q37",L"remember");pair.both();auto result=loadAppSettings(path);require(result.save.jpeg.quality==37 && result.recent.paths.size()==2 && result.recent.paths.front()==folder/L"new image.png","concurrent changes lost");}
        saveAppSettings(path,initial);
        {Pair pair(folder,L"fonts",L"q37");pair.ordered();auto result=loadAppSettings(path);
            require(result.save.jpeg.quality==37 && result.textFonts==favorites(),"Unicode font favorites or concurrent scalar update lost");
            auto cleared=result;cleared.textFonts.clear();updateAppSettings(path,result,cleared);
            require(loadAppSettings(path).textFonts.empty() && read(path).starts_with("version=4\n"),"clearing favorites failed");}
        saveAppSettings(path,initial);
        {Pair pair(folder,L"fontA",L"fontB");pair.both();auto result=loadAppSettings(path);
            require(result.textFonts.size()==2 && std::find(result.textFonts.begin(),result.textFonts.end(),L"Meiryo")!=result.textFonts.end() &&
                std::find(result.textFonts.begin(),result.textFonts.end(),L"Yu Gothic UI")!=result.textFonts.end(),"concurrent font favorites overwritten");}
        saveAppSettings(path,initial);
        {Pair pair(folder,L"clear",L"noop");SetEvent(pair.go0.h);pair.wait(pair.process0);auto cleared=read(path);SetEvent(pair.go1.h);pair.wait(pair.process1);require(loadAppSettings(path).recent.paths.empty()&&read(path)==cleared,"stale no-op resurrected history");}
        saveAppSettings(path,initial);
        {Pair pair(folder,L"disable",L"remember");pair.ordered();auto result=loadAppSettings(path);require(result.recent.limit==0 && result.recent.paths.empty(),"stale history re-enabled recording");}
        saveAppSettings(path,initial);
        {Pair pair(folder,L"q37",L"explicit90");pair.ordered();require(loadAppSettings(path).save.jpeg.quality==90,"explicit original value was lost");}
        saveAppSettings(path,initial);
        {Pair pair(folder,L"qexpectfail",L"noop");const std::string corrupt="version=999\njpeg.quality=1\n";write(path,corrupt);pair.ordered();require(read(path)==corrupt,"invalid latest overwritten");}
        write(path,"version=1\njpeg.quality=55\n");auto before=loadAppSettings(path);auto next=before;next.save.webp.method=6;auto migrated=updateAppSettings(path,before,next);require(migrated.written&&migrated.settings.save.jpeg.quality==55&&loadAppSettings(path).save.webp.method==6&&read(path).starts_with("version=4\n"),"legacy migration failed");
        saveAppSettings(path,initial);
        {const auto original=read(path);auto invalid=initial;invalid.save.jpeg.quality=101;bool failed{};try{updateAppSettings(path,initial,invalid);}catch(const std::exception&){failed=true;}require(failed&&read(path)==original,"invalid candidate changed file");}
        {const auto original=read(path);Handle existing(CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr));require(existing.h!=INVALID_HANDLE_VALUE,"open existing file");auto changed=initial;changed.save.jpeg.quality=37;bool failed{};try{updateAppSettings(path,initial,changed);}catch(const std::exception&){failed=true;}require(failed&&read(path)==original,"failed publish changed file");}
        saveAppSettings(path,initial);
        {Pair pair(folder,L"q37",L"noop");auto lockPath=std::filesystem::path(path.wstring()+L".lock");Handle lock(CreateFileW(lockPath.c_str(),GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_HIDDEN,nullptr));require(lock.h!=INVALID_HANDLE_VALUE,"open contention lock");OVERLAPPED ov{};require(LockFileEx(lock.h,LOCKFILE_EXCLUSIVE_LOCK|LOCKFILE_FAIL_IMMEDIATELY,0,1,0,&ov)!=FALSE,"hold lock");SetEvent(pair.go0.h);require(WaitForSingleObject(pair.process0.h,200)==WAIT_TIMEOUT,"writer ignored lock");require(UnlockFileEx(lock.h,0,1,0,&ov)!=FALSE,"unlock");pair.wait(pair.process0);SetEvent(pair.go1.h);pair.wait(pair.process1);require(loadAppSettings(path).save.jpeg.quality==37,"locked retry failed");}
        std::puts("concurrent updates, history intents, explicit values, invalid/legacy files and lock contention passed");return 0;
    }catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());return 1;}
}
