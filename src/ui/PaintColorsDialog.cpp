#include "UiFont.h"
#include "ScreenColor.h"
#include "ScreenImage.h"
#include "PaintColorsDialog.h"
#include "ColorPicker.h"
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
    auto rect=item.rcItem;
    FillRect(item.hDC,&rect,GetSysColorBrush(COLOR_BTNFACE));
    DrawEdge(item.hDC,&rect,EDGE_RAISED,BF_RECT|BF_ADJUST);
    InflateRect(&rect,-4,-2);
    try {
        PngImage image{ImageBuffer(1,1,settings.depth),false,settings.icc};
        const int unit=settings.depth/8;
        for(int c=0;c<4;++c) {
            const auto value=std::uint16_t(c==3?(settings.depth==16?65535:255):color.sample(2-c,settings.depth));
            std::memcpy(image.buffer.pixels.data()+c*unit,&value,unit);
        }
        drawScreenImage(settings.io,image,item.hwndItem,item.hDC,rect,rect,settings.correction);
    } catch(const std::exception&) {
        FillRect(item.hDC,&item.rcItem,GetSysColorBrush(COLOR_BTNFACE));
        DrawTextW(item.hDC,L"表示不可",-1,&rect,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
    }
    if(item.itemState&ODS_FOCUS) DrawFocusRect(item.hDC,&rect);
}
void pick(HWND dlg,Settings& settings,bool foreground) {
    if(!read(dlg,settings)) return;
    auto& color=foreground?settings.current.foreground:settings.current.background;
    PngImage document{ImageBuffer(1,1,16),false,settings.icc};
    const std::uint16_t bgra[]{color.rgb[2],color.rgb[1],color.rgb[0],65535};
    std::memcpy(document.buffer.pixels.data(),bgra,sizeof(bgra));
    PngImage srgb{ImageBuffer(1,1,8),false,{}};
    srgb=prepareCompositeSource(document,srgb);
    auto& pixel=srgb.buffer.pixels;
    const PickerRgb initial{pixel[2],pixel[1],pixel[0]};
    const auto chosen=chooseRgbColor(dlg,initial);
    if(!chosen || *chosen==initial) return;
    for(int c=0;c<3;++c) pixel[2-c]=(*chosen)[c];
    const auto converted=prepareCompositeSource(srgb,document);
    for(int c=0;c<3;++c) std::memcpy(&color.rgb[c],converted.buffer.pixels.data()+2*(2-c),2);
    write(dlg,settings);
}
INT_PTR CALLBACK procedure(HWND dlg,UINT msg,WPARAM w,LPARAM l) {
    try {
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
        if(msg==WM_DRAWITEM && (w==107 || w==108)) { draw(*reinterpret_cast<DRAWITEMSTRUCT*>(l),*settings); return TRUE; }
        if(!IsWindowEnabled(dlg)) return FALSE;
        if(msg==WM_CLOSE || (msg==WM_COMMAND && LOWORD(w)==IDCANCEL)) { EndDialog(dlg,IDCANCEL); return TRUE; }
        if(msg!=WM_COMMAND || settings->updating) return FALSE;
        const int id=LOWORD(w);
        if(id>=101 && id<=106 && HIWORD(w)==EN_CHANGE) { read(dlg,*settings); return TRUE; }
        if((id==107 || id==108) && HIWORD(w)==BN_CLICKED) { pick(dlg,*settings,id==107); return TRUE; }
        if(id==110 || id==111) {
            if(id==110) settings->current.swap(); else settings->current.reset();
            write(dlg,*settings); return TRUE;
        }
        if(id==IDOK) { if(read(dlg,*settings)) EndDialog(dlg,IDOK); return TRUE; }
    } catch(const std::exception&) {
        if(auto* settings=reinterpret_cast<Settings*>(GetWindowLongPtrW(dlg,DWLP_USER))) {
            settings->updating=false; settings->valid=false;
        }
        if(msg==WM_INITDIALOG) { EndDialog(dlg,-1); return TRUE; }
        EnableWindow(GetDlgItem(dlg,IDOK),FALSE);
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
