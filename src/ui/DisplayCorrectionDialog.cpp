#include "UiFont.h"
#include "DisplayCorrectionDialog.h"
#include <commctrl.h>
#include <optional>
#include <stdexcept>

namespace aldibas {
namespace {
struct State {DisplayCorrection value;const std::function<void(const DisplayCorrection&)>& preview;bool updating{};};
std::optional<int> number(HWND h,int id){
    wchar_t text[20]{};if(GetWindowTextLengthW(GetDlgItem(h,id))>=20)return {};GetDlgItemTextW(h,id,text,20);
    int whole{},fraction{},digits{};bool dot{},any{};
    for(auto* p=text;*p;++p){if(*p==L'.'&&!dot){dot=true;continue;}if(*p<L'0'||*p>L'9')return {};any=true;if(dot){if(++digits>2)return {};fraction=fraction*10+(*p-L'0');}else{whole=whole*10+(*p-L'0');if(whole>4)return {};}}
    if(!any)return {};if(digits==1)fraction*=10;const auto value=whole*100+fraction;
    if(value<10||value>400)return {};return value;
}
std::optional<DisplayCorrection> read(HWND h){DisplayCorrection s;s.enabled=IsDlgButtonChecked(h,100)==BST_CHECKED;for(int i=0;i<3;++i){auto v=number(h,101+i);if(!v)return {};s.gamma[i]=*v;}return s;}
void value(HWND h,int id,int v){wchar_t text[16]{};swprintf_s(text,L"%d.%02d",v/100,v%100);SetDlgItemTextW(h,id,text);}
void update(HWND h,State& s){if(s.updating)return;auto next=read(h);EnableWindow(GetDlgItem(h,IDOK),next.has_value());
    SetDlgItemTextW(h,111,next?L"1.00は中立です。大きくすると明るく、小さくすると暗く表示します。":L"RGBそれぞれ0.10～4.00（小数2桁まで）を入力してください。");
    if(!next)return;s.value=*next;for(int i=0;i<3;++i)SendDlgItemMessageW(h,201+i,TBM_SETPOS,TRUE,s.value.gamma[i]);s.preview(s.value);InvalidateRect(GetDlgItem(h,110),nullptr,FALSE);
}
void fill(HWND h,State& s,const DisplayCorrection& v){s.updating=true;CheckDlgButton(h,100,v.enabled?BST_CHECKED:BST_UNCHECKED);for(int i=0;i<3;++i)value(h,101+i,v.gamma[i]);s.updating=false;update(h,s);}
void draw(const DRAWITEMSTRUCT& item,const DisplayCorrection& correction){
    std::array<std::uint8_t,16*2*4> pixels{};
    for(int y=0;y<2;++y)for(int x=0;x<16;++x){auto* p=pixels.data()+(y*16+x)*4;p[0]=p[1]=p[2]=std::uint8_t(x*17);p[3]=255;}
    correctDisplayBgra(std::span(pixels).subspan(16*4),16*4,16,1,correction);
    BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=16;info.bmiHeader.biHeight=-2;info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;
    StretchDIBits(item.hDC,item.rcItem.left,item.rcItem.top,item.rcItem.right-item.rcItem.left,item.rcItem.bottom-item.rcItem.top,0,0,16,2,pixels.data(),&info,DIB_RGB_COLORS,SRCCOPY);
}
INT_PTR CALLBACK proc(HWND h,UINT m,WPARAM w,LPARAM l){auto* s=reinterpret_cast<State*>(GetWindowLongPtrW(h,DWLP_USER));
    try {
        if(m==WM_INITDIALOG){s=reinterpret_cast<State*>(l);SetWindowLongPtrW(h,DWLP_USER,l);for(int i=0;i<3;++i){SendDlgItemMessageW(h,201+i,TBM_SETRANGE,TRUE,MAKELPARAM(10,400));SendDlgItemMessageW(h,101+i,EM_SETLIMITTEXT,16,0);}fill(h,*s,s->value);return TRUE;}
        if(!s)return FALSE;
        if(m==WM_DRAWITEM&&w==110){draw(*reinterpret_cast<DRAWITEMSTRUCT*>(l),s->value);return TRUE;}
        if(m==WM_HSCROLL){for(int i=0;i<3;++i)if(reinterpret_cast<HWND>(l)==GetDlgItem(h,201+i)){value(h,101+i,int(SendDlgItemMessageW(h,201+i,TBM_GETPOS,0,0)));return TRUE;}}
        if(m==WM_COMMAND){switch(LOWORD(w)){
            case IDOK:if(auto v=read(h)){s->value=*v;EndDialog(h,IDOK);}return TRUE;
            case IDCANCEL:EndDialog(h,IDCANCEL);return TRUE;
            case 104:fill(h,*s,DisplayCorrection{});return TRUE;
            default:if(LOWORD(w)==100||HIWORD(w)==EN_CHANGE)update(h,*s);break;
        }}
        if(m==WM_CLOSE){EndDialog(h,IDCANCEL);return TRUE;}
    } catch(const std::exception& error) {
        if(s) s->updating=false;
        if(m==WM_INITDIALOG){EndDialog(h,-1);return TRUE;}
        wchar_t buffer[512];
        EnableWindow(GetDlgItem(h,IDOK),FALSE);
        SetDlgItemTextW(h,111,formatExceptionText(error,buffer));
        return TRUE;
    }
    return FALSE;
}
}
bool editDisplayCorrection(HWND owner,DisplayCorrection& settings,const std::function<void(const DisplayCorrection&)>& preview){
    State s{settings,preview};const auto result=appDialogBox(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(224),owner,proc,reinterpret_cast<LPARAM>(&s));
    if(result==-1)throw std::runtime_error("モニター補正を開けません。");if(result!=IDOK)return false;settings=s.value;return true;
}
}
