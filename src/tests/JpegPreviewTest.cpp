// Exercise the production JPEG dialog, including its asynchronous result handling.
#include "ui/JpegDialogInternal.h"
#include <commctrl.h>
#include <algorithm>
#include <format>
#include <cstdio>
namespace {
aldibas::JpegDialogState* active{};
bool success{};
int stage{}, ticks{};
HWND previewDialog{};
std::filesystem::path previous,latest;
INT_PTR CALLBACK testDialog(HWND dlg,UINT msg,WPARAM w,LPARAM l) {
    if(msg==WM_INITDIALOG) previewDialog=dlg;
    return aldibas::jpegDialog(dlg,msg,w,l);
}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD) {
    if (++ticks>150) {
        wchar_t status[256]{}; GetDlgItemTextW(previewDialog,107,status,256);
        std::fwprintf(stderr,L"JPEG timeout: %ls (ready=%u generation=%u)\n",status,active->ready,active->generation);
        KillTimer(nullptr,timer); EndDialog(previewDialog,IDCANCEL); return;
    }
    HWND dlg=previewDialog;
    if (!dlg || active->ready!=active->generation || !active->decoded) return;
    try {
        if (stage==0) {
            if (!IsWindowEnabled(GetDlgItem(dlg,IDOK))) return;
            auto original=std::filesystem::file_size(active->temporary);
            previous=active->temporary;
            if(DeleteFileW(previous.c_str()) || MoveFileExW(previous.c_str(),(previous.wstring()+L".stolen").c_str(),0))
                throw std::runtime_error("preview ownership lost");
            SetDlgItemInt(dlg,101,10,FALSE);
            if (IsWindowEnabled(GetDlgItem(dlg,IDOK))) throw std::runtime_error("stale save enabled");
            if (active->options.quality!=10 || original==0) throw std::runtime_error("quality synchronization");
            stage=1;
        } else {
            if (!IsWindowEnabled(GetDlgItem(dlg,IDOK))) return;
            wchar_t label[160]{};
            GetDlgItemTextW(dlg,107,label,160);
            auto size=std::filesystem::file_size(active->temporary);
            latest=active->temporary;
            if(latest==previous || std::filesystem::exists(previous)) throw std::runtime_error("superseded preview retained");
            auto target=latest.parent_path()/(latest.filename().wstring()+L".locked");
            HANDLE locked=CreateFileW(target.c_str(),GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
            if(locked==INVALID_HANDLE_VALUE) throw std::runtime_error("lock fixture");
            DWORD written{};const char sentinel[]="existing";
            if(!WriteFile(locked,sentinel,sizeof(sentinel),&written,nullptr) || written!=sizeof(sentinel)){CloseHandle(locked);throw std::runtime_error("lock fixture write");}
            bool failed{};try{active->output->publish(target,aldibas::FilePublishPolicy::ReplaceExisting);}catch(const std::exception&){failed=true;}
            LARGE_INTEGER targetSize{};bool preserved=GetFileSizeEx(locked,&targetSize)&&targetSize.QuadPart==sizeof(sentinel);
            CloseHandle(locked);DeleteFileW(target.c_str());
            if(!failed || !preserved || !std::filesystem::exists(latest)) throw std::runtime_error("locked target damaged");
            if (std::wstring(label).find(std::to_wstring(size))!=0) throw std::runtime_error("size mismatch");
            SetDlgItemTextW(dlg,101,L"");
            if (IsWindowEnabled(GetDlgItem(dlg,IDOK))) throw std::runtime_error("invalid save enabled");
            SendMessageW(dlg,WM_COMMAND,IDCANCEL,0);
            success=true;
            KillTimer(nullptr,timer);
        }
    } catch (const std::exception& e) {
        std::fprintf(stderr,"%s\n",e.what()); KillTimer(nullptr,timer); EndDialog(dlg,IDCANCEL);
    }
}
}
int wmain(int argc,wchar_t** argv) {
    if (argc!=2) return 2;
    CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    int result=1;
    {
        aldibas::WicImageIO io;
        aldibas::PngImage image{aldibas::ImageBuffer(320,240,8),true,{}};
        for (size_t i=0;i<image.buffer.pixels.size();++i) image.buffer.pixels[i]=BYTE(i*71);
        aldibas::JpegDialogState state{image,io,{}};
        const std::filesystem::path requested=argv[1];
        state.temporary=requested.parent_path()/std::format(L"{}-{}.jpg",requested.stem().wstring(),GetCurrentProcessId()); active=&state;
        SetTimer(nullptr,0,100,drive);
        DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(206),nullptr,testDialog,reinterpret_cast<LPARAM>(&state));
        result=success ? 0 : 1;
    }
    if ((!latest.empty() && std::filesystem::exists(latest)) || (!previous.empty() && std::filesystem::exists(previous))) result=1;
    CoUninitialize();
    return result;
}
