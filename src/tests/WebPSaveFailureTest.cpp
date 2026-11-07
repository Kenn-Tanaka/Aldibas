#include "ui/MainFrame.h"
#include <fstream>
#include <cstdio>
#include <stdexcept>
using namespace aldibas;
namespace {
int failure=-1, reached=-1;
bool verifyOwner{},ownerVerified{};
std::filesystem::path ownerDirectory;
void require(bool value,const char* message) {if(!value) throw std::runtime_error(message);}
std::vector<uint8_t> bytes(const std::filesystem::path& path) {
    std::ifstream file(path,std::ios::binary); require(bool(file),"read file");
    return {std::istreambuf_iterator<char>(file),{}};
}
void noTemporary(const std::filesystem::path& dir) {
    for(const auto& item:std::filesystem::directory_iterator(dir)) require(item.path().extension()!=L".tmp","temporary file leaked");
}
void core(const std::filesystem::path& dir) {
    WicImageIO io;
    for(int depth:{8,16}) {
        PngImage image{ImageBuffer(6,4,depth),true,{}};
        wchar_t windows[MAX_PATH]{}; require(GetWindowsDirectoryW(windows,MAX_PATH)!=0,"Windows path");
        image.icc=bytes(std::filesystem::path(windows)/L"System32/spool/drivers/color/sRGB Color Space Profile.icm");
        for(size_t i=0;i<image.buffer.pixels.size();++i) image.buffer.pixels[i]=uint8_t(i*71);
        const auto target=dir/(std::to_wstring(depth)+L".webp");
        const auto fresh=dir/(std::to_wstring(depth)+L"-new.webp");
        WebPOptions options; options.lossless=true;
        io.save(target,image,false,{},1,options);
        const auto original=bytes(target);
        ImageDocument doc(image,target); doc.webpOptions=options;
        doc.adjust({0,0,6,4},10,0); doc.transform(Transform::Right90); doc.undo();
        auto edited=doc.image().buffer.pixels; auto revision=doc.revision();
        for(int stage=0;stage<4;++stage) for(bool existing:{false,true}) {
            const auto path=existing?target:fresh;
            HANDLE lock=INVALID_HANDLE_VALUE;
            if(stage==3 && !existing) continue;
            if(stage==3) {lock=CreateFileW(target.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr); require(lock!=INVALID_HANDLE_VALUE,"lock target");}
            failure=stage<3?stage:-1; reached=-1; bool threw=false;
            try {io.save(path,doc.image(),false,{},1,options);} catch(const std::runtime_error& ex) {
                const char* expected[]{"書き込めません","完了できません","閉じられません","確定できません"};
                require(std::string(ex.what()).find(expected[stage])!=std::string::npos,"wrong failure stage"); threw=true;
            }
            if(lock!=INVALID_HANDLE_VALUE) CloseHandle(lock);
            require(threw,"save unexpectedly succeeded");
            require(stage==3 || reached==stage,"injection not reached");
            require(bytes(target)==original,"original file replaced");
            require(!std::filesystem::exists(fresh),"failed Save As created output");
            require(doc.image().buffer.pixels==edited && doc.image().icc==image.icc && doc.image().hasAlpha && doc.revision()==revision && doc.dirty() && doc.canUndo() && doc.canRedo() && doc.path()==target && doc.webpOptions.lossless && doc.webpOptions.quality==90,"document state changed");
            noTemporary(dir);
        }
        failure=-1;
        verifyOwner=true;ownerVerified=false;ownerDirectory=dir;
        io.save(target,doc.image(),false,{},1,options);
        verifyOwner=false;require(ownerVerified,"owner handle not verified");
        auto read=io.load(target);
        require(read.buffer.width==6 && read.buffer.height==4 && read.hasAlpha && read.icc==image.icc,"normal save decode");
        for(size_t p=0;p<read.buffer.pixels.size();++p) require(read.buffer.pixels[p]==edited[depth==8?p:p*2+1],"lossless/16bit quantization mismatch");
        require(doc.redo() && doc.undo() && doc.image().buffer.pixels==edited,"history damaged");
        noTemporary(dir);
    }
}
std::filesystem::path uiPath,uiDir;
std::vector<uint8_t> originalFile;
std::wstring originalTitle;
int state{},attempt{},ticks{}; bool success{}; HANDLE blocked=INVALID_HANDLE_VALUE;
BOOL CALLBACK findFrame(HWND h,LPARAM out) {
    wchar_t cls[64]{}; GetClassNameW(h,cls,64);
    if(wcscmp(cls,L"Aldibas.Frame")==0){*reinterpret_cast<HWND*>(out)=h;return FALSE;}return TRUE;
}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD) {
    HWND frame{}; EnumThreadWindows(GetCurrentThreadId(),findFrame,reinterpret_cast<LPARAM>(&frame)); if(!frame)return;
    try {
        require(++ticks<180,"UI timeout");
        if(state==0) {
            SendMessageW(frame,WM_COMMAND,134,0); SendMessageW(frame,WM_COMMAND,130,0); SendMessageW(frame,WM_COMMAND,116,0);
            wchar_t text[512]{}; GetWindowTextW(frame,text,512); originalTitle=text;
            require(text[0]==L'*',"dirty fixture missing"); state=1;
        } else if(state==1) {
            failure=attempt<3?attempt:-1;
            if(attempt==3){blocked=CreateFileW(uiPath.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);require(blocked!=INVALID_HANDLE_VALUE,"UI target lock");}
            state=2; PostMessageW(frame,WM_COMMAND,105,0);
        } else if(state==2) {
            require(!IsWindowEnabled(frame),"failure dialog missing");
            auto dialog=GetLastActivePopup(frame); require(dialog!=frame,"error popup missing");
            state=3; EndDialog(dialog,IDOK);
        } else if(state==3) {
            if(!IsWindowEnabled(frame))return;
            if(blocked!=INVALID_HANDLE_VALUE){CloseHandle(blocked);blocked=INVALID_HANDLE_VALUE;}
            wchar_t text[512]{}; GetWindowTextW(frame,text,512); require(originalTitle==text,"UI dirty/path changed");
            for(int id:{116,117}) require((GetMenuState(GetMenu(frame),id,MF_BYCOMMAND)&(MF_DISABLED|MF_GRAYED))==0,"UI history lost");
            require(bytes(uiPath)==originalFile,"UI original overwritten"); noTemporary(uiDir);
            if(++attempt<4)state=1;
            else {failure=-1;state=4;PostMessageW(frame,WM_COMMAND,105,0);}
        } else {
            require(IsWindowEnabled(frame)!=FALSE,"retry error");
            wchar_t text[512]{}; GetWindowTextW(frame,text,512);require(text[0]!=L'*',"retry not saved");
            require(bytes(uiPath)!=originalFile,"retry did not replace");
            WicImageIO io;auto image=io.load(uiPath);require(image.buffer.width==4 && image.buffer.height==6,"retry wrong image");
            noTemporary(uiDir);success=true;KillTimer(nullptr,timer);DestroyWindow(frame);
        }
    } catch(const std::exception& ex) {
        std::fprintf(stderr,"%s\n",ex.what());KillTimer(nullptr,timer);
        auto dialog=GetLastActivePopup(frame);if(dialog!=frame)EndDialog(dialog,IDOK);DestroyWindow(frame);
    }
}
}
namespace aldibas {
BOOL testWebPOutput(int stage,BOOL result) {
    if(verifyOwner && stage==2){
        std::filesystem::path temporary;
        for(const auto& entry:std::filesystem::directory_iterator(ownerDirectory))
            if(entry.path().extension()==L".tmp"){require(temporary.empty(),"multiple temporary files");temporary=entry.path();}
        require(!temporary.empty(),"temporary file missing");
        require(!DeleteFileW(temporary.c_str()),"temporary deletion permitted after writer close");
        require(!MoveFileExW(temporary.c_str(),(ownerDirectory/L"stolen.tmp").c_str(),0),"temporary rename permitted");
        ownerVerified=true;
    }
    if(stage==failure){reached=stage;return FALSE;}
    return result;
}
}
int wmain() {
    std::filesystem::path dir;
    try {
        check(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED),"COM");
        dir=std::filesystem::temp_directory_path()/(L"aldibas-webp-fault-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64()));
        require(std::filesystem::create_directory(dir),"test directory");core(dir);
        uiDir=dir;uiPath=dir/L"ui.webp";WicImageIO io;
        auto image=ImageDocument::create(6,4,8,true).image();
        for(size_t i=0;i<image.buffer.pixels.size();++i)image.buffer.pixels[i]=uint8_t(i*43);
        WebPOptions options;options.lossless=true;io.save(uiPath,image,false,{},1,options);originalFile=bytes(uiPath);
        require(SetTimer(nullptr,0,100,drive)!=0,"timer");
        MainFrame frame;frame.run(GetModuleHandleW(nullptr),SW_HIDE,uiPath.c_str());
        if(blocked!=INVALID_HANDLE_VALUE){CloseHandle(blocked);blocked=INVALID_HANDLE_VALUE;}
        require(success,"UI failure workflow");
        std::filesystem::remove_all(dir);CoUninitialize();std::puts("WebP write/flush/close/replacement failure and retry passed");return 0;
    } catch(const std::exception& ex) {
        std::fprintf(stderr,"%s\n",ex.what());if(blocked!=INVALID_HANDLE_VALUE)CloseHandle(blocked);
        if(!dir.empty()){std::error_code error;std::filesystem::remove_all(dir,error);}return 1;
    }
}
