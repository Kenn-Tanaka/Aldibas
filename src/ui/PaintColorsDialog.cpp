#include "UiFont.h"
#include "ScreenColor.h"
#include "ScreenImage.h"
#include "PaintColorsDialog.h"
#include <commctrl.h>
#include <format>

namespace aldibas {
namespace {
struct Settings {
    PaintColors baseline,current;
    int depth;
    WicImageIO& io;
    const std::vector<std::uint8_t>& icc;
    DisplayCorrection correction;
    bool updating{},valid{true};
};
bool read(HWND dlg,Settings& settings) {
    auto candidate=settings.baseline;
    const unsigned maximum=settings.depth==16?65535:255;
    for(int i=0;i<6;++i) {
        BOOL ok{};
        auto value=GetDlgItemInt(dlg,101+i,&ok,FALSE);
        if(!ok || value>maximum || GetWindowTextLengthW(GetDlgItem(dlg,101+i))>=16) {
            settings.valid=false; EnableWindow(GetDlgItem(dlg,IDOK),FALSE);
            auto text=std::format(L"RGBは0～{}の整数で指定してください。",maximum);
            SetDlgItemTextW(dlg,109,text.c_str()); return false;
        }
        auto& color=i<3?candidate.foreground:candidate.background;
        if(value!=color.sample(i%3,settings.depth)) color.setSample(i%3,value,settings.depth);
    }
    settings.current=candidate; settings.valid=true;
    EnableWindow(GetDlgItem(dlg,IDOK),TRUE);
    auto text=std::format(L"{}bit RGB（0～{}） / 数値は画像の色空間",settings.depth,maximum);
    SetDlgItemTextW(dlg,109,text.c_str());
    InvalidateRect(GetDlgItem(dlg,107),nullptr,FALSE); InvalidateRect(GetDlgItem(dlg,108),nullptr,FALSE);
    return true;
}
void write(HWND dlg,Settings& settings) {
    settings.updating=true;
    settings.baseline=settings.current;
    for(int i=0;i<6;++i) {
        const auto& color=i<3?settings.current.foreground:settings.current.background;
        SetDlgItemInt(dlg,101+i,color.sample(i%3,settings.depth),FALSE);
    }
    settings.updating=false; read(dlg,settings);
}
void draw(const DRAWITEMSTRUCT& item,Settings& settings) {
    const auto& color=item.CtlID==107?settings.current.foreground:settings.current.background;
    try {
        PngImage image{ImageBuffer(1,1,settings.depth),false,settings.icc};
        const int unit=settings.depth/8;
        for(int c=0;c<4;++c) {
            const auto value=std::uint16_t(c==3?(settings.depth==16?65535:255):color.sample(2-c,settings.depth));
            std::memcpy(image.buffer.pixels.data()+c*unit,&value,unit);
        }
        drawScreenImage(settings.io,image,item.hwndItem,item.hDC,item.rcItem,item.rcItem,settings.correction);
    } catch(const std::exception&) {
        FillRect(item.hDC,&item.rcItem,GetSysColorBrush(COLOR_BTNFACE));
        auto rect=item.rcItem;
        DrawTextW(item.hDC,L"表示不可",-1,&rect,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
    }
    FrameRect(item.hDC,&item.rcItem,GetSysColorBrush(COLOR_WINDOWFRAME));
}
INT_PTR CALLBACK procedure(HWND dlg,UINT msg,WPARAM w,LPARAM l) {
    if(msg==WM_INITDIALOG) {
        auto& settings=*reinterpret_cast<Settings*>(l);
        SetWindowLongPtrW(dlg,DWLP_USER,l);
        for(int i=0;i<6;++i) {
            SendDlgItemMessageW(dlg,201+i,UDM_SETBUDDY,reinterpret_cast<WPARAM>(GetDlgItem(dlg,101+i)),0);
            SendDlgItemMessageW(dlg,201+i,UDM_SETRANGE32,0,settings.depth==16?65535:255);
        }
        write(dlg,settings); return TRUE;
    }
    auto* settings=reinterpret_cast<Settings*>(GetWindowLongPtrW(dlg,DWLP_USER));
    if(!settings) return FALSE;
    screenColorMessage(settings->io,dlg,msg,w);
    try {
        if(msg==WM_DRAWITEM && (w==107 || w==108)) { draw(*reinterpret_cast<DRAWITEMSTRUCT*>(l),*settings); return TRUE; }
        if(msg==WM_CLOSE || (msg==WM_COMMAND && LOWORD(w)==IDCANCEL)) { EndDialog(dlg,IDCANCEL); return TRUE; }
        if(msg!=WM_COMMAND || settings->updating) return FALSE;
        const int id=LOWORD(w);
        if(id>=101 && id<=106 && HIWORD(w)==EN_CHANGE) { read(dlg,*settings); return TRUE; }
        if(id==110 || id==111) {
            if(id==110) settings->current.swap(); else settings->current.reset();
            write(dlg,*settings); return TRUE;
        }
        if(id==IDOK) { if(read(dlg,*settings)) EndDialog(dlg,IDOK); return TRUE; }
    } catch(const std::exception&) {
        settings->valid=false; EnableWindow(GetDlgItem(dlg,IDOK),FALSE);
        SetDlgItemTextW(dlg,109,L"色の設定を完了できません。入力を確認してください。");
        return TRUE;
    }
    return FALSE;
}
}
bool editPaintColors(HWND owner,WicImageIO& io,PaintColors& colors,int depth,const std::vector<std::uint8_t>& icc,const DisplayCorrection& correction) {
    Settings settings{colors,colors,depth,io,icc,correction};
    auto result=appDialogBox(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(212),owner,procedure,reinterpret_cast<LPARAM>(&settings));
    if(result==-1) throw std::runtime_error("描画色・背景色の設定を開けません。");
    if(result!=IDOK) return false;
    colors=settings.current; return true;
}
}
