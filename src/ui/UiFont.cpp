#include "UiFont.h"
#include <algorithm>
#include <vector>
#include <cstring>
#include <stdexcept>
namespace aldibas {
const wchar_t* formatExceptionText(const std::exception& error,wchar_t (&buffer)[512],
    const wchar_t* badAllocText,const wchar_t* fallbackText) noexcept {
    if(dynamic_cast<const std::bad_alloc*>(&error)) return badAllocText;
    buffer[0]=L'\0';
    const char* text=error.what();
    if(!text || !text[0]) return fallbackText;
    const int n=MultiByteToWideChar(CP_UTF8,0,text,-1,buffer,512);
    if(n>0) return buffer;
    if(GetLastError()==ERROR_INSUFFICIENT_BUFFER) {
        buffer[511]=L'\0';
        if(buffer[0]) return buffer;
    }
    return fallbackText;
}
namespace { thread_local UiFontSettings active; }
const wchar_t* uiFontFace(int family) {
    static const wchar_t* faces[]={L"Yu Gothic UI",L"Meiryo",L"MS Gothic",L"Segoe UI"};
    if(family<0||family>3)throw std::runtime_error("フォントの種類が不正です。");return faces[family];
}
void validateUiFont(const UiFontSettings& s){uiFontFace(s.family);if(s.points<8||s.points>16)throw std::runtime_error("文字サイズは8～16ptで指定してください。");}
UiFontScope::UiFontScope(UiFontSettings s):previous_(active){validateUiFont(s);active=s;}
UiFontScope::~UiFontScope(){active=previous_;}
HFONT createUiFont(unsigned dpi){auto font=CreateFontW(-MulDiv(active.points,int(dpi),72),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,DEFAULT_QUALITY,DEFAULT_PITCH,uiFontFace(active.family));if(!font)throw std::runtime_error("表示フォントを作成できません。");return font;}
namespace {
int fittingPoints(HWND owner,int width,int height){
    MONITORINFO monitor{sizeof(monitor)};GetMonitorInfoW(MonitorFromWindow(owner,MONITOR_DEFAULTTOPRIMARY),&monitor);
    const unsigned dpi=owner?GetDpiForWindow(owner):GetDpiForSystem();
    for(int points=active.points;points>=8;--points){
        UiFontSettings settings=active;settings.points=points;UiFontScope scope(settings);auto f=createUiFont(dpi);
        HDC dc=GetDC(owner);auto old=SelectObject(dc,f);SIZE alphabet{};TEXTMETRICW metrics{};
        GetTextExtentPoint32W(dc,L"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz",52,&alphabet);GetTextMetricsW(dc,&metrics);
        SelectObject(dc,old);ReleaseDC(owner,dc);DeleteObject(f);
        const int w=MulDiv(width,(alphabet.cx/26+1)/2,4)+2*GetSystemMetricsForDpi(SM_CXSIZEFRAME,dpi)+2*GetSystemMetricsForDpi(SM_CXPADDEDBORDER,dpi);
        const int h=MulDiv(height,metrics.tmHeight,8)+2*GetSystemMetricsForDpi(SM_CYSIZEFRAME,dpi)+2*GetSystemMetricsForDpi(SM_CXPADDEDBORDER,dpi)+GetSystemMetricsForDpi(SM_CYCAPTION,dpi);
        if(w<=monitor.rcWork.right-monitor.rcWork.left&&h<=monitor.rcWork.bottom-monitor.rcWork.top)return points;
    }
    return 8;
}
std::vector<BYTE> dialogTemplate(HINSTANCE instance,LPCWSTR name,HWND owner){
    auto resource=FindResourceW(instance,name,RT_DIALOG);if(!resource)throw std::runtime_error("画面のリソースが見つかりません。");
    const auto size=SizeofResource(instance,resource);auto handle=LoadResource(instance,resource);auto* bytes=static_cast<const BYTE*>(LockResource(handle));
    if(!bytes||size<26)throw std::runtime_error("画面の形式が不正です。");
    auto word=[&](size_t offset){if(offset+2>size)throw std::runtime_error("画面の形式が不正です。");WORD v;memcpy(&v,bytes+offset,2);return v;};
    if(word(0)!=1||word(2)!=0xffff)throw std::runtime_error("画面の形式が未対応です。");
    size_t pos=26;
    auto skip=[&]{auto v=word(pos);pos+=2;if(v==0xffff){word(pos);pos+=2;}else if(v){while(word(pos)!=0)pos+=2;}if(v&&v!=0xffff)pos+=2;};
    skip();skip();skip();
    auto start=pos;pos+=6;while(word(pos))pos+=2;pos+=2;pos=(pos+3)&~size_t(3);if(pos>size)throw std::runtime_error("画面の形式が不正です。");
    std::vector<BYTE> result(bytes,bytes+start);
    auto append=[&](WORD v){result.push_back(BYTE(v));result.push_back(BYTE(v>>8));};
    append(WORD(fittingPoints(owner,word(22),word(24))));append(FW_NORMAL);result.push_back(0);result.push_back(DEFAULT_CHARSET);
    const auto* face=uiFontFace(active.family);do{append(WORD(*face));}while(*face++);
    while(result.size()%4)result.push_back(0);result.insert(result.end(),bytes+pos,bytes+size);return result;
}
struct State {UiFontSettings settings;HFONT sample{};~State(){if(sample)DeleteObject(sample);}};
bool read(HWND h,UiFontSettings& value){BOOL ok{};value.family=int(SendDlgItemMessageW(h,100,CB_GETCURSEL,0,0));value.points=int(GetDlgItemInt(h,101,&ok,FALSE));return ok&&value.family>=0&&value.family<=3&&value.points>=8&&value.points<=16;}
void preview(HWND h,State& s){UiFontSettings value;if(!read(h,value)){EnableWindow(GetDlgItem(h,IDOK),FALSE);return;}EnableWindow(GetDlgItem(h,IDOK),TRUE);UiFontScope scope(value);HFONT next=createUiFont(GetDpiForWindow(h));SendDlgItemMessageW(h,110,WM_SETFONT,reinterpret_cast<WPARAM>(next),TRUE);if(s.sample)DeleteObject(s.sample);s.sample=next;}
INT_PTR CALLBACK proc(HWND h,UINT m,WPARAM w,LPARAM l){auto* s=reinterpret_cast<State*>(GetWindowLongPtrW(h,DWLP_USER));
    try {
        if(m==WM_INITDIALOG){s=reinterpret_cast<State*>(l);SetWindowLongPtrW(h,DWLP_USER,l);for(int i=0;i<4;++i)SendDlgItemMessageW(h,100,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(uiFontFace(i)));SendDlgItemMessageW(h,100,CB_SETCURSEL,s->settings.family,0);SetDlgItemInt(h,101,s->settings.points,FALSE);preview(h,*s);return TRUE;}
        if(!s)return FALSE;
        if(m==WM_COMMAND){if(LOWORD(w)==IDOK){if(read(h,s->settings))EndDialog(h,IDOK);return TRUE;}if(LOWORD(w)==IDCANCEL){EndDialog(h,IDCANCEL);return TRUE;}
            if(LOWORD(w)==104){SendDlgItemMessageW(h,100,CB_SETCURSEL,0,0);SetDlgItemInt(h,101,9,FALSE);preview(h,*s);return TRUE;}
            if(HIWORD(w)==EN_CHANGE||HIWORD(w)==CBN_SELCHANGE){preview(h,*s);return TRUE;}}
        if(m==WM_CLOSE){EndDialog(h,IDCANCEL);return TRUE;}
    } catch(const std::exception& error) {
        if(m==WM_INITDIALOG) { EndDialog(h,-1); return TRUE; }
        wchar_t buffer[512];
        EnableWindow(GetDlgItem(h,IDOK),FALSE);
        MessageBoxW(h,formatExceptionText(error,buffer),L"フォント設定",MB_OK|MB_ICONERROR);
        return TRUE;
    }
    return FALSE;
}
}
void placeImageDialog(HWND dlg,HWND canvas) {
    RECT area{},window{};
    MONITORINFO monitor{sizeof(monitor)};
    if(!GetWindowRect(GetAncestor(canvas,GA_ROOT),&area) || !GetWindowRect(dlg,&window) ||
       !GetMonitorInfoW(MonitorFromWindow(canvas,MONITOR_DEFAULTTONEAREST),&monitor)) return;
    const auto width=window.right-window.left,height=window.bottom-window.top;
    auto x=monitor.rcWork.right-width;
    if(area.right+width<=monitor.rcWork.right) x=area.right;
    else if(area.left-width>=monitor.rcWork.left) x=area.left-width;
    const auto y=std::clamp(area.top,monitor.rcWork.top,std::max(monitor.rcWork.top,monitor.rcWork.bottom-height));
    SetWindowPos(dlg,nullptr,std::max(x,monitor.rcWork.left),y,0,0,SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOSIZE);
}
INT_PTR appDialogBox(HINSTANCE i,LPCWSTR n,HWND o,DLGPROC p,LPARAM d){auto t=dialogTemplate(i,n,o);return DialogBoxIndirectParamW(i,reinterpret_cast<const DLGTEMPLATE*>(t.data()),o,p,d);}
HWND appCreateDialog(HINSTANCE i,LPCWSTR n,HWND o,DLGPROC p,LPARAM d){auto t=dialogTemplate(i,n,o);return CreateDialogIndirectParamW(i,reinterpret_cast<const DLGTEMPLATE*>(t.data()),o,p,d);}
bool editUiFont(HWND owner,UiFontSettings& settings){State s{settings};auto result=appDialogBox(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(225),owner,proc,reinterpret_cast<LPARAM>(&s));if(result==-1)throw std::runtime_error("フォント設定を開けません。");if(result!=IDOK)return false;settings=s.settings;return true;}
}
