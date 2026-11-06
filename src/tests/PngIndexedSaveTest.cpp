// Exercise the production settings dialog and ordinary Save command.
#include "../ui/MainFrame.cpp"
#include <fstream>
#include <cstdio>
using namespace aldibas;
namespace {
void requirePng(bool value,const char* message){if(!value)throw std::runtime_error(message);}
std::vector<BYTE> pngBytes(const std::filesystem::path& p){std::ifstream f(p,std::ios::binary);requirePng(bool(f),"read output");return {std::istreambuf_iterator<char>(f),{}};}
void pngKind(const std::filesystem::path& p,bool indexed){auto b=pngBytes(p);requirePng(b.size()>26 && (b[25]==3)==indexed,"wrong PNG output type");}
bool pngCancel{},pngDialogChecked{};
BOOL CALLBACK pngFindDialog(HWND h,LPARAM out){wchar_t cls[64]{};GetClassNameW(h,cls,64);if(wcscmp(cls,L"#32770")==0 && GetDlgItem(h,102) && GetDlgItem(h,104)){*reinterpret_cast<HWND*>(out)=h;return FALSE;}return TRUE;}
void CALLBACK pngConfigure(HWND,UINT,UINT_PTR timer,DWORD){
    HWND dialog{};EnumThreadWindows(GetCurrentThreadId(),pngFindDialog,reinterpret_cast<LPARAM>(&dialog));if(!dialog)return;
    pngDialogChecked=SendDlgItemMessageW(dialog,102,CB_GETCURSEL,0,0)==1;
    SendDlgItemMessageW(dialog,102,CB_SETCURSEL,0,0);
    KillTimer(nullptr,timer);SendMessageW(dialog,WM_COMMAND,pngCancel?IDCANCEL:IDOK,0);
}
IndexedOptions pngSettings(IndexedOptions input,bool cancel){
    pngCancel=cancel;pngDialogChecked=false;IndexedDialogState state{&input,false};
    requirePng(SetTimer(nullptr,0,50,pngConfigure)!=0,"dialog timer");
    auto result=DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(106),nullptr,indexedDialog,reinterpret_cast<LPARAM>(&state));
    requirePng(pngDialogChecked && result==(cancel?IDCANCEL:IDOK),"settings dialog");return input;
}
std::filesystem::path pngUiPath;
int pngStep{};bool pngUiPassed{};
BOOL CALLBACK pngFindFrame(HWND h,LPARAM out){wchar_t cls[64]{};GetClassNameW(h,cls,64);if(wcscmp(cls,L"Aldibas.Frame")==0){*reinterpret_cast<HWND*>(out)=h;return FALSE;}return TRUE;}
void CALLBACK pngDrive(HWND,UINT,UINT_PTR timer,DWORD){
    HWND frame{};EnumThreadWindows(GetCurrentThreadId(),pngFindFrame,reinterpret_cast<LPARAM>(&frame));if(!frame)return;
    try{
        if(pngStep++==0){
            SendMessageW(frame,WM_COMMAND,134,0);SendMessageW(frame,WM_COMMAND,105,0);pngKind(pngUiPath,true);
            SendMessageW(frame,WM_COMMAND,116,0);SendMessageW(frame,WM_COMMAND,105,0);pngKind(pngUiPath,true);
        }else{
            wchar_t text[512]{};GetWindowTextW(frame,text,512);requirePng(text[0]!=L'*',"UI save not marked saved");
            requirePng((GetMenuState(GetMenu(frame),117,MF_BYCOMMAND)&(MF_DISABLED|MF_GRAYED))==0,"UI Redo lost");
            pngUiPassed=true;KillTimer(nullptr,timer);DestroyWindow(frame);
        }
    }catch(const std::exception& ex){std::fprintf(stderr,"%s\n",ex.what());KillTimer(nullptr,timer);DestroyWindow(frame);}
}
}
int wmain(int argc,wchar_t**argv){
    try{
        if(argc!=3)return 2;check(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED),"COM");WicImageIO io;
        auto original=io.load(argv[1]);requirePng(original.sourcePngIndexed,"import hint missing");
        ImageDocument doc(original,argv[1]);requirePng(doc.indexedOptions.png8,"import setting missing");
        requirePng(!ImageDocument::create(2,2,8,false).indexedOptions.png8 && !ImageDocument::create(2,2,16,true).indexedOptions.png8,"new image default");
        doc.transform(Transform::Right90);doc.undo();auto revision=doc.revision();
        auto canceled=pngSettings(doc.indexedOptions,true);requirePng(canceled.png8,"cancel changed setting");
        auto copy=doc.duplicate();requirePng(copy.indexedOptions.png8 && copy.path().empty() && !copy.canUndo() && !copy.canRedo(),"duplicate setting/history");
        auto indexedPath=std::filesystem::path(argv[2])/L"normal.png";
        io.save(indexedPath,doc.image(),false,{},1,{},doc.indexedOptions);pngKind(indexedPath,true);
        auto proposed=pngSettings(doc.indexedOptions,false);requirePng(!proposed.png8 && doc.indexedOptions.png8,"settings committed too early");
        // A rejected format change must preserve the old file and document settings.
        auto before=pngBytes(indexedPath);
        HANDLE lock=CreateFileW(indexedPath.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);requirePng(lock!=INVALID_HANDLE_VALUE,"lock target");
        bool failed=false;try{io.save(indexedPath,doc.image(),false,{},1,{},proposed);}catch(const std::runtime_error&){failed=true;}CloseHandle(lock);
        requirePng(failed && pngBytes(indexedPath)==before && doc.indexedOptions.png8 && doc.path()==argv[1] && doc.revision()==revision && doc.canRedo() && !doc.canUndo() && !doc.dirty(),"failed save changed state");
        auto full=std::filesystem::path(argv[2])/L"full.png";io.save(full,doc.image(),false,{},1,{},proposed);doc.indexedOptions=proposed;doc.markSaved(full);
        requirePng(!ImageDocument(io.load(full),full).indexedOptions.png8,"full-color reload");
        requirePng(!doc.duplicate().indexedOptions.png8,"stale import hint overrode duplicate setting");
        auto next=std::filesystem::path(argv[2])/L"full-again.png";io.save(next,doc.image(),false,{},1,{},doc.indexedOptions);pngKind(next,false);
        requirePng(doc.image().buffer.pixels==original.buffer.pixels && doc.image().icc==original.icc && doc.image().hasAlpha==original.hasAlpha && doc.canRedo(),"original/history changed");
        requirePng(doc.redo() && doc.undo() && doc.image().buffer.pixels==original.buffer.pixels,"history mismatch");
        for(auto& item:std::filesystem::directory_iterator(argv[2]))requirePng(item.path().extension()!=L".tmp","temporary file leaked");
        pngUiPath=argv[1];requirePng(SetTimer(nullptr,0,100,pngDrive)!=0,"UI timer");MainFrame frame;frame.run(GetModuleHandleW(nullptr),SW_HIDE,argv[1]);requirePng(pngUiPassed,"UI workflow failed");
        CoUninitialize();return 0;
    }catch(const std::exception& ex){std::fprintf(stderr,"%s\n",ex.what());return 1;}
}
