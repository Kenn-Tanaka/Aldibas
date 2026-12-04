#include "ui/MainFrame.h"
#include "ui/TextOverlay.h"
#include <commctrl.h>
#include <dlgs.h>
#include <ColorDlg.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <fstream>
#include <future>

namespace aldibas {
struct TabTestAccess {
    static const ImageDocument& document(const MainFrame& frame) { return *frame.document_; }
    static const PngImage* preview(const MainFrame& frame) { return frame.compositeSource_; }
    static const CompositeOptions& options(const MainFrame& frame) { return frame.compositeOptions_; }
    static auto box(const MainFrame& frame) { return frame.canvas_.textBox_; }
    static auto sample(const MainFrame& frame) { return frame.canvas_.textSample_; }
    static const View& view(const MainFrame& frame) { return frame.view_; }
    static void select(MainFrame& frame,SelectionMask mask) { frame.setSelection(std::move(mask)); }
};
}
using namespace aldibas;
namespace {
constexpr int InsertText=929;
MainFrame* app{};
HWND frame{};
int step{},ticks{};
bool passed{};
std::filesystem::path settings;
std::optional<PngImage> original,plain,expected;
std::wstring favorite;
constexpr Rect sampleArea{120,15,123,16};
constexpr TextBackgroundRgb expectedSample{75*257,85*257,165*257};

void require(bool condition,const char* message) {
    if(!condition) throw std::runtime_error(message);
}
Rect inkBounds(const TextOverlay& overlay) {
    const auto& buffer=overlay.image.buffer;
    Rect bounds{buffer.width,buffer.height,0,0};
    for(int y=0;y<buffer.height;++y) {
        const auto* row=buffer.row(y);
        for(int x=0;x<buffer.width;++x) {
            const auto* pixel=row+x*buffer.pixelBytes();
            if(pixel[buffer.pixelBytes()-1]==0) continue;
            bounds.left=std::min(bounds.left,x);
            bounds.top=std::min(bounds.top,y);
            bounds.right=std::max(bounds.right,x+1);
            bounds.bottom=std::max(bounds.bottom,y+1);
        }
    }
    return {bounds.left+overlay.x,bounds.top+overlay.y,bounds.right+overlay.x,bounds.bottom+overlay.y};
}
void checkTypography(const PngImage& target) {
    TextOptions options;
    options.font=L"Segoe UI";
    options.text=L"M";
    options.size=24;
    options.x=7;
    options.y=5;
    options.width=140;
    options.height=90;
    auto render=[&] {
        auto overlay=renderTextOverlay(options,target);
        require(overlay.has_value(),"typography sample missing");
        return inkBounds(*overlay);
    };
    const auto standard=render();
    options.widthPercent=50;
    const auto narrow=render();
    options.widthPercent=200;
    const auto wide=render();
    require(narrow.width()<standard.width() && wide.width()>standard.width() &&
        narrow.top==standard.top && wide.top==standard.top &&
        narrow.bottom==standard.bottom && wide.bottom==standard.bottom,"width scale altered height or did not alter width");

    options.text=L"M M";
    const auto wideRun=render();
    options.spacing=8;
    const auto spacedWide=render();
    options.widthPercent=100;
    const auto spaced=render();
    options.spacing=0;
    const auto unspaced=render();
    options.spacing=-3;
    const auto tight=render();
    require(tight.width()<unspaced.width() && spaced.width()>unspaced.width() &&
        std::abs((spacedWide.width()-wideRun.width())-(spaced.width()-unspaced.width()))<=2,
        "spacing was not applied independently of width");

    options.text=L"MM MM";
    options.width=110;
    options.spacing=0;
    const auto singleLine=render();
    options.widthPercent=200;
    require(render().bottom>singleLine.bottom,"wide glyphs did not wrap at the box width");
    options.widthPercent=100;
    options.spacing=16;
    require(render().bottom>singleLine.bottom,"increased spacing did not affect wrapping");
    options.text=L"M\u0301\r\n日本語";
    options.spacing=-64;
    options.widthPercent=175;
    options.width=19;
    options.height=20;
    const auto clipped=render();
    require(clipped.left>=options.x && clipped.top>=options.y &&
        clipped.right<=options.x+options.width && clipped.bottom<=options.y+options.height,
        "scaled text escaped the box");
}
void checkParagraphAndBackground(const PngImage& target) {
    TextOptions options;
    options.font=L"Segoe UI";
    options.text=L"MM\r\n\r\nM";
    options.size=16;
    options.width=120;
    options.height=90;
    options.widthPercent=150;
    auto ink=[&] {
        const auto overlay=renderTextOverlay(options,target);
        require(overlay.has_value(),"paragraph sample missing");
        return inkBounds(*overlay);
    };
    const auto left=ink();
    options.alignment=TextAlignment::Center;
    const auto center=ink();
    options.alignment=TextAlignment::Right;
    const auto right=ink();
    require(center.left>left.left && right.left>center.left &&
        std::abs(center.left+center.right-options.width)<=2 && right.right>=options.width-3 &&
        left.bottom==center.bottom && center.bottom==right.bottom,"line alignment missed the scaled box");
    options.lineSpacingPercent=55;
    const auto tight=ink();
    options.lineSpacingPercent=145;
    const auto loose=ink();
    require(tight.bottom<right.bottom && loose.bottom>right.bottom,"line spacing did not change line positions");

    TextOptions fill;
    fill.background=true;
    fill.x=-4;
    fill.y=5;
    fill.width=20;
    fill.height=17;
    fill.shadow=true;
    fill.backgroundOpacity=0;
    require(!renderTextOverlay(fill,target),"transparent empty box rendered");
    for(int opacity:{50,100}) {
        fill.backgroundOpacity=opacity;
        auto overlay=renderTextOverlay(fill,target);
        require(overlay && overlay->x==0 && overlay->y==5 &&
            overlay->image.buffer.width==16 && overlay->image.buffer.height==17,"background escaped the clipped box");
        const auto& buffer=overlay->image.buffer;
        const auto unit=buffer.depth/8;
        const uint16_t expectedAlpha=buffer.depth==16?(opacity==50?32768:65535):(opacity==50?128:255);
        for(int y=0;y<buffer.height;++y) {
            for(int x=0;x<buffer.width;++x) {
                uint16_t alpha{};
                std::memcpy(&alpha,buffer.row(y)+x*buffer.pixelBytes()+3*unit,unit);
                require(alpha==expectedAlpha,"background opacity was not uniform");
            }
        }
    }
}
void checkPaddingAndSampling(const PngImage& target) {
    TextOptions options;
    options.font=L"Segoe UI";
    options.text=L"MMMM";
    options.size=24;
    options.width=120;
    options.height=60;
    options.paddingLeft=15;
    options.paddingTop=7;
    options.paddingRight=41;
    options.paddingBottom=20;
    options.widthPercent=150;
    options.alignment=TextAlignment::Right;
    auto overlay=renderTextOverlay(options,target);
    require(overlay.has_value(),"padded text did not render");
    const auto ink=inkBounds(*overlay);
    require(ink.left>=15 && ink.top>=7 && ink.right<=79 && ink.bottom<=40,"text escaped padding");
    options.paddingRight=options.width;
    require(!renderTextOverlay(options,target),"text rendered with no content area");
    options.background=true;
    overlay=renderTextOverlay(options,target);
    require(overlay && overlay->image.buffer.width==120 && overlay->image.buffer.height==60,
        "padding shrank the box background");

    TextOptions signedPadding;
    signedPadding.font=options.font;
    signedPadding.text=L"M";
    signedPadding.x=35;
    signedPadding.y=35;
    signedPadding.width=56;
    signedPadding.height=56;
    signedPadding.size=24;
    auto inkForPadding=[&] {
        const auto result=renderTextOverlay(signedPadding,target);
        require(result.has_value(),"signed padding sample missing");
        return inkBounds(*result);
    };
    const auto standard=inkForPadding();
    signedPadding.paddingLeft=-12;
    signedPadding.paddingTop=-16;
    const auto shifted=inkForPadding();
    require(shifted.left==standard.left-12 && shifted.top==standard.top-16 &&
        shifted.left<signedPadding.x && shifted.top<signedPadding.y,"negative padding did not move text past the box");
    signedPadding.alignment=TextAlignment::Right;
    const auto right=inkForPadding();
    signedPadding.paddingRight=-12;
    require(inkForPadding().right==right.right+12,"negative right padding did not extend alignment edge");
    signedPadding.text=L"M\r\nM";
    signedPadding.height=30;
    const auto shortBox=inkForPadding();
    signedPadding.paddingBottom=-25;
    require(inkForPadding().bottom>shortBox.bottom,"negative bottom padding did not extend the text area");

    require(sampleTextBackground(target,sampleArea)==expectedSample,"rectangle mean or alpha weighting incorrect");
    require(!sampleTextBackground(target,{120,15,121,16}) && !sampleTextBackground(target,{0,0,3,1}),
        "single-pixel or fully transparent sample returned a color");
}
BOOL CALLBACK find(HWND hwnd,LPARAM) {
    wchar_t name[48]{};
    GetClassNameW(hwnd,name,_countof(name));
    if(std::wstring_view(name)==L"Aldibas.Frame") frame=hwnd;
    return TRUE;
}
std::wstring selectedFont(HWND dlg) {
    const auto index=SendDlgItemMessageW(dlg,102,CB_GETCURSEL,0,0);
    require(index>=0,"font not selected");
    const auto length=SendDlgItemMessageW(dlg,102,CB_GETLBTEXTLEN,index,0);
    require(length>0,"font name unavailable");
    std::wstring name(size_t(length)+1,L'\0');
    SendDlgItemMessageW(dlg,102,CB_GETLBTEXT,index,reinterpret_cast<LPARAM>(name.data()));
    name.resize(length);
    return name;
}
void setContent(HWND dlg,const wchar_t* text) {
    SetDlgItemInt(dlg,106,18,FALSE);
    SetDlgItemInt(dlg,107,90,FALSE);
    SetDlgItemInt(dlg,117,66,FALSE);
    SetDlgItemInt(dlg,108,5,TRUE);
    SetDlgItemInt(dlg,109,5,TRUE);
    SetDlgItemTextW(dlg,101,text);
}
void enableShadow(HWND dlg) {
    CheckDlgButton(dlg,111,BST_CHECKED);
    SetDlgItemInt(dlg,112,35,TRUE);
    SetDlgItemInt(dlg,113,12,TRUE);
    SetDlgItemInt(dlg,114,4,FALSE);
    SetDlgItemInt(dlg,115,90,FALSE);
    SendMessageW(dlg,WM_COMMAND,MAKEWPARAM(111,BN_CLICKED),0);
}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD) {
    EnumThreadWindows(GetCurrentThreadId(),find,0);
    if(!frame) return;
    auto dlg=GetLastActivePopup(frame);
    const auto popup=GetLastActivePopup(dlg);
    if(popup!=dlg && IsWindowVisible(popup)) dlg=popup;
    const auto& document=TabTestAccess::document(*app);
    auto postOpen=[] { PostMessageW(frame,WM_COMMAND,InsertText,0); };
    auto ready=[&] { return IsWindowEnabled(GetDlgItem(dlg,IDOK)) && TabTestAccess::preview(*app); };
    auto drag=[&](int x,int y,int dx,int dy,bool finish) {
        const auto canvas=FindWindowExW(frame,nullptr,L"Aldibas.Canvas",nullptr);
        const auto& view=TabTestAccess::view(*app);
        POINT start{LONG(std::lround(view.x+x*view.scale)),LONG(std::lround(view.y+y*view.scale))};
        POINT end{LONG(std::lround(view.x+(x+dx)*view.scale)),LONG(std::lround(view.y+(y+dy)*view.scale))};
        SendMessageW(canvas,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(start.x,start.y));
        require(GetCapture()==dlg,"text box did not capture drag");
        MapWindowPoints(canvas,dlg,&end,1);
        SendMessageW(dlg,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(end.x,end.y));
        if(finish) SendMessageW(dlg,WM_LBUTTONUP,0,MAKELPARAM(end.x,end.y));
    };
    try {
        require(++ticks<170,"text workflow timed out");
        switch(step) {
        case 0:
            require((GetMenuState(GetMenu(frame),InsertText,MF_BYCOMMAND)&MF_GRAYED)==0,"text menu unavailable");
            postOpen();
            break;
        case 1:
            if(dlg==frame) return;
            require(GetDlgItem(dlg,101) && !IsWindowEnabled(GetDlgItem(dlg,IDOK)),"blank text can apply");
            require(GetDlgItem(dlg,119) && GetDlgItemInt(dlg,119,nullptr,TRUE)==0 &&
                GetDlgItemInt(dlg,120,nullptr,FALSE)==100,"typography defaults missing");
            require(GetDlgItemInt(dlg,121,nullptr,FALSE)==100 && SendDlgItemMessageW(dlg,122,CB_GETCURSEL,0,0)==0 &&
                IsDlgButtonChecked(dlg,123)==BST_UNCHECKED && GetDlgItemInt(dlg,125,nullptr,FALSE)==50,
                "paragraph and background defaults missing");
            for(int id=126;id<=129;++id)
                require(GetDlgItem(dlg,id) && GetDlgItemInt(dlg,id,nullptr,FALSE)==0,"padding default missing");
            require(SendDlgItemMessageW(dlg,102,CB_GETCOUNT,0,0)>0,"Windows fonts missing");
            favorite=selectedFont(dlg);
            SendMessageW(dlg,WM_COMMAND,104,0);
            require(SendDlgItemMessageW(dlg,103,CB_GETCOUNT,0,0)==1,"favorite not registered");
            setContent(dlg,L"日本語 ABC\r\n2行目");
            break;
        case 2:
            if(!ready()) return;
            require(document.image().buffer.pixels==original->buffer.pixels && !document.canUndo(),"preview changed document");
            plain=*TabTestAccess::preview(*app);
            require(plain->hasAlpha && plain->icc==original->icc && plain->buffer.depth==original->buffer.depth,
                "text overlay depth, alpha or ICC");
            enableShadow(dlg);
            require(!IsWindowEnabled(GetDlgItem(dlg,IDOK)),"stale overlay can apply");
            break;
        case 3: {
            if(!ready()) return;
            const auto& shadow=*TabTestAccess::preview(*app);
            require(shadow.buffer.width>plain->buffer.width && shadow.buffer.height>plain->buffer.height,
                "shadow offset or blur missing from preview");
            SetDlgItemTextW(dlg,119,L"-");
            SendMessageW(dlg,WM_TIMER,1,0);
            require(!IsWindowEnabled(GetDlgItem(dlg,IDOK)) && TabTestAccess::preview(*app)==&shadow,
                "invalid spacing changed the previous preview");
            SetDlgItemInt(dlg,119,0,TRUE);
            SetDlgItemInt(dlg,120,401,FALSE);
            SendMessageW(dlg,WM_TIMER,1,0);
            require(!IsWindowEnabled(GetDlgItem(dlg,IDOK)) && TabTestAccess::preview(*app)==&shadow,
                "invalid scale changed the previous preview");
            SetDlgItemInt(dlg,120,100,FALSE);
            SetDlgItemInt(dlg,107,0,FALSE);
            SendMessageW(dlg,WM_TIMER,1,0);
            require(!IsWindowEnabled(GetDlgItem(dlg,IDOK)) && TabTestAccess::preview(*app)==&shadow,
                "invalid width changed the previous preview");
            SendMessageW(dlg,WM_COMMAND,IDCANCEL,0);
            break;
        }
        case 4:
            if(dlg!=frame) return;
            require(!TabTestAccess::preview(*app) && !TabTestAccess::box(*app) && !document.canUndo() &&
                document.image().buffer.pixels==original->buffer.pixels,"cancel changed document");
            require(loadAppSettings(settings).textFonts==std::vector{favorite},"favorite not persisted");
            postOpen();
            break;
        case 5:
            if(dlg==frame) return;
            require(SendDlgItemMessageW(dlg,103,CB_GETCOUNT,0,0)==1 && selectedFont(dlg)==favorite,
                "reopening lost favorite");
            setContent(dlg,L"横書き\r\nTe\u0301xt");
            SetDlgItemInt(dlg,119,8,TRUE);
            SetDlgItemTextW(dlg,119,L"-2");
            SetDlgItemInt(dlg,120,150,FALSE);
            SetDlgItemInt(dlg,121,150,FALSE);
            SendDlgItemMessageW(dlg,122,CB_SETCURSEL,1,0);
            SendMessageW(dlg,WM_COMMAND,MAKEWPARAM(122,CBN_SELCHANGE),0);
            SetDlgItemTextW(dlg,126,L"-4");
            SetDlgItemTextW(dlg,127,L"-2");
            SetDlgItemInt(dlg,128,3,FALSE);
            SetDlgItemInt(dlg,129,1,FALSE);
            CheckDlgButton(dlg,123,BST_CHECKED);
            SendMessageW(dlg,WM_COMMAND,MAKEWPARAM(123,BN_CLICKED),0);
            enableShadow(dlg);
            break;
        case 6: {
            if(!ready()) return;
            const auto beforeMove=TabTestAccess::options(*app);
            TextOptions textOptions;
            textOptions.font=favorite;
            textOptions.text=L"横書き\r\nTe\u0301xt";
            textOptions.size=18;
            textOptions.width=90;
            textOptions.height=66;
            textOptions.x=5;
            textOptions.y=5;
            textOptions.spacing=-2;
            textOptions.widthPercent=150;
            textOptions.lineSpacingPercent=150;
            textOptions.alignment=TextAlignment::Center;
            textOptions.paddingLeft=-4;
            textOptions.paddingTop=-2;
            textOptions.paddingRight=3;
            textOptions.paddingBottom=1;
            textOptions.background=true;
            textOptions.shadow=true;
            textOptions.shadowX=35;
            textOptions.shadowY=12;
            textOptions.shadowOpacity=90;
            const auto latest=std::async(std::launch::async,[&] { return renderTextOverlay(textOptions,*original); }).get();
            require(latest && latest->x==beforeMove.x && latest->y==beforeMove.y &&
                latest->image.buffer.pixels==TabTestAccess::preview(*app)->buffer.pixels,
                "latest typography settings did not reach the preview");
            drag(16,16,9,7,true);
            const auto moved=TabTestAccess::box(*app);
            require(moved && moved->left==14 && moved->top==12 &&
                TabTestAccess::options(*app).x==beforeMove.x+9 && TabTestAccess::options(*app).y==beforeMove.y+7,
                "box and preview did not move together");
            require(GetDlgItemInt(dlg,108,nullptr,TRUE)==14 && GetDlgItemInt(dlg,109,nullptr,TRUE)==12,
                "drag position did not update fields");
            const auto movedOptions=TabTestAccess::options(*app);
            drag(14,12,-3,-4,false);
            const auto resized=TabTestAccess::box(*app);
            require(resized && resized->left==11 && resized->top==8 &&
                resized->right==moved->right && resized->bottom==moved->bottom &&
                TabTestAccess::preview(*app) && TabTestAccess::options(*app).x==movedOptions.x-3 &&
                TabTestAccess::options(*app).y==movedOptions.y-4,
                "text preview stayed at the old origin during top-left resize");
            ReleaseCapture();
            require(TabTestAccess::options(*app).x==movedOptions.x && TabTestAccess::options(*app).y==movedOptions.y,
                "preview origin was not restored after capture loss");
            drag(104,78,12,-18,false);
            require(GetDlgItemInt(dlg,107,nullptr,FALSE)==102 && GetDlgItemInt(dlg,117,nullptr,FALSE)==48,
                "corner did not change both dimensions");
            ReleaseCapture();
            require(GetDlgItemInt(dlg,107,nullptr,FALSE)==90 && GetDlgItemInt(dlg,117,nullptr,FALSE)==66,
                "capture loss did not restore dimensions");
            drag(104,78,12,-18,true);
            require(GetDlgItemInt(dlg,107,nullptr,FALSE)==102 && GetDlgItemInt(dlg,117,nullptr,FALSE)==48,
                "corner resize did not finish");
            PostMessageW(dlg,WM_COMMAND,118,0);
            break;
        }
        case 7:
            if(!GetDlgItem(dlg,COLOR_RED) || GetDlgItem(dlg,118)) return;
            SetDlgItemInt(dlg,COLOR_RED,220,FALSE);
            SetDlgItemInt(dlg,COLOR_GREEN,33,FALSE);
            SetDlgItemInt(dlg,COLOR_BLUE,90,FALSE);
            SendMessageW(dlg,WM_COMMAND,IDOK,0);
            break;
        case 8: {
            if(!GetDlgItem(dlg,118) || !ready()) return;
            const auto* source=TabTestAccess::preview(*app);
            const auto& buffer=source->buffer;
            bool colored{};
            for(size_t i=0;i<buffer.pixels.size();i+=buffer.pixelBytes()) {
                std::uint16_t red{},green{};
                const auto unit=buffer.depth/8;
                std::memcpy(&red,buffer.pixels.data()+i+2*unit,unit);
                std::memcpy(&green,buffer.pixels.data()+i+unit,unit);
                colored|=red>green;
            }
            require(colored,"selected shadow color was not rendered");
            const auto options=TabTestAccess::options(*app);
            expected=compositeTile(*original,*source,options,{0,0,160,100});
            require(expected->buffer.pixels!=original->buffer.pixels,"text candidate is invisible");
            SendMessageW(dlg,WM_COMMAND,IDOK,0);
            break;
        }
        case 9:
            if(dlg!=frame) return;
            require(document.canUndo() && document.image().buffer.pixels==expected->buffer.pixels &&
                document.image().icc==original->icc && document.image().resolution==original->resolution,
                "committed text differs from preview or metadata was lost");
            SendMessageW(frame,WM_COMMAND,116,0);
            require(!document.canUndo() && document.canRedo() &&
                document.image().buffer.pixels==original->buffer.pixels,"text should have one Undo");
            SendMessageW(frame,WM_COMMAND,117,0);
            require(document.image().buffer.pixels==expected->buffer.pixels,"Redo failed");
            SendMessageW(frame,WM_COMMAND,116,0);
            TabTestAccess::select(*app,SelectionMask{{8,8,38,38},true,{},{}});
            postOpen();
            break;
        case 10:
            if(dlg==frame) return;
            setContent(dlg,L"");
            CheckDlgButton(dlg,123,BST_CHECKED);
            SendMessageW(dlg,WM_COMMAND,MAKEWPARAM(123,BN_CLICKED),0);
            require(IsWindowEnabled(GetDlgItem(dlg,124)) && IsWindowEnabled(GetDlgItem(dlg,125)),
                "background controls stayed disabled");
            break;
        case 11:
            if(!ready()) return;
            SendMessageW(dlg,WM_COMMAND,MAKEWPARAM(130,BN_CLICKED),0);
            require(!TabTestAccess::preview(*app) && !IsWindowEnabled(GetDlgItem(dlg,IDOK)),
                "sampling did not show the original and disable apply");
            drag(123,16,-3,-1,false);
            require(TabTestAccess::sample(*app).has_value(),"sampling rectangle missing");
            ReleaseCapture();
            require(ready() && !TabTestAccess::sample(*app),"capture loss did not restore the preview");
            SendMessageW(dlg,WM_COMMAND,MAKEWPARAM(130,BN_CLICKED),0);
            drag(123,16,-3,-1,true);
            require(!IsWindowEnabled(GetDlgItem(dlg,IDOK)),"old fill can apply while sampling");
            break;
        case 12: {
            if(!ready()) return;
            const auto& options=TabTestAccess::options(*app);
            require(options.mask.ellipse,"background preview has no elliptical selection");
            const auto& source=*TabTestAccess::preview(*app);
            const auto unit=source.buffer.depth/8;
            for(int c=0;c<3;++c) {
                uint16_t component{};
                std::memcpy(&component,source.buffer.row(0)+c*unit,unit);
                require(component==(unit==2?expectedSample[2-c]:expectedSample[2-c]/257),
                    "sampled color did not reach background");
            }
            expected=compositeTile(*original,source,options,{0,0,160,100});
            const auto& b=expected->buffer;
            const auto alphaByte=b.pixelBytes()-1;
            require(b.row(23)[23*b.pixelBytes()+alphaByte]>0 &&
                b.row(8)[8*b.pixelBytes()+alphaByte]==0 &&
                b.row(39)[39*b.pixelBytes()+alphaByte]==0,"background escaped the elliptical selection");
            SendMessageW(dlg,WM_COMMAND,IDOK,0);
            break;
        }
        case 13:
            if(dlg!=frame) return;
            require(document.canUndo() && document.image().buffer.pixels==expected->buffer.pixels,
                "background-only commit differed from preview");
            SendMessageW(frame,WM_COMMAND,116,0);
            require(!document.canUndo() && document.image().buffer.pixels==original->buffer.pixels,
                "background-only commit should have one Undo");
            passed=true;
            KillTimer(nullptr,timer);
            DestroyWindow(frame);
            break;
        }
        ++step;
    } catch(const std::exception& error) {
        std::fprintf(stderr,"text step %d: %s\n",step,error.what());
        KillTimer(nullptr,timer);
        if(dlg && dlg!=frame) SendMessageW(dlg,WM_COMMAND,IDCANCEL,0);
        PostQuitMessage(1);
    }
}
}

