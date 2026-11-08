// Exercise the production settings dialog and ordinary Save command.
#include "ui/MainFrame.h"
#include "ui/IndexedSaveDialogInternal.h"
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
    pngCancel=cancel;pngDialogChecked=false;
    requirePng(SetTimer(nullptr,0,50,pngConfigure)!=0,"dialog timer");
    auto result=showIndexedSaveDialog(nullptr,input);
    requirePng(pngDialogChecked && result==(cancel?IDCANCEL:IDOK),"settings dialog");return input;
}
int previewStep{},previewTicks{};bool previewGif{},previewPassed{},previewMono{};const PngImage* previewSource{};WicImageIO* previewIo{};std::filesystem::path previewFolder;
void CALLBACK pngPreviewDrive(HWND,UINT,UINT_PTR timer,DWORD){
    HWND dialog{};EnumThreadWindows(GetCurrentThreadId(),pngFindDialog,reinterpret_cast<LPARAM>(&dialog));if(!dialog)return;
    try{
        requirePng(++previewTicks<600,"indexed preview timeout");
        if(previewStep==0){if(!IsWindowEnabled(GetDlgItem(dialog,IDOK)))return;previewStep=1;
            if(previewMono){CheckDlgButton(dialog,109,BST_CHECKED);SendMessageW(dialog,WM_COMMAND,MAKEWPARAM(109,BN_CLICKED),0);requirePng(IsWindowEnabled(GetDlgItem(dialog,110)),"monochrome threshold slider disabled");SendMessageW(dialog,WM_HSCROLL,MAKEWPARAM(SB_THUMBPOSITION,42),reinterpret_cast<LPARAM>(GetDlgItem(dialog,110)));requirePng(GetScrollPos(GetDlgItem(dialog,110),SB_CTL)==42,"threshold slider did not move");previewStep=3;return;}
            SendDlgItemMessageW(dialog,103,CB_SETCURSEL,1,0);SendMessageW(dialog,WM_COMMAND,MAKEWPARAM(103,CBN_SELCHANGE),0);
            requirePng(!IsWindowEnabled(GetDlgItem(dialog,IDOK)),"stale preview accepted");return;}
        if(previewStep==3){if(!IsWindowEnabled(GetDlgItem(dialog,IDOK)))return;
            auto* state=reinterpret_cast<IndexedDialogState*>(GetWindowLongPtrW(dialog,DWLP_USER));requirePng(state&&state->decoded&&state->ready==state->generation,"threshold preview missing");
            IndexedOptions o;o.png8=true;o.monochrome=true;o.dither=0;o.threshold=42;const auto path=previewFolder/(previewGif?L"threshold-check.gif":L"threshold-check.png");
            previewIo->save(path,*previewSource,false,{},1,{},o);auto actual=previewIo->load(path);std::filesystem::remove(path);
            requirePng(actual.buffer.pixels==state->decoded->buffer.pixels&&actual.icc==state->decoded->icc,"threshold preview differs from save");
            previewStep=1;SendDlgItemMessageW(dialog,103,CB_SETCURSEL,1,0);SendMessageW(dialog,WM_COMMAND,MAKEWPARAM(103,CBN_SELCHANGE),0);requirePng(!IsWindowEnabled(GetDlgItem(dialog,IDOK)),"ordered preview not pending");return;}
        if(previewStep==1){if(!IsWindowEnabled(GetDlgItem(dialog,IDOK)))return;previewStep=2;
            SendDlgItemMessageW(dialog,103,CB_SETCURSEL,2,0);SendMessageW(dialog,WM_COMMAND,MAKEWPARAM(103,CBN_SELCHANGE),0);
            requirePng(!IsWindowEnabled(GetDlgItem(dialog,IDOK)),"latest preview not pending");return;}
        if(previewStep==2){if(!IsWindowEnabled(GetDlgItem(dialog,IDOK)))return;
            wchar_t status[128]{};GetDlgItemTextW(dialog,107,status,128);requirePng(wcsstr(status,L"プレビュー")!=nullptr,"preview status missing");
            auto* state=reinterpret_cast<IndexedDialogState*>(GetWindowLongPtrW(dialog,DWLP_USER));
            requirePng(state&&state->decoded&&state->ready==state->generation,"preview image missing");
            IndexedOptions options;options.png8=true;options.dither=2;options.monochrome=previewMono;options.threshold=previewMono?42:128;
            const auto path=previewFolder/(previewGif?L"preview-check.gif":L"preview-check.png");
            previewIo->save(path,*previewSource,false,{},1,{},options);auto actual=previewIo->load(path);std::filesystem::remove(path);
            requirePng(actual.buffer.width==state->decoded->buffer.width&&actual.buffer.height==state->decoded->buffer.height&&actual.buffer.pixels==state->decoded->buffer.pixels&&actual.icc==state->decoded->icc&&actual.hasAlpha==state->decoded->hasAlpha,"preview differs from saved image");
            CheckDlgButton(dialog,108,BST_CHECKED);SendMessageW(dialog,WM_COMMAND,MAKEWPARAM(108,BN_CLICKED),0);
            previewPassed=true;KillTimer(nullptr,timer);SendMessageW(dialog,WM_COMMAND,previewGif?IDCANCEL:IDOK,0);}
    }catch(const std::exception& e){std::fprintf(stderr,"indexed preview: %s\n",e.what());KillTimer(nullptr,timer);SendMessageW(dialog,WM_COMMAND,IDCANCEL,0);}
}
void pngPreviewSettings(const PngImage& image,WicImageIO& io,bool gif,const std::filesystem::path& folder,bool mono=false){
    IndexedOptions options;options.png8=true;options.dither=0;previewStep=previewTicks=0;previewGif=gif;previewPassed=false;
    previewSource=&image;previewIo=&io;previewFolder=folder;previewMono=mono;
    requirePng(SetTimer(nullptr,0,50,pngPreviewDrive)!=0,"preview timer");
    const auto result=showIndexedSaveDialog(nullptr,options,gif,&image,&io);
    requirePng(previewPassed&&result==(gif?IDCANCEL:IDOK),"indexed preview workflow failed");
    requirePng(options.dither==(gif?0:2),"preview cancel or selected settings changed");
    requirePng(options.monochrome==(!gif&&mono) && options.threshold==(!gif&&mono?42:128),"monochrome settings not preserved on accept/cancel");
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
        pngPreviewSettings(original,io,false,argv[2]);pngPreviewSettings(original,io,true,argv[2]);
        auto high=ImageDocument::create(9,7,16,true).image();
        for(size_t i=0;i<high.buffer.pixels.size();++i)high.buffer.pixels[i]=BYTE(i*37+13);
        const auto highBefore=high.buffer.pixels;pngPreviewSettings(high,io,false,argv[2],true);pngPreviewSettings(high,io,true,argv[2],true);
        requirePng(high.buffer.pixels==highBefore,"preview changed 16-bit source");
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
