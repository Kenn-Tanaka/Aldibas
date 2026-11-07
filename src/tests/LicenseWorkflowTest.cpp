#include "ui/LicenseDialog.h"
#include "ui/LicenseDocuments.h"
#include "ui/UiFont.h"
#include "ui/MainFrame.h"
#include "TextClipboardFixture.h"
#include <cstdio>
#include <cstring>
#include <fstream>
#include <commctrl.h>

namespace aldibas {struct LicenseWorkflowAccess {
    static void seed(MainFrame& f){
        PngImage im{ImageBuffer(9,7,16),true,{}};im.resolution=ImageResolution{300,150};
        wchar_t windows[MAX_PATH]{};GetWindowsDirectoryW(windows,MAX_PATH);std::ifstream profile(std::filesystem::path(windows)/L"System32/spool/drivers/color/sRGB Color Space Profile.icm",std::ios::binary);im.icc.assign(std::istreambuf_iterator<char>(profile),{});if(im.icc.empty())throw std::runtime_error("ICC fixture missing");
        for(size_t i=0;i<im.buffer.pixels.size();++i)im.buffer.pixels[i]=BYTE(i*37+11);
        f.addDocument(ImageDocument(std::move(im),L"original.tif"));f.document_->transform(Transform::FlipH);f.document_->undo();
        f.fitView_=false;f.view_={17,31,2};f.setSelection({{1,1,5,4},true});f.refresh();
    }
    static const ImageDocument& doc(MainFrame& f){return *f.document_;}
    static bool unchanged(MainFrame& f){return f.tabStore_.size()==1 && f.document_->path()==L"original.tif" && !f.document_->dirty() && f.document_->canRedo() && !f.document_->canUndo() && f.view_.x==17 && f.view_.y==31 && f.view_.scale==2 && f.selection_.left==1 && f.selection_.right==5 && f.currentEllipse_;}
};}
using namespace aldibas;
namespace {
void require(bool value,const char* text){if(!value)throw std::runtime_error(text);}
std::vector<LicenseDocument> documents;MainFrame* app{};HWND frame{},dialog{};int step{},ticks{};bool passed{},mainMode{};std::filesystem::path shot;std::vector<BYTE> original;
test::TextClipboardFixture* fixture{};std::vector<BYTE> originalIcc;
BOOL CALLBACK find(HWND h,LPARAM){wchar_t name[128]{},kind[64]{};GetWindowTextW(h,name,128);GetClassNameW(h,kind,64);if(!wcscmp(name,L"ライセンス・謝辞"))dialog=h;if(!wcscmp(kind,L"Aldibas.Frame"))frame=h;return TRUE;}
std::wstring text(HWND h){const int n=GetWindowTextLengthW(h);std::wstring result(n+1,L'\0');GetWindowTextW(h,result.data(),n+1);result.resize(n);return result;}
void select(size_t i){SendDlgItemMessageW(dialog,100,LB_SETCURSEL,i,0);SendMessageW(dialog,WM_COMMAND,MAKEWPARAM(100,LBN_SELCHANGE),0);}
LRESULT CALLBACK failDisplay(HWND h,UINT m,WPARAM w,LPARAM l,UINT_PTR id,DWORD_PTR){if(m==WM_SETTEXT){RemoveWindowSubclass(h,failDisplay,id);return FALSE;}return DefSubclassProc(h,m,w,l);}
void capture(HWND h){
    if(shot.empty())return;RECT r{};GetWindowRect(h,&r);const int width=r.right-r.left,height=r.bottom-r.top;
    auto dc=GetWindowDC(h),memory=CreateCompatibleDC(dc);BITMAPINFO info{};info.bmiHeader={sizeof(BITMAPINFOHEADER),width,-height,1,32,BI_RGB};void* pixels{};auto bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&pixels,nullptr,0);
    require(memory && bitmap && pixels,"capture allocation");auto old=SelectObject(memory,bitmap);const auto printed=PrintWindow(h,memory,PW_RENDERFULLCONTENT);GdiFlush();
    PngImage image{ImageBuffer(width,height,8),false,{}};if(printed)memcpy(image.buffer.pixels.data(),pixels,image.buffer.pixels.size());SelectObject(memory,old);DeleteObject(bitmap);DeleteDC(memory);ReleaseDC(h,dc);require(printed!=FALSE,"license dialog print");
    for(size_t i=3;i<image.buffer.pixels.size();i+=4)image.buffer.pixels[i]=255;WicImageIO io;io.save(shot,image);
}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD){
    frame=nullptr;dialog=nullptr;EnumThreadWindows(GetCurrentThreadId(),find,0);
    try{
        require(++ticks<160,"license UI timeout");
        if(!mainMode){
            if(!dialog)return;
            switch(step++){
            case 0:
                require(SendDlgItemMessageW(dialog,100,LB_GETCOUNT,0,0)==LRESULT(documents.size()),"license list count");
                require(GetWindowLongPtrW(GetDlgItem(dialog,101),GWL_STYLE)&ES_READONLY,"license text editable");
                for(size_t i=0;i<documents.size();++i){select(i);require(text(GetDlgItem(dialog,101))==documents[i].text,"full text truncated/changed");}
                select(1);capture(dialog);SendMessageW(dialog,WM_COMMAND,102,0);
                require(fixture->copied==licenseText(std::span(&documents[1],1)) && fixture->format==CF_UNICODETEXT,"current document Unicode copy");break;
            case 1:
                SendMessageW(dialog,WM_COMMAND,103,0);require(fixture->copied==licenseText(documents),"all document copy");
                require(text(GetDlgItem(dialog,104)).find(L"コピーしました")!=std::wstring::npos,"copy success status");
                fixture->failure=test::TextClipboardFixture::Failure::Open;original.assign(reinterpret_cast<const BYTE*>(fixture->copied.data()),reinterpret_cast<const BYTE*>(fixture->copied.data()+fixture->copied.size()));
                SendMessageW(dialog,WM_COMMAND,102,0);require(text(GetDlgItem(dialog,104)).find(L"使用中")!=std::wstring::npos,"copy failure reason");
                require(std::equal(original.begin(),original.end(),reinterpret_cast<const BYTE*>(fixture->copied.data())),"failed copy erased clipboard");
                require(SetWindowSubclass(GetDlgItem(dialog,101),failDisplay,1,0)!=FALSE,"display failure injection");select(3);
                require(SendDlgItemMessageW(dialog,100,LB_GETCURSEL,0,0)==1 && !IsWindowEnabled(GetDlgItem(dialog,102)),"failed display permits copying different document");
                select(1);require(IsWindowEnabled(GetDlgItem(dialog,102)) && text(GetDlgItem(dialog,101))==documents[1].text,"display recovery");
                passed=true;KillTimer(nullptr,timer);SendMessageW(dialog,WM_COMMAND,IDOK,0);break;
            default:throw std::runtime_error("license dialog unexpected stage");
            }
            return;
        }
        if(!frame)return;
        switch(step++){
        case 0:
            require(!(GetMenuState(GetMenu(frame),206,MF_BYCOMMAND)&(MF_GRAYED|MF_DISABLED)),"license menu disabled without image");
            PostMessageW(frame,WM_COMMAND,206,0);break;
        case 1:
            if(!dialog){--step;return;}require(!IsWindowEnabled(frame),"license dialog not modal");SendMessageW(dialog,WM_COMMAND,IDOK,0);break;
        case 2:
            LicenseWorkflowAccess::seed(*app);original=LicenseWorkflowAccess::doc(*app).image().buffer.pixels;originalIcc=LicenseWorkflowAccess::doc(*app).image().icc;
            PostMessageW(frame,WM_COMMAND,206,0);break;
        case 3:
            if(!dialog){--step;return;}select(documents.size()-1);require(text(GetDlgItem(dialog,101))==documents.back().text,"main UI long text");
            SendMessageW(frame,WM_COMMAND,130,0);SendMessageW(frame,WM_COMMAND,199,0);
            require(LicenseWorkflowAccess::unchanged(*app) && LicenseWorkflowAccess::doc(*app).image().buffer.pixels==original && LicenseWorkflowAccess::doc(*app).image().icc==originalIcc,"modal license changed document");
            SendMessageW(dialog,WM_CLOSE,0,0);break;
        case 4:
            require(LicenseWorkflowAccess::unchanged(*app) && LicenseWorkflowAccess::doc(*app).image().buffer.pixels==original && LicenseWorkflowAccess::doc(*app).image().icc==originalIcc && LicenseWorkflowAccess::doc(*app).image().resolution==ImageResolution{300,150},"license close changed source/history/view");
            passed=true;KillTimer(nullptr,timer);DestroyWindow(frame);break;
        default:throw std::runtime_error("license main unexpected stage");
        }
    }catch(const std::exception& ex){fprintf(stderr,"license UI stage %d: %s\n",step,ex.what());KillTimer(nullptr,timer);if(dialog)EndDialog(dialog,IDCANCEL);PostQuitMessage(1);}
}
}
int wmain(int argc,wchar_t** argv){if(argc<2 || FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;
    try{
        SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);documents=loadLicenseDocuments();mainMode=std::wstring_view(argv[1])==L"--main";
        if(mainMode){MainFrame main;app=&main;SetTimer(nullptr,0,80,drive);const auto result=main.run(GetModuleHandleW(nullptr),SW_HIDE,nullptr);CoUninitialize();return passed?result:1;}
        UiFontScope font({0,_wtoi(argv[1])});if(argc>2)shot=argv[2];test::TextClipboardFixture clipboard;fixture=&clipboard;
        SetTimer(nullptr,0,80,drive);showLicenseDialog(nullptr,[&](HWND h,std::wstring_view t){copyLicenseText(h,t,clipboard.api());});CoUninitialize();return passed?0:1;
    }catch(const std::exception& ex){fprintf(stderr,"%s\n",ex.what());CoUninitialize();return 1;}
}