int wmain(int argc,wchar_t** argv) {
    if(argc!=2 || FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED))) return 2;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const auto folder=std::filesystem::temp_directory_path()/(L"aldibas-text-"+std::to_wstring(GetCurrentProcessId()));
    struct Cleanup {
        std::filesystem::path path;
        ~Cleanup(){std::error_code e;std::filesystem::remove_all(path,e);}
    } cleanup{folder};
    int result=1;
    try {
        std::filesystem::create_directories(folder);
        settings=folder/L"settings.ini";
        const auto path=folder/L"canvas.png";
        PngImage image{ImageBuffer(160,100,_wtoi(argv[1])),true,{}};
        const std::array<uint8_t,4> bgra[]{ {210,100,30,255}, {30,40,210,85}, {5,255,5,0} };
        const auto unit=image.buffer.depth/8;
        for(int x=sampleArea.left;x<sampleArea.right;++x)
            for(int c=0;c<4;++c) {
                const uint16_t component=uint16_t(bgra[x-sampleArea.left][c]*(unit==2?257u:1u));
                std::memcpy(image.buffer.row(sampleArea.top)+x*image.buffer.pixelBytes()+c*unit,&component,unit);
            }
        wchar_t root[MAX_PATH]{};
        GetWindowsDirectoryW(root,MAX_PATH);
        std::ifstream profile(std::filesystem::path(root)/L"System32/spool/drivers/color/sRGB Color Space Profile.icm",std::ios::binary);
        image.icc.assign(std::istreambuf_iterator<char>(profile),{});
        require(!image.icc.empty(),"sRGB profile missing");
        image.resolution=ImageResolution{300,150};
        WicImageIO io;
        io.save(path,image);
        original=io.load(path);
        std::async(std::launch::async,[&] {
            checkTypography(*original);
            checkParagraphAndBackground(*original);
            checkPaddingAndSampling(*original);
        }).get();
        MainFrame main(settings);
        app=&main;
        require(SetTimer(nullptr,0,100,drive)!=0,"workflow timer");
        result=main.run(GetModuleHandleW(nullptr),SW_HIDE,path.c_str());
    } catch(const std::exception& error) {
        std::fprintf(stderr,"%s\n",error.what());
    }
    CoUninitialize();
    return passed?result:1;
}
