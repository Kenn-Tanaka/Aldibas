#include "UiFont.h"
#include "LicenseDialog.h"
#include "ScreenColor.h"
#include "ScreenImage.h"
#include "BatchExportDialog.h"
#include "CommandCompatibility.h"
#include "GeometryDialog.h"
#include "app/Version.h"
#include "app/Resources.h"
#include "MainFrame.h"
#include "Clipboard.h"
#include "PaintColorsDialog.h"
#include "CompositeDialog.h"
#include "FilterDialog.h"
#include "GridDialog.h"
#include "ImageInfoDialog.h"
#include "ScreenCapture.h"
#include "io/ProcessMemory.h"
#include "io/OwnedTemporaryFile.h"
#include "Wallpaper.h"
#include "SaveDefaultsDialog.h"
#include "RecentFilesDialog.h"
#include "DisplayCorrectionDialog.h"
#include "core/Histogram.h"
#include <windowsx.h>
#include <commdlg.h>
#include <shellapi.h>
#include <commctrl.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <future>
#include <chrono>
#include <numbers>

namespace aldibas {
#ifdef ALDIBAS_TEST_JPEG_PREVIEW_WAIT
void testJpegPreviewWait();
#endif
namespace {
constexpr UINT TonePreviewMessage = WM_APP + 1;
constexpr UINT_PTR SprayTimer=2;
enum Command : WORD { NoTool=800, ViewportCopy=119, ImageInfo=173, FullScreen=178, ToolbarToggle=180, StatusToggle=181, ZoomTool=801, ZoomQuick=177, Zoom6=145, Zoom13=146, Zoom25=147, Zoom50=148, Zoom75=149, Zoom100=150, Zoom133=151, Zoom150=152, Zoom200=153, Zoom300=154, Zoom400=155, Zoom800=156, Zoom1600=157, MaskOverlay=168, MaskImage=169, SelectionBoundary=171, PixelGrid=172, GridToggle=924, GridOptions=925, SimilarSelect=906, SelectionReplace=910, SelectionAdd=911, SelectionSubtract=912, SelectionIntersect=913, SelectionInvert=914, NumericSelection=905, RectSelect=902, EllipseSelect=903, PolygonSelect=904, New=102, Duplicate=199, ClearHistory=138, HistorySettings=185, CustomCurve=127, Gamma=124, Hue=125, Saturation=126, Open=103, Close=104, Save=105, SaveOptions=106, SaveAs=107, Exit=115, Undo=116, Redo=117,
                      Brightness=123, FlipH=130, FlipV=131, Resize=132, Right90=134, HalfTurn=135, Left90=136, Paste=110, Copy=111, CopyAll=118, Switch=900, Crop=120, Clear=122, Fit=141, ZoomIn=142, ZoomOut=143, Eyedropper=806, PaintColorSettings=915, SwapPaintColors=916, ResetPaintColors=917, Pen=805,LinePen=918,Fill=919,BrushOptions=920,Spray=921,UndoPen=922,ThreePointCrop=923,Composite=803,FilterSharpen=402,FilterGaussian=403,FilterAverage=404,FilterMedian=405,FilterNoise=406,FilterInvert=407,FilterMosaic=409,FilterSobel=410,FilterCustom=411,FilterBlur=414,FilterMotion=415,FilterSg=416,FilterSgDetail=417,FilterHampel=418,PixelInfo=175,ImageHistogramWindow=174,ChannelNormal=158,ChannelR=159,ChannelG=160,ChannelB=161,ChannelH=162,ChannelL=163,ChannelS=164,ChannelY=165,ChannelCb=166,ChannelCr=167 };
constexpr Command Capture=static_cast<Command>(109),Wallpaper=static_cast<Command>(114),ArbitraryRotate=static_cast<Command>(133);
constexpr Command CloseAll=static_cast<Command>(197),MinimizeAll=static_cast<Command>(198);
constexpr Command CommonSaveSettings=static_cast<Command>(186);
constexpr Command RecentSettings=static_cast<Command>(187);
constexpr Command PreviousTab=static_cast<Command>(901),TabList=static_cast<Command>(960);
constexpr Command BatchPrepare=static_cast<Command>(962);
constexpr Command About=static_cast<Command>(205);
constexpr Command LicenseInfo=static_cast<Command>(206);
constexpr Command FontSettings=static_cast<Command>(191);
constexpr Command MonitorCorrection=static_cast<Command>(188);
constexpr int RecentFirst=940;
struct Action { Command id; int group; const wchar_t* label; BYTE mods; WORD key; const wchar_t* button; };
constexpr Action actions[] = {
    {ImageInfo,2,L"画像情報…\tCtrl+D",FCONTROL,'D',nullptr},
    {FullScreen,2,L"全画面表示\tShift+F9",FSHIFT,VK_F9,nullptr},
    {ToolbarToggle,2,L"ツールバーを表示\tF9",0,VK_F9,nullptr},
    {StatusToggle,2,L"ステータスバーを表示\tF8",0,VK_F8,nullptr},
    {ZoomTool,2,L"ズームツール",0,0,nullptr},
    {ZoomQuick,2,L"100%と800%を切替\tCtrl+Q",FCONTROL,'Q',nullptr},
    {Zoom6,2,L"6%",0,0,nullptr},
    {Zoom13,2,L"13%",0,0,nullptr},
    {Zoom25,2,L"25%",0,0,nullptr},
    {Zoom50,2,L"50%",0,0,nullptr},
    {Zoom75,2,L"75%",0,0,nullptr},
    {Zoom100,2,L"100%",0,0,nullptr},
    {Zoom133,2,L"133%",0,0,nullptr},
    {Zoom150,2,L"150%",0,0,nullptr},
    {Zoom200,2,L"200%",0,0,nullptr},
    {Zoom300,2,L"300%",0,0,nullptr},
    {Zoom400,2,L"400%",0,0,nullptr},
    {Zoom800,2,L"800%",0,0,nullptr},
    {Zoom1600,2,L"1600%",0,0,nullptr},
    {ChannelNormal,2,L"通常表示\tCtrl+0",FCONTROL,'0',nullptr},
    {ChannelR,2,L"R（赤）\tCtrl+1",FCONTROL,'1',nullptr},
    {ChannelG,2,L"G（緑）\tCtrl+2",FCONTROL,'2',nullptr},
    {ChannelB,2,L"B（青）\tCtrl+3",FCONTROL,'3',nullptr},
    {ChannelH,2,L"H（色相）\tCtrl+4",FCONTROL,'4',nullptr},
    {ChannelL,2,L"L（明度）\tCtrl+5",FCONTROL,'5',nullptr},
    {ChannelS,2,L"S（彩度）\tCtrl+6",FCONTROL,'6',nullptr},
    {ChannelY,2,L"Y（輝度）\tCtrl+7",FCONTROL,'7',nullptr},
    {ChannelCb,2,L"Cb（色差青）\tCtrl+8",FCONTROL,'8',nullptr},
    {ChannelCr,2,L"Cr（色差赤）\tCtrl+9",FCONTROL,'9',nullptr},
    {PixelInfo,2,L"ピクセル情報…\tF2",0,VK_F2,nullptr},
    {ImageHistogramWindow,2,L"RGB・輝度ヒストグラム…\tF3",0,VK_F3,nullptr},
    {GridToggle,2,L"グリッドを表示",0,0,nullptr},
    {GridOptions,2,L"グリッドの設定…",0,0,nullptr},
    {SelectionBoundary,2,L"選択領域境界線を表示\tF5",0,VK_F5,nullptr},
    {PixelGrid,2,L"拡大時にピクセル枠線を表示",0,0,nullptr},
    {MaskOverlay,2,L"マスク表示\tShift+1",FSHIFT,'1',nullptr},
    {MaskImage,2,L"マスク画像\tShift+2",FSHIFT,'2',nullptr},
    {FilterSharpen,5,L"シャープ…",0,0,nullptr},
    {FilterGaussian,5,L"平滑化（Gaussian）…",0,0,nullptr},
    {FilterAverage,5,L"平均化…",0,0,nullptr},
    {FilterBlur,5,L"ぼかし…",0,0,nullptr},
    {FilterMedian,5,L"中間値（メディアン）…",0,0,nullptr},
    {FilterNoise,5,L"ノイズを加える…",0,0,nullptr},
    {FilterSobel,5,L"輪郭検出（Sobel）…",0,0,nullptr},
    {FilterMosaic,5,L"モザイク…",0,0,nullptr},
    {FilterInvert,5,L"階調反転…",0,0,nullptr},
    {FilterMotion,5,L"ぶれ…",0,0,nullptr},
    {FilterCustom,5,L"カスタム畳み込み…",0,0,nullptr},
    {FilterSg,5,L"SG平滑化…",0,0,nullptr},
    {FilterSgDetail,5,L"SG微分・輪郭・強調…",0,0,nullptr},
    {FilterHampel,5,L"Hampel（外れ値の選択除去）…",0,0,nullptr},
    {NoTool,1,L"マウス操作ツールを解除",0,0,nullptr},
    {RectSelect,1,L"矩形で選択",0,0,nullptr},
    {EllipseSelect,1,L"楕円で選択",0,0,nullptr},
    {PolygonSelect,1,L"多角形で選択",0,0,nullptr},
    {SimilarSelect,1,L"近似色で選択…",0,0,nullptr},
    {Eyedropper,1,L"スポイト",0,0,L"スポイト"},
    {Pen,1,L"ペン",0,0,L"ペン"},
    {LinePen,1,L"直線ペン",0,0,nullptr},
    {Fill,1,L"塗りつぶし",0,0,nullptr},
    {Spray,1,L"スプレー",0,0,nullptr},
    {UndoPen,1,L"アンドゥペン（直前編集の前へ）",0,0,nullptr},
    {ThreePointCrop,1,L"3点で傾きを補正して切り抜く…",0,0,L"3点切抜き"},
    {Composite,1,L"別の画像を合成…",0,0,nullptr},
    {NumericSelection,1,L"選択範囲を数値指定…",0,0,nullptr},
    {SelectionReplace,1,L"新しい範囲に置換",0,0,nullptr},
    {SelectionAdd,1,L"範囲を追加",0,0,nullptr},
    {SelectionSubtract,1,L"範囲から削除",0,0,nullptr},
    {SelectionIntersect,1,L"共通範囲だけ残す",0,0,nullptr},
    {SelectionInvert,1,L"選択範囲を反転",0,0,nullptr},
    {New,0,L"新規画像(&N)…\tCtrl+N",FCONTROL,'N',nullptr},
    {Open,0,L"開く(&O)…\tCtrl+O",FCONTROL,'O',L"開く"},
    {Save,0,L"上書き保存(&S)\tCtrl+S",FCONTROL,'S',L"保存"},
    {SaveAs,0,L"名前を付けて保存(&A)…",0,0,nullptr},
    {SaveOptions,0,L"パラメータを変更して保存…",0,0,nullptr},
    {Capture,0,L"スクリーンキャプチャー…",0,0,nullptr},
    {Wallpaper,0,L"壁紙にする…",0,0,nullptr},
    {Close,0,L"画像を閉じる(&C)\tCtrl+F4",FCONTROL,VK_F4,nullptr},
    {BatchPrepare,0,L"タブの画像を一括書き出し…",0,0,nullptr},
    {Exit,0,L"終了(&X)",0,0,nullptr},
    {Undo,1,L"元に戻す(&U)\tCtrl+Z",FCONTROL,'Z',L"元に戻す"},
    {Redo,1,L"やり直す(&R)\tCtrl+Shift+Z",FCONTROL|FSHIFT,'Z',L"やり直す"},
    {ClearHistory,1,L"編集履歴を解放…",0,0,nullptr},
    {Copy,1,L"コピー\tCtrl+C",FCONTROL,'C',nullptr},
    {CopyAll,1,L"画像全体をコピー",0,0,nullptr},
    {ViewportCopy,1,L"表示中の範囲を新しい画像へ",0,0,nullptr},
    {Paste,1,L"新しい画像として貼り付け\tCtrl+V",FCONTROL,'V',nullptr},
    {PreviousTab,4,L"前の画像\tCtrl+Shift+Tab",FCONTROL|FSHIFT,VK_TAB,nullptr},
    {TabList,4,L"画像の一覧…",0,0,nullptr},
    {Switch,4,L"次の画像\tCtrl+Tab",FCONTROL,VK_TAB,nullptr},
    {CloseAll,4,L"すべて閉じる(&C)",0,0,nullptr},
    {MinimizeAll,4,L"すべてアイコン化(&I)",0,0,nullptr},
    {Duplicate,4,L"画像を複製(&D)\tCtrl+W",FCONTROL,'W',nullptr},
    {Resize,1,L"サイズ変更…",0,0,nullptr},
    {ArbitraryRotate,1,L"角度を指定して回転…",0,0,nullptr},
    {FlipH,1,L"左右反転",0,0,nullptr},
    {FlipV,1,L"上下反転",0,0,nullptr},
    {Right90,1,L"右へ90度回転",0,0,nullptr},
    {Left90,1,L"左へ90度回転",0,0,nullptr},
    {HalfTurn,1,L"180度回転",0,0,nullptr},
    {Crop,1,L"選択範囲で切り抜く\tEnter",0,VK_RETURN,L"切り抜く"},
    {Clear,1,L"選択を解除\tEsc",0,VK_ESCAPE,nullptr},
    {Brightness,1,L"色調整(&L)…\tCtrl+B",FCONTROL,'B',nullptr},
    {CustomCurve,1,L"カスタムトーンカーブ…",0,0,nullptr},
    {HistorySettings,3,L"Undo履歴の設定…",0,0,nullptr},
    {CommonSaveSettings,3,L"共通の保存設定…",0,0,nullptr},
    {RecentSettings,3,L"ファイル履歴の設定…",0,0,nullptr},
    {About,6,L"バージョン情報(&A)…",0,0,nullptr},
    {LicenseInfo,6,L"ライセンス・謝辞(&L)…",0,0,nullptr},
    {FontSettings,3,L"フォント設定…",0,0,nullptr},
    {MonitorCorrection,3,L"モニター補正（表示ガンマ）…",0,0,nullptr},
    {PaintColorSettings,3,L"描画色・背景色…",0,0,nullptr},
    {SwapPaintColors,3,L"描画色と背景色を交換",0,0,nullptr},
    {ResetPaintColors,3,L"描画色を黒・背景色を白に戻す",0,0,nullptr},
    {BrushOptions,3,L"ペン・塗りつぶしの設定…",0,0,nullptr},
    {Fit,2,L"全体を表示\tCtrl+A",FCONTROL,'A',L"全体表示"},
    {ZoomIn,2,L"拡大\tCtrl+I",FCONTROL,'I',nullptr},
    {ZoomOut,2,L"縮小\tCtrl+Shift+I",FCONTROL|FSHIFT,'I',nullptr}
};
std::wstring message(const std::exception& ex) {
    if (dynamic_cast<const std::bad_alloc*>(&ex)) return L"画像を処理するメモリを確保できません。";
    const char* s = ex.what();
    const int size = MultiByteToWideChar(CP_UTF8, 0, s, -1, nullptr, 0);
    if (!size) return L"操作を完了できませんでした。";
    std::wstring result(size, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s, -1, result.data(), size);
    result.pop_back();
    return result;
}
INT_PTR CALLBACK aboutDialog(HWND h,UINT m,WPARAM w,LPARAM){
    if(m==WM_INITDIALOG){SetDlgItemTextW(h,100,L"Aldibas  " ALDIBAS_VERSION_WIDE);return TRUE;}
    if(m==WM_CLOSE||(m==WM_COMMAND&&(LOWORD(w)==IDOK||LOWORD(w)==IDCANCEL))){EndDialog(h,IDOK);return TRUE;}
    return FALSE;
}
struct SimilarOptions { int tolerance; bool contiguous; };
struct BrushOptionsData { BrushSettings brush; int tolerance; };
INT_PTR CALLBACK brushDialog(HWND dlg,UINT msg,WPARAM w,LPARAM l) {
    if(msg==WM_INITDIALOG) {
        SetWindowLongPtrW(dlg,DWLP_USER,l);
        auto& data=*reinterpret_cast<BrushOptionsData*>(l);
        for(int id:{101,102,104,106}) {
            SendDlgItemMessageW(dlg,id+100,UDM_SETBUDDY,reinterpret_cast<WPARAM>(GetDlgItem(dlg,id)),0);
            SendDlgItemMessageW(dlg,id+100,UDM_SETRANGE32,id==101 || id==106?1:0,id==101?256:100);
        }
        SetDlgItemInt(dlg,101,data.brush.width,FALSE); SetDlgItemInt(dlg,102,data.brush.opacity,FALSE); SetDlgItemInt(dlg,104,data.tolerance,FALSE);
        SetDlgItemInt(dlg,106,data.brush.density,FALSE); CheckDlgButton(dlg,105,data.brush.accumulate?BST_CHECKED:BST_UNCHECKED);
        for(auto label:{L"丸",L"四角"}) SendDlgItemMessageW(dlg,103,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(label));
        SendDlgItemMessageW(dlg,103,CB_SETCURSEL,data.brush.square?1:0,0); return TRUE;
    }
    if(msg==WM_COMMAND && LOWORD(w)==IDOK) {
        BOOL a{},b{},c{},d{};
        auto width=GetDlgItemInt(dlg,101,&a,FALSE),opacity=GetDlgItemInt(dlg,102,&b,FALSE),tolerance=GetDlgItemInt(dlg,104,&c,FALSE);
        auto density=GetDlgItemInt(dlg,106,&d,FALSE);
        auto shape=SendDlgItemMessageW(dlg,103,CB_GETCURSEL,0,0);
        if(!a || !b || !c || !d || width<1 || width>256 || opacity>100 || tolerance>100 || density<1 || density>100 || shape<0 || shape>1) {
            MessageBoxW(dlg,L"太さは1～256、不透明度と許容差は0～100、スプレー密度は1～100で指定してください。",L"描画設定",MB_ICONINFORMATION); return TRUE;
        }
        *reinterpret_cast<BrushOptionsData*>(GetWindowLongPtrW(dlg,DWLP_USER))={{int(width),int(opacity),shape==1,IsDlgButtonChecked(dlg,105)==BST_CHECKED,int(density)},int(tolerance)};
        EndDialog(dlg,IDOK); return TRUE;
    }
    if(msg==WM_CLOSE || (msg==WM_COMMAND && LOWORD(w)==IDCANCEL)) { EndDialog(dlg,IDCANCEL); return TRUE; }
    return FALSE;
}
INT_PTR CALLBACK similarDialog(HWND dlg,UINT msg,WPARAM w,LPARAM l) {
    if (msg==WM_INITDIALOG) {
        SetWindowLongPtrW(dlg,DWLP_USER,l);
        auto& options=*reinterpret_cast<SimilarOptions*>(l);
        SendDlgItemMessageW(dlg,201,UDM_SETBUDDY,reinterpret_cast<WPARAM>(GetDlgItem(dlg,101)),0);
        SendDlgItemMessageW(dlg,201,UDM_SETRANGE32,0,100);
        SetDlgItemInt(dlg,101,options.tolerance,FALSE);
        SendDlgItemMessageW(dlg,201,UDM_SETPOS32,0,options.tolerance);
        CheckDlgButton(dlg,102,options.contiguous?BST_CHECKED:BST_UNCHECKED);
        return TRUE;
    }
    if(msg==WM_COMMAND && LOWORD(w)==IDOK) {
        BOOL valid{}; auto value=GetDlgItemInt(dlg,101,&valid,FALSE);
        if (!valid || value>100) { MessageBoxW(dlg,L"許容差は0～100%で指定してください。",L"近似色選択",MB_ICONINFORMATION); return TRUE; }
        auto& options=*reinterpret_cast<SimilarOptions*>(GetWindowLongPtrW(dlg,DWLP_USER));
        options={int(value),IsDlgButtonChecked(dlg,102)==BST_CHECKED};
        EndDialog(dlg,IDOK); return TRUE;
    }
    if(msg==WM_CLOSE || (msg==WM_COMMAND && LOWORD(w)==IDCANCEL)) { EndDialog(dlg,IDCANCEL); return TRUE; }
    return FALSE;
}
struct NewImageOptions { int width{800},height{600},depth{8}; bool transparent{}; };
INT_PTR CALLBACK newImageDialog(HWND dlg,UINT msg,WPARAM w,LPARAM l) {
    if (msg==WM_INITDIALOG) {
        SetWindowLongPtrW(dlg,DWLP_USER,l);
        const auto& options=*reinterpret_cast<NewImageOptions*>(l);
        SetDlgItemInt(dlg,101,options.width,FALSE);
        SetDlgItemInt(dlg,102,options.height,FALSE);
        for (auto label:{L"8bit / チャンネル",L"16bit / チャンネル"})
            SendDlgItemMessageW(dlg,103,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(label));
        SendDlgItemMessageW(dlg,103,CB_SETCURSEL,options.depth==16?1:0,0);
        CheckDlgButton(dlg,104,options.transparent?BST_CHECKED:BST_UNCHECKED);
        return TRUE;
    }
    if (msg==WM_COMMAND && LOWORD(w)==IDOK) {
        BOOL validWidth{},validHeight{};
        auto width=GetDlgItemInt(dlg,101,&validWidth,FALSE);
        auto height=GetDlgItemInt(dlg,102,&validHeight,FALSE);
        auto index=SendDlgItemMessageW(dlg,103,CB_GETCURSEL,0,0);
        int depth=index==1?16:8;
        constexpr size_t maxBytes=2ull*1024*1024*1024;
        if (!validWidth || !validHeight || !width || !height || width>INT_MAX || height>INT_MAX ||
            index<0 || index>1 || size_t(width)*(depth/2)>maxBytes/height) {
            MessageBoxW(dlg,L"幅と高さは1以上で指定してください。展開後の画像サイズは2 GiBまでです。",L"新規画像",MB_ICONINFORMATION);
            return TRUE;
        }
        auto& options=*reinterpret_cast<NewImageOptions*>(GetWindowLongPtrW(dlg,DWLP_USER));
        options={int(width),int(height),depth,IsDlgButtonChecked(dlg,104)==BST_CHECKED};
        EndDialog(dlg,IDOK);
        return TRUE;
    }
    if (msg==WM_CLOSE || (msg==WM_COMMAND && LOWORD(w)==IDCANCEL)) { EndDialog(dlg,IDCANCEL); return TRUE; }
    return FALSE;
}
INT_PTR CALLBACK historyDialog(HWND dlg, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_INITDIALOG) {
        SetWindowLongPtrW(dlg,DWLP_USER,l);
        SetDlgItemInt(dlg,101,*reinterpret_cast<unsigned*>(l),FALSE);
        return TRUE;
    }
    if (msg == WM_COMMAND && LOWORD(w) == IDOK) {
        BOOL valid{};
        unsigned value=GetDlgItemInt(dlg,101,&valid,FALSE);
        if (!valid || !value || value>65536) {
            MessageBoxW(dlg,L"1〜65536 MiBの整数で指定してください。",L"Aldibas",MB_ICONINFORMATION);
            return TRUE;
        }
        *reinterpret_cast<unsigned*>(GetWindowLongPtrW(dlg,DWLP_USER))=value;
        EndDialog(dlg,IDOK);
        return TRUE;
    }
    if (msg==WM_CLOSE || (msg==WM_COMMAND && LOWORD(w)==IDCANCEL)) {
        EndDialog(dlg,IDCANCEL);
        return TRUE;
    }
    return FALSE;
}
struct IndexedDialogState { IndexedOptions* options; bool gif; };
INT_PTR CALLBACK indexedDialog(HWND dlg,UINT msg,WPARAM w,LPARAM l) {
    if (msg==WM_INITDIALOG) {
        SetWindowLongPtrW(dlg,DWLP_USER,l);
        auto& state=*reinterpret_cast<IndexedDialogState*>(l);
        auto& options=*state.options;
        if (state.gif) { ShowWindow(GetDlgItem(dlg,105),SW_HIDE); ShowWindow(GetDlgItem(dlg,102),SW_HIDE); }
        auto format=GetDlgItem(dlg,102);
        SendMessageW(format,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(L"フルカラー（PNG）"));
        SendMessageW(format,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(L"256色パレット"));
        SendMessageW(format,CB_SETCURSEL,options.png8?1:0,0);
        auto dither=GetDlgItem(dlg,103);
        for (auto label:{L"なし",L"規則的",L"誤差拡散"})
            SendMessageW(dither,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(label));
        SendMessageW(dither,CB_SETCURSEL,options.dither,0);
        CheckDlgButton(dlg,101,options.interlaced?BST_CHECKED:BST_UNCHECKED);
        CheckDlgButton(dlg,104,options.transparency?BST_CHECKED:BST_UNCHECKED);
        return TRUE;
    }
    if (msg==WM_COMMAND && LOWORD(w)==IDOK) {
        auto format=static_cast<int>(SendMessageW(GetDlgItem(dlg,102),CB_GETCURSEL,0,0));
        auto dither=static_cast<int>(SendMessageW(GetDlgItem(dlg,103),CB_GETCURSEL,0,0));
        if (format<0 || format>1 || dither<0 || dither>2) {
            MessageBoxW(dlg,L"保存形式またはディザリングを選択してください。",L"Aldibas",MB_ICONINFORMATION);
            return TRUE;
        }
        auto& state=*reinterpret_cast<IndexedDialogState*>(GetWindowLongPtrW(dlg,DWLP_USER));
        auto& options=*state.options;
        options.png8=format==1;
        options.dither=dither;
        options.interlaced=IsDlgButtonChecked(dlg,101)==BST_CHECKED;
        options.transparency=IsDlgButtonChecked(dlg,104)==BST_CHECKED;
        EndDialog(dlg,IDOK);
        return TRUE;
    }
    if (msg==WM_CLOSE || (msg==WM_COMMAND && LOWORD(w)==IDCANCEL)) { EndDialog(dlg,IDCANCEL); return TRUE; }
    return FALSE;
}
INT_PTR CALLBACK webpDialog(HWND dlg, UINT msg, WPARAM w, LPARAM l) {
    if (msg==WM_INITDIALOG) {
        SetWindowLongPtrW(dlg,DWLP_USER,l);
        auto& options=*reinterpret_cast<WebPOptions*>(l);
        auto mode=GetDlgItem(dlg,101);
        SendMessageW(mode,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(L"非可逆（通常）"));
        SendMessageW(mode,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(L"可逆（ロスレス）"));
        SendMessageW(mode,CB_SETCURSEL,options.lossless ? 1 : 0,0);
        SetDlgItemInt(dlg,102,UINT(options.quality),FALSE);
        auto method=GetDlgItem(dlg,103);
        for (int i=0;i<=6;++i) {
            wchar_t label[32]{};
            swprintf_s(label,L"%d",i);
            SendMessageW(method,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(label));
        }
        SendMessageW(method,CB_SETCURSEL,options.method,0);
        return TRUE;
    }
    if (msg==WM_COMMAND && LOWORD(w)==IDOK) {
        BOOL valid{};
        const auto quality=GetDlgItemInt(dlg,102,&valid,FALSE);
        const auto method=static_cast<int>(SendMessageW(GetDlgItem(dlg,103),CB_GETCURSEL,0,0));
        const auto mode=static_cast<int>(SendMessageW(GetDlgItem(dlg,101),CB_GETCURSEL,0,0));
        if (!valid || quality>100 || method<0 || method>6 || mode<0 || mode>1) {
            MessageBoxW(dlg,L"品質は0〜100、圧縮効率は0〜6で指定してください。",L"Aldibas",MB_ICONINFORMATION);
            return TRUE;
        }
        auto& options=*reinterpret_cast<WebPOptions*>(GetWindowLongPtrW(dlg,DWLP_USER));
        options.quality=static_cast<int>(quality);
        options.method=method;
        options.lossless=mode==1;
        EndDialog(dlg,IDOK);
        return TRUE;
    }
    if (msg==WM_CLOSE || (msg==WM_COMMAND && LOWORD(w)==IDCANCEL)) {
        EndDialog(dlg,IDCANCEL);
        return TRUE;
    }
    return FALSE;
}
struct WebPSaveProgress {
    const PngImage& image;
    std::filesystem::path path;
    WebPOptions options;
    std::stop_source stop;
    std::future<void> job;
    std::exception_ptr error;
    bool stopping{};
    ~WebPSaveProgress(){stop.request_stop();if(job.valid())job.wait();}
};
INT_PTR CALLBACK webpSaveProgress(HWND dlg,UINT msg,WPARAM w,LPARAM l){
    auto* state=reinterpret_cast<WebPSaveProgress*>(GetWindowLongPtrW(dlg,DWLP_USER));
    if(msg==WM_INITDIALOG){
        state=reinterpret_cast<WebPSaveProgress*>(l);SetWindowLongPtrW(dlg,DWLP_USER,l);
        try{
            auto stop=state->stop.get_token();
            state->job=std::async(std::launch::async,[state,stop]{
                check(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED),"保存処理を初期化できません。");
                struct Guard{~Guard(){CoUninitialize();}} guard;
                WicImageIO io;io.save(state->path,state->image,false,{},1,state->options,{},stop);
            });
            if(!SetTimer(dlg,1,20,nullptr))throw std::runtime_error("保存処理の監視を開始できません。");
        }catch(...){state->error=std::current_exception();state->stop.request_stop();EndDialog(dlg,-1);}
        return TRUE;
    }
    if(!state)return FALSE;
    if(msg==WM_TIMER && w==1 && state->job.valid() && state->job.wait_for(std::chrono::seconds(0))==std::future_status::ready){
        KillTimer(dlg,1);
        try{state->job.get();EndDialog(dlg,IDOK);}
        catch(const OperationCancelled&){EndDialog(dlg,IDCANCEL);}
        catch(...){state->error=std::current_exception();EndDialog(dlg,-1);}
        return TRUE;
    }
    if(msg==WM_CLOSE || (msg==WM_COMMAND && LOWORD(w)==IDCANCEL)){
        if(!state->stopping){state->stopping=true;state->stop.request_stop();EnableWindow(GetDlgItem(dlg,IDCANCEL),FALSE);SetDlgItemTextW(dlg,100,L"中止を要求しました。処理の終了を待っています…");}
        return TRUE;
    }
    return FALSE;
}

struct JpegPreviewResult {
    PngImage image;
    std::uintmax_t bytes;
    unsigned generation;
    std::unique_ptr<OwnedTemporaryFile> output;
};
struct JpegDialogState {
    const PngImage& image;
    WicImageIO& io;
    JpegOptions options;
    DisplayCorrection correction;
    COLORREF customColors[16]{};
    std::filesystem::path temporary;
    std::unique_ptr<OwnedTemporaryFile> output;
    std::future<JpegPreviewResult> job;
    std::stop_source stop;
    std::optional<PngImage> decoded;
    unsigned generation{}, ready{};
    bool pending{}, zoom{}, initializing{true}, closing{};
    POINT pan{}, drag{};
    bool previewOnly{};
    uint64_t sourceId{};
    std::uintmax_t bytes{};
    ~JpegDialogState() {
        stop.request_stop();
        if (job.valid()) job.wait();
    }
};

void requestJpegPreview(HWND dlg,JpegDialogState& state) {
    state.stop.request_stop();
    ++state.generation;
    state.pending=true;
    state.decoded.reset();
    EnableWindow(GetDlgItem(dlg,IDOK),FALSE);
    SetDlgItemTextW(dlg,107,L"圧縮結果を計算中…");
    InvalidateRect(GetDlgItem(dlg,105),nullptr,FALSE);
    SetTimer(dlg,1,80,nullptr);
}

LRESULT CALLBACK jpegPreviewProc(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR data) {
    auto& state=*reinterpret_cast<JpegDialogState*>(data);
    if (msg==WM_LBUTTONDOWN && state.zoom) { state.drag={GET_X_LPARAM(l),GET_Y_LPARAM(l)}; SetCapture(hwnd); }
    if (msg==WM_MOUSEMOVE && GetCapture()==hwnd) {
        POINT point{GET_X_LPARAM(l),GET_Y_LPARAM(l)};
        state.pan.x+=point.x-state.drag.x; state.pan.y+=point.y-state.drag.y; state.drag=point;
        InvalidateRect(hwnd,nullptr,FALSE);
    }
    if (msg==WM_LBUTTONUP && GetCapture()==hwnd) ReleaseCapture();
    if (msg==WM_NCDESTROY) RemoveWindowSubclass(hwnd,jpegPreviewProc,1);
    return DefSubclassProc(hwnd,msg,w,l);
}

INT_PTR CALLBACK jpegDialog(HWND dlg, UINT msg, WPARAM w, LPARAM l) {
    if (msg==WM_INITDIALOG) {
        SetWindowLongPtrW(dlg,DWLP_USER,l);
        auto& state=*reinterpret_cast<JpegDialogState*>(l);
        SetScrollRange(GetDlgItem(dlg,106),SB_CTL,1,100,TRUE);
        SetScrollPos(GetDlgItem(dlg,106),SB_CTL,state.options.quality,TRUE);
        SetDlgItemInt(dlg,101,state.options.quality,FALSE);
        for (auto label : {L"4:4:4",L"4:2:2",L"4:2:0"})
            SendDlgItemMessageW(dlg,102,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(label));
        SendDlgItemMessageW(dlg,102,CB_SETCURSEL,state.options.sampling,0);
        CheckDlgButton(dlg,103,state.options.progressive ? BST_CHECKED : BST_UNCHECKED);
        SetWindowSubclass(GetDlgItem(dlg,105),jpegPreviewProc,1,reinterpret_cast<DWORD_PTR>(&state));
        if(state.previewOnly){SetWindowTextW(dlg,std::format(L"代表タブ [{}] のJPEGプレビュー・共通設定",state.sourceId).c_str());SetDlgItemTextW(dlg,IDOK,L"設定を採用");}
        state.initializing=false;
        requestJpegPreview(dlg,state);
        return TRUE;
    }
    auto* state=reinterpret_cast<JpegDialogState*>(GetWindowLongPtrW(dlg,DWLP_USER));
    if (!state) return FALSE;
    if (state->initializing) return FALSE;
    if(state->closing){
        if(msg==WM_TIMER && w==1 && (!state->job.valid() || state->job.wait_for(std::chrono::seconds(0))==std::future_status::ready)){
            if(state->job.valid()){try{state->job.get();}catch(...){}}
            KillTimer(dlg,1);EndDialog(dlg,IDCANCEL);
        }
        if(msg==WM_CLOSE || msg==WM_COMMAND || (msg==WM_TIMER && w==1))return TRUE;
        return FALSE;
    }
    screenColorMessage(state->io,dlg,msg,w);
    if (msg==WM_TIMER && w==1) {
        try {
            if (state->job.valid() && state->job.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
                try {
                auto result=state->job.get();
                if (result.generation==state->generation && !state->pending) {
                    state->decoded.emplace(std::move(result.image));
                    state->ready=result.generation;state->bytes=result.bytes;
                    state->output=std::move(result.output);
                    state->temporary=state->output->path();
                    auto label=std::format(L"{} bytes ({:.2f} KiB)",result.bytes,result.bytes/1024.0);
                    SetDlgItemTextW(dlg,107,label.c_str());
                    EnableWindow(GetDlgItem(dlg,IDOK),TRUE);
                    InvalidateRect(GetDlgItem(dlg,105),nullptr,FALSE);
                }
                } catch (const OperationCancelled&) {}
            }
            if (!state->job.valid() && state->pending) {
                state->pending=false;
                auto options=state->options;
                auto folder=std::filesystem::absolute(state->temporary).parent_path();
                auto image=&state->image;
                unsigned generation=state->generation;
                state->stop=std::stop_source{};auto stop=state->stop.get_token();
                state->job=std::async(std::launch::async,[options,folder,image,generation,stop] {
                    check(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED),"プレビューを初期化できません。");
                    struct ComGuard { ~ComGuard(){ CoUninitialize(); } } guard;
                    GUID id{};check(CoCreateGuid(&id),"プレビュー名を作成できません。");
                    wchar_t name[40]{};StringFromGUID2(id,name,40);
                    auto output=std::make_unique<OwnedTemporaryFile>(folder/(std::wstring(name)+L".jpg"),true);
                    encodeJpegHandle(output->handle(),*image,options,stop);
                    checkCancellation(stop);
                    if(!FlushFileBuffers(output->handle()))check(HRESULT_FROM_WIN32(GetLastError()),"プレビューを確定できません。");
                    WicImageIO io;
#ifdef ALDIBAS_TEST_JPEG_PREVIEW_WAIT
                    testJpegPreviewWait();
#endif
                    auto decoded=io.loadJpegHandle(output->handle());
                    checkCancellation(stop);
                    LARGE_INTEGER size{};if(!GetFileSizeEx(output->handle(),&size))check(HRESULT_FROM_WIN32(GetLastError()),"プレビューのサイズを取得できません。");
                    return JpegPreviewResult{std::move(decoded),static_cast<std::uintmax_t>(size.QuadPart),generation,std::move(output)};
                });
            }
        } catch (const std::exception& ex) {
            SetDlgItemTextW(dlg,107,message(ex).c_str());
            EnableWindow(GetDlgItem(dlg,IDOK),FALSE);
        }
        return TRUE;
    }
    if (msg==WM_DRAWITEM && w==105) {
        auto& item=*reinterpret_cast<DRAWITEMSTRUCT*>(l);
        FillRect(item.hDC,&item.rcItem,GetSysColorBrush(COLOR_3DFACE));
        if (!state->decoded) return TRUE;
        try {
            const auto& image=*state->decoded;
            const auto& src=image.buffer;
            int width=item.rcItem.right,height=item.rcItem.bottom;
            double scale=state->zoom ? 1.0 : std::min(double(width)/src.width,double(height)/src.height);
            int dw=std::max(1,int(src.width*scale)),dh=std::max(1,int(src.height*scale));
            int dx=(width-dw)/2,dy=(height-dh)/2;
            if (state->zoom) {
                dx=std::clamp(dx+int(state->pan.x),std::min(0,width-dw),std::max(0,width-dw));
                dy=std::clamp(dy+int(state->pan.y),std::min(0,height-dh),std::max(0,height-dh));
            }
            drawScreenImage(state->io,image,item.hwndItem,item.hDC,{dx,dy,dx+dw,dy+dh},item.rcItem,state->correction);
        } catch (const std::exception& ex) { SetDlgItemTextW(dlg,107,message(ex).c_str()); }
        return TRUE;
    }
    if (msg==WM_HSCROLL && reinterpret_cast<HWND>(l)==GetDlgItem(dlg,106)) {
        int pos=GetScrollPos(GetDlgItem(dlg,106),SB_CTL);
        switch (LOWORD(w)) {
        case SB_LINELEFT: --pos; break; case SB_LINERIGHT: ++pos; break;
        case SB_PAGELEFT: pos-=10; break; case SB_PAGERIGHT: pos+=10; break;
        case SB_LEFT: pos=1; break; case SB_RIGHT: pos=100; break;
        case SB_THUMBTRACK: case SB_THUMBPOSITION: pos=HIWORD(w); break;
        default: return TRUE;
        }
        SetDlgItemInt(dlg,101,std::clamp(pos,1,100),FALSE);
        return TRUE;
    }
    if (msg==WM_CLOSE || (msg==WM_COMMAND && LOWORD(w)==IDCANCEL)) {
        state->stop.request_stop();state->pending=false;state->closing=true;
        for(int id:{101,102,103,104,105,106,108,IDOK,IDCANCEL})EnableWindow(GetDlgItem(dlg,id),FALSE);
        SetDlgItemTextW(dlg,107,L"中止中… 処理の終了を待っています");
        if(!state->job.valid() || state->job.wait_for(std::chrono::seconds(0))==std::future_status::ready){
            if(state->job.valid()){try{state->job.get();}catch(...){}}
            KillTimer(dlg,1);EndDialog(dlg,IDCANCEL);
        }else if(!SetTimer(dlg,1,20,nullptr))EndDialog(dlg,IDCANCEL);
        return TRUE;
    }
    if (msg!=WM_COMMAND) return FALSE;
    if (LOWORD(w)==108) {
        state->zoom=IsDlgButtonChecked(dlg,108)==BST_CHECKED; state->pan={};
        InvalidateRect(GetDlgItem(dlg,105),nullptr,FALSE); return TRUE;
    }
    if (LOWORD(w)==IDOK) {
        if (IsWindowEnabled(GetDlgItem(dlg,IDOK)) && state->ready==state->generation) EndDialog(dlg,IDOK);
        return TRUE;
    }
    if (LOWORD(w)==104) {
        auto& bg=state->options.background;
        CHOOSECOLORW cc{sizeof(cc)};
        cc.hwndOwner=dlg; cc.rgbResult=RGB(bg[0],bg[1],bg[2]); cc.lpCustColors=state->customColors;
        cc.Flags=CC_RGBINIT|CC_FULLOPEN;
        if (ChooseColorW(&cc)) {
            bg={GetRValue(cc.rgbResult),GetGValue(cc.rgbResult),GetBValue(cc.rgbResult)};
            requestJpegPreview(dlg,*state);
        }
        return TRUE;
    }
    if ((LOWORD(w)==101 && HIWORD(w)==EN_CHANGE) ||
        (LOWORD(w)==102 && HIWORD(w)==CBN_SELCHANGE) || LOWORD(w)==103) {
        BOOL valid{};
        UINT quality=GetDlgItemInt(dlg,101,&valid,FALSE);
        if (!valid || quality<1 || quality>100) {
            state->stop.request_stop();
            ++state->generation; state->pending=false; state->decoded.reset();
            EnableWindow(GetDlgItem(dlg,IDOK),FALSE);
            SetDlgItemTextW(dlg,107,L"品質は1〜100で入力してください。");
            InvalidateRect(GetDlgItem(dlg,105),nullptr,FALSE);
            return TRUE;
        }
        state->options.quality=int(quality);
        state->options.sampling=std::max(0,int(SendDlgItemMessageW(dlg,102,CB_GETCURSEL,0,0)));
        state->options.progressive=IsDlgButtonChecked(dlg,103)==BST_CHECKED;
        SetScrollPos(GetDlgItem(dlg,106),SB_CTL,int(quality),TRUE);
        requestJpegPreview(dlg,*state);
        return TRUE;
    }
    return FALSE;
}

bool hasTransparency(const PngImage& image) {
    if (!image.hasAlpha) return false;
    const int unit=image.buffer.depth/8;
    for (size_t pos=3*unit;pos<image.buffer.pixels.size();pos+=4*unit)
        if (image.buffer.pixels[pos]!=255 || (unit==2 && image.buffer.pixels[pos+1]!=255)) return true;
    return false;
}

INT_PTR CALLBACK tiffDialog(HWND dlg, UINT msg, WPARAM w, LPARAM l) {
    if (msg==WM_INITDIALOG) {
        SetWindowLongPtrW(dlg,DWLP_USER,l);
        for (auto name : {L"非圧縮",L"LZW",L"ZIP"})
            SendDlgItemMessageW(dlg,101,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(name));
        SendDlgItemMessageW(dlg,101,CB_SETCURSEL,*reinterpret_cast<int*>(l),0);
        return TRUE;
    }
    if (msg==WM_COMMAND && LOWORD(w)==IDOK) {
        *reinterpret_cast<int*>(GetWindowLongPtrW(dlg,DWLP_USER))=int(SendDlgItemMessageW(dlg,101,CB_GETCURSEL,0,0));
        EndDialog(dlg,IDOK); return TRUE;
    }
    if (msg==WM_CLOSE || (msg==WM_COMMAND && LOWORD(w)==IDCANCEL)) { EndDialog(dlg,IDCANCEL); return TRUE; }
    return FALSE;
}
using Knots = std::array<double,5>;
constexpr Knots identity{0,.25,.5,.75,1};
constexpr UINT CurvePreviewMessage=WM_APP+2;
struct CurveSettings {
    bool pending{};
    std::array<Knots,4> channels{identity,identity,identity,identity};
    int channel{}, dragged{-1};
    bool smooth{};
};

double evaluate(const Knots& points, double input, bool smooth) {
    const double position=input*4;
    const int i=std::min(3,int(position));
    const double t=position-i, a=points[i], b=points[i+1];
    if (!smooth) return std::lerp(a,b,t);
    // Cubic Hermite spline with one-sided slopes at the endpoints.
    const double left=i ? (b-points[i-1])/2 : b-a;
    const double right=i<3 ? (points[i+2]-a)/2 : b-a;
    const double result=std::lerp(a,b,t*t*(3-2*t)) + t*(1-t)*((1-t)*left-t*right);
    return std::clamp(result,0.0,1.0);
}

std::array<std::vector<std::uint16_t>,3> customCurves(const CurveSettings& settings, int depth) {
    const int maximum=(1<<depth)-1;
    std::array<std::vector<std::uint16_t>,3> curves;
    for (int c=0;c<3;++c) {
        curves[c].resize(maximum+1);
        for (int i=0;i<=maximum;++i) {
            double master=evaluate(settings.channels[0],double(i)/maximum,settings.smooth);
            curves[c][i]=static_cast<std::uint16_t>(std::lround(maximum*
                evaluate(settings.channels[c+1],master,settings.smooth)));
        }
    }
    return curves;
}

void scheduleCurvePreview(HWND dlg, CurveSettings& settings) {
    if (!settings.pending) settings.pending=SetTimer(dlg,1,25,nullptr)!=0;
}

LRESULT CALLBACK curveGraph(HWND hwnd, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
    auto& settings=*reinterpret_cast<CurveSettings*>(data);
    if (msg==WM_LBUTTONDOWN || (msg==WM_MOUSEMOVE && GetCapture()==hwnd)) {
        RECT area{};
        GetClientRect(hwnd,&area);
        if (area.right<=1 || area.bottom<=1) return 0;
        if (msg==WM_LBUTTONDOWN) {
            settings.dragged=std::clamp(int(std::lround(4.0*GET_X_LPARAM(l)/(area.right-1))),0,4);
            SetCapture(hwnd);
        }
        if (settings.dragged>=0)
            settings.channels[settings.channel][settings.dragged]=std::clamp(1.0-double(GET_Y_LPARAM(l))/(area.bottom-1),0.0,1.0);
        InvalidateRect(hwnd,nullptr,FALSE);
        scheduleCurvePreview(GetParent(hwnd),settings);
        return 0;
    }
    if (msg==WM_LBUTTONUP && GetCapture()==hwnd) ReleaseCapture();
    if (msg==WM_CAPTURECHANGED) settings.dragged=-1;
    if (msg==WM_NCDESTROY) RemoveWindowSubclass(hwnd,curveGraph,1);
    return DefSubclassProc(hwnd,msg,w,l);
}

INT_PTR CALLBACK curveDialog(HWND dlg, UINT msg, WPARAM w, LPARAM l) {
    if (msg==WM_INITDIALOG) {
        SetWindowLongPtrW(dlg,DWLP_USER,l);
        for (auto name : {L"RGB全体",L"赤",L"緑",L"青"})
            SendDlgItemMessageW(dlg,101,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(name));
        SendDlgItemMessageW(dlg,101,CB_SETCURSEL,0,0);
        SetWindowSubclass(GetDlgItem(dlg,103),curveGraph,1,l);
        return TRUE;
    }
    auto* settings=reinterpret_cast<CurveSettings*>(GetWindowLongPtrW(dlg,DWLP_USER));
    if (!settings) return FALSE;
    if (msg==WM_TIMER && w==1) {
        KillTimer(dlg,1);
        settings->pending=false;
        SendMessageW(GetParent(dlg),CurvePreviewMessage,0,reinterpret_cast<LPARAM>(settings));
        return TRUE;
    }
    if (msg==WM_DRAWITEM && w==103) {
        auto& item=*reinterpret_cast<DRAWITEMSTRUCT*>(l);
        FillRect(item.hDC,&item.rcItem,GetSysColorBrush(COLOR_WINDOW));
        int width=item.rcItem.right-1,height=item.rcItem.bottom-1;
        if (width<1 || height<1) return TRUE;
        auto& points=settings->channels[settings->channel];
        for (int x=0;x<=width;++x) {
            int y=int(std::lround(height*(1-evaluate(points,double(x)/width,settings->smooth))));
            if (!x) MoveToEx(item.hDC,x,y,nullptr);
            else LineTo(item.hDC,x,y);
        }
        for (int i=0;i<5;++i) {
            int x=i*width/4,y=int(std::lround(height*(1-points[i])));
            Ellipse(item.hDC,x-4,y-4,x+5,y+5);
        }
        return TRUE;
    }
    if (msg==WM_CLOSE) { EndDialog(dlg,IDCANCEL); return TRUE; }
    if (msg!=WM_COMMAND) return FALSE;
    switch (LOWORD(w)) {
    case IDOK: case IDCANCEL: EndDialog(dlg,LOWORD(w)); return TRUE;
    case 101:
        if (HIWORD(w)!=CBN_SELCHANGE) return FALSE;
        settings->channel=int(SendDlgItemMessageW(dlg,101,CB_GETCURSEL,0,0));
        break;
    case 102: settings->smooth=IsDlgButtonChecked(dlg,102)==BST_CHECKED; break;
    case 104: settings->channels.fill(identity); break;
    default: return FALSE;
    }
    if (LOWORD(w)!=101) scheduleCurvePreview(dlg,*settings);
    InvalidateRect(GetDlgItem(dlg,103),nullptr,FALSE);
    return TRUE;
}

struct ToneResult {Histogram histogram; std::optional<PngImage> patch;};
struct ToneSettings {
    int brightness{}, contrast{}, gamma{100};
    const ImageBuffer& source;
    const PngImage& sourceImage;
    SelectionMask mask;
    int hue{}, saturation{}, focus{101};
    std::shared_ptr<const Histogram> histogram;
    Counts current;
    bool histogramReady{};
    int hovered{-1};
    bool selected;
    Rect region;
    HWND owner{};
    bool accepting{},valid{true};
    size_t budget;
    std::optional<PngImage> patch;
    BackgroundJob<ToneResult> job;
    ToneSettings(const PngImage& image, Rect targetRegion, bool hasSelection,size_t limit,const SelectionMask& selection = {})
        : source(image.buffer),sourceImage(image), mask(selection), current(size_t(1)<<image.buffer.depth), selected(hasSelection), region(targetRegion),budget(limit) {}
};

void updateHistogram(HWND dlg, ToneSettings& tone) {
    if(!tone.histogramReady) {
        SetDlgItemTextW(dlg,110,L"ヒストグラムを計算中…");
        SetDlgItemTextW(dlg,109,L"値: —    ピクセル数: —    以下: —    以上: —");
        InvalidateRect(GetDlgItem(dlg,107),nullptr,FALSE);
        return;
    }
    const int channel = static_cast<int>(SendDlgItemMessageW(dlg,106,CB_GETCURSEL,0,0));
    tone.current = tone.histogram->channel(channel);
    const auto stats = statistics(tone.current);
    auto summary = std::format(L"平均: {:.1f}   標準偏差: {:.1f}   中央値: {}   最頻値: {}",
                               stats.mean, stats.deviation, stats.median, stats.mode);
    SetDlgItemTextW(dlg,110,summary.c_str());
    if (tone.hovered >= 0 && tone.hovered < static_cast<int>(tone.current.size())) {
        std::uint64_t below = 0, above = 0;
        for (int i = 0; i <= tone.hovered; ++i) below += tone.current[i];
        for (size_t i = tone.hovered; i < tone.current.size(); ++i) above += tone.current[i];
        auto label = std::format(L"値: {}    ピクセル数: {}    以下: {}    以上: {}",
                                 tone.hovered, tone.current[tone.hovered], below, above);
        SetDlgItemTextW(dlg,109,label.c_str());
    } else {
        SetDlgItemTextW(dlg,109,L"値: —    ピクセル数: —    以下: —    以上: —");
    }
    InvalidateRect(GetDlgItem(dlg,107),nullptr,FALSE);
}

LRESULT CALLBACK histogramProc(HWND hwnd, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
    auto& tone = *reinterpret_cast<ToneSettings*>(data);
    if (msg == WM_MOUSEMOVE) {
        RECT rect{};
        GetClientRect(hwnd,&rect);
        const int width = rect.right-rect.left;
        if (width > 0) {
            tone.hovered = std::clamp(int((int64_t(GET_X_LPARAM(l)) * tone.current.size()) / width),
                                      0, static_cast<int>(tone.current.size())-1);
            updateHistogram(GetParent(hwnd),tone);
        }
        TRACKMOUSEEVENT tracking{sizeof(tracking),TME_LEAVE,hwnd,0};
        TrackMouseEvent(&tracking);
    } else if (msg == WM_MOUSELEAVE) {
        tone.hovered = -1;
        updateHistogram(GetParent(hwnd),tone);
    } else if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(hwnd,histogramProc,1);
    }
    return DefSubclassProc(hwnd,msg,w,l);
}

void drawHistogram(const DRAWITEMSTRUCT& item, const ToneSettings& tone) {
    RECT rect = item.rcItem;
    FillRect(item.hDC,&rect,static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));
    const int width = rect.right-rect.left, height = rect.bottom-rect.top;
    if (width <= 0 || height <= 0) return;
    if(!tone.histogramReady) return;
    std::vector<std::uint64_t> bars(width);
    for (size_t i = 0; i < tone.current.size(); ++i)
        bars[i * width / tone.current.size()] += tone.current[i];
    const auto maximum = *std::max_element(bars.begin(),bars.end());
    if (!maximum) return;
    const int channel = static_cast<int>(SendDlgItemMessageW(item.hwndItem ? GetParent(item.hwndItem) : nullptr,106,CB_GETCURSEL,0,0));
    const COLORREF colors[]{RGB(80,80,80),RGB(190,45,45),RGB(30,145,60),RGB(40,90,190)};
    HPEN pen = CreatePen(PS_SOLID,1,colors[std::clamp(channel,0,3)]);
    if (!pen) return;
    auto previous = SelectObject(item.hDC,pen);
    for (int x=0; x<width; ++x) {
        int bar = bars[x] ? std::max(1,static_cast<int>(double(bars[x]) / maximum * (height-1))) : 0;
        MoveToEx(item.hDC,rect.left+x,rect.bottom-1,nullptr);
        LineTo(item.hDC,rect.left+x,rect.bottom-1-bar);
    }
    SelectObject(item.hDC,previous);
    DeleteObject(pen);
}
void resetToneFields(HWND dlg) {
    for (int field : {103,104,115,116}) SetDlgItemInt(dlg,field,0,TRUE);
    SetDlgItemTextW(dlg,112,L"1.00");
}

INT_PTR toneDialogImpl(HWND dlg, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_INITDIALOG) {
        SetWindowLongPtrW(dlg,DWLP_USER,l);
        auto& tone = *reinterpret_cast<ToneSettings*>(l);
        tone.owner=GetParent(dlg);
        SetDlgItemTextW(dlg,105,tone.selected ? (!tone.mask.polygon.empty() ? L"対象: 多角形選択" : tone.mask.ellipse ? L"対象: 楕円選択" : L"対象: 選択範囲") : L"対象: 画像全体");
        for (const wchar_t* name : {L"RGB合計",L"R（赤）",L"G（緑）",L"B（青）"})
            SendDlgItemMessageW(dlg,106,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(name));
        SendDlgItemMessageW(dlg,106,CB_SETCURSEL,0,0);
        SetDlgItemInt(dlg,108,(1u << tone.source.depth)-1,FALSE);
        SetWindowSubclass(GetDlgItem(dlg,107),histogramProc,1,reinterpret_cast<DWORD_PTR>(&tone));
        for (int id : {101,102}) {
            SetScrollRange(GetDlgItem(dlg,id),SB_CTL,-100,100,FALSE);
            SetScrollPos(GetDlgItem(dlg,id),SB_CTL,0,TRUE);
        }
        SetScrollRange(GetDlgItem(dlg,111),SB_CTL,10,400,FALSE);
        SetScrollPos(GetDlgItem(dlg,111),SB_CTL,100,TRUE);
        SetScrollRange(GetDlgItem(dlg,113),SB_CTL,-180,180,TRUE);
        SetScrollRange(GetDlgItem(dlg,114),SB_CTL,-100,100,TRUE);
        resetToneFields(dlg);
        updateHistogram(dlg,tone);
        SetTimer(dlg,1,25,nullptr);
        SetFocus(GetDlgItem(dlg,tone.focus));
        return FALSE;
    }
    if (msg == WM_COMMAND && LOWORD(w)==117 && HIWORD(w)==BN_CLICKED) {
        resetToneFields(dlg);
        return TRUE;
    }
    if (msg == WM_DRAWITEM && w == 107) {
        drawHistogram(*reinterpret_cast<DRAWITEMSTRUCT*>(l),*reinterpret_cast<ToneSettings*>(GetWindowLongPtrW(dlg,DWLP_USER)));
        return TRUE;
    }
    if (msg == WM_COMMAND && LOWORD(w)==106 && HIWORD(w)==CBN_SELCHANGE) {
        updateHistogram(dlg,*reinterpret_cast<ToneSettings*>(GetWindowLongPtrW(dlg,DWLP_USER)));
        return TRUE;
    }
    if (msg == WM_COMMAND && HIWORD(w)==EN_CHANGE) {
        auto& tone=*reinterpret_cast<ToneSettings*>(GetWindowLongPtrW(dlg,DWLP_USER));
        SendMessageW(tone.owner,TonePreviewMessage,0,0);
        tone.patch.reset(); tone.accepting=false;
        tone.job.cancel(); tone.histogramReady=false; updateHistogram(dlg,tone);
        KillTimer(dlg,1);
        bool valid=true;
        for (int field : {103,104,112,115,116}) {
            wchar_t text[16]{};
            GetDlgItemTextW(dlg,field,text,16);
            wchar_t* end{};
            long value{};
            if (field == 112) {
                // Gamma is displayed in units of 1.00 and stored in hundredths.
                double gamma=wcstod(text,&end);
                const wchar_t* point=wcschr(text,L'.');
                if (wcsspn(text,L"0123456789.") != wcslen(text) ||
                    (point && wcslen(point+1)>2) || !(gamma>=0.10 && gamma<=4.00)) {
                    valid=false;
                    continue;
                }
                value=std::lround(gamma*100);
            } else value=wcstol(text,&end,10);
            int limit=field==115 ? 180 : field==112 ? 400 : 100;
            if (GetWindowTextLengthW(GetDlgItem(dlg,field))>=16 || end==text || *end || value < -limit || value > limit) {
                valid=false;
                continue;
            }
            SetScrollPos(GetDlgItem(dlg,field==112 ? 111 : field-2),SB_CTL,int(value),TRUE);
            if (field==115) tone.hue=int(value);
            if (field==116) tone.saturation=int(value);
        }
        EnableWindow(GetDlgItem(dlg,IDOK),valid);
        tone.valid=valid;
        if (valid) SetTimer(dlg,1,25,nullptr);
        return TRUE;
    }
    if (msg == WM_TIMER && w==1) {
        KillTimer(dlg,1);
        auto& tone=*reinterpret_cast<ToneSettings*>(GetWindowLongPtrW(dlg,DWLP_USER));
        tone.brightness=GetScrollPos(GetDlgItem(dlg,101),SB_CTL);
        tone.contrast=GetScrollPos(GetDlgItem(dlg,102),SB_CTL);
        tone.gamma=GetScrollPos(GetDlgItem(dlg,111),SB_CTL);
        if(!tone.valid) return TRUE;
        const bool changes=tone.brightness || tone.contrast || tone.gamma!=100 || tone.hue || tone.saturation;
        if(changes && size_t(tone.region.width())*tone.source.pixelBytes()>tone.budget/size_t(tone.region.height()))
            throw std::length_error("補正結果がUndo履歴のメモリ上限を超えます。");
        tone.histogramReady=false;
        tone.job.request([&image=tone.sourceImage,region=tone.region,mask=tone.mask,cached=tone.histogram,changes,
                          b=tone.brightness,c=tone.contrast,g=tone.gamma,h=tone.hue,s=tone.saturation](std::stop_token stop) {
            checkCancellation(stop);
            const auto& source=image.buffer;
            Histogram result=cached?*cached:Histogram(source,region,mask,stop);
            auto curve=toneCurve(source.depth,b,c,g);
            if(h || s) result.updateColor(source,region,curve,h,s,mask,stop);
            else result.update(b,c,g);
            std::optional<PngImage> patch;
            if(changes) patch.emplace(toneTile(image,region,curve,h,s,mask,stop));
            checkCancellation(stop);
            return ToneResult{std::move(result),std::move(patch)};
        });
        SetTimer(dlg,2,15,nullptr);
        updateHistogram(dlg,tone);
        return TRUE;
    }
    if(msg==WM_TIMER && w==2) {
        auto& tone=*reinterpret_cast<ToneSettings*>(GetWindowLongPtrW(dlg,DWLP_USER));
        if(auto result=tone.job.poll()) {
            tone.histogram=std::make_shared<Histogram>(std::move(result->histogram));
            tone.patch=std::move(result->patch);
            tone.histogramReady=true;
            SendMessageW(tone.owner,TonePreviewMessage,1,reinterpret_cast<LPARAM>(&tone));
            updateHistogram(dlg,tone);
            if(tone.accepting) {EndDialog(dlg,IDOK); return TRUE;}
        }
        if(!tone.job.busy()) KillTimer(dlg,2);
        return TRUE;
    }
    if (msg == WM_HSCROLL && l) {
        auto bar = reinterpret_cast<HWND>(l);
        int pos = GetScrollPos(bar,SB_CTL);
        int minimum{}, maximum{};
        GetScrollRange(bar,SB_CTL,&minimum,&maximum);
        switch (LOWORD(w)) {
        case SB_LINELEFT: --pos; break;
        case SB_LINERIGHT: ++pos; break;
        case SB_PAGELEFT: pos-=10; break;
        case SB_PAGERIGHT: pos+=10; break;
        case SB_LEFT: pos=minimum; break;
        case SB_RIGHT: pos=maximum; break;
        case SB_THUMBTRACK: case SB_THUMBPOSITION: pos=static_cast<short>(HIWORD(w)); break;
        default: return TRUE;
        }
        const int control=GetDlgCtrlID(bar);
        pos=std::clamp(pos,minimum,maximum);
        SetScrollPos(bar,SB_CTL,pos,TRUE);
        auto& tone = *reinterpret_cast<ToneSettings*>(GetWindowLongPtrW(dlg,DWLP_USER));
        const int id=control;
        if (id==111) {
            tone.gamma=pos;
            SetDlgItemTextW(dlg,112,std::format(L"{:.2f}",pos/100.0).c_str());
        } else {
            SetDlgItemInt(dlg,id+2,pos,TRUE);
        }
        SetTimer(dlg,1,25,nullptr);
        return TRUE;
    }
    if (msg == WM_COMMAND && LOWORD(w)==IDOK) {
        auto& tone = *reinterpret_cast<ToneSettings*>(GetWindowLongPtrW(dlg,DWLP_USER));
        if (!IsWindowEnabled(GetDlgItem(dlg,IDOK))) return TRUE;
        tone.brightness=GetScrollPos(GetDlgItem(dlg,101),SB_CTL);
        tone.contrast=GetScrollPos(GetDlgItem(dlg,102),SB_CTL);
        tone.gamma=GetScrollPos(GetDlgItem(dlg,111),SB_CTL);
        if(tone.histogramReady) EndDialog(dlg,IDOK);
        else {SendMessageW(dlg,WM_TIMER,1,0); tone.accepting=true; SetDlgItemTextW(dlg,110,L"適用結果を計算中… キャンセルできます。");}
        return TRUE;
    }
    if (msg==WM_CLOSE || (msg==WM_COMMAND && LOWORD(w)==IDCANCEL)) {
        auto* tone=reinterpret_cast<ToneSettings*>(GetWindowLongPtrW(dlg,DWLP_USER));
        if (tone) SendMessageW(tone->owner,TonePreviewMessage,0,0);
        EndDialog(dlg,IDCANCEL);
        return TRUE;
    }
    return FALSE;
}
INT_PTR CALLBACK toneDialog(HWND dlg,UINT msg,WPARAM w,LPARAM l) {
    try {return toneDialogImpl(dlg,msg,w,l);}
    catch(const std::exception&) {
        auto* tone=reinterpret_cast<ToneSettings*>(GetWindowLongPtrW(dlg,DWLP_USER));
        if(tone) {tone->job.cancel(); tone->histogramReady=false;}
        KillTimer(dlg,1); KillTimer(dlg,2);
        SetDlgItemTextW(dlg,110,L"ヒストグラムを計算できません。設定を変更するかキャンセルしてください。");
        EnableWindow(GetDlgItem(dlg,IDOK),FALSE);
        return TRUE;
    }
}
int scaled(HWND hwnd, int value) { return MulDiv(value, GetDpiForWindow(hwnd), 96); }
void drawTextPanel(HDC dc, RECT area, const wchar_t* text) {
    SetDCBrushColor(dc, RGB(48,52,58));
    FillRect(dc, &area, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    SetTextColor(dc, RGB(236,239,241));
    SetBkMode(dc, TRANSPARENT);
    auto old = SelectObject(dc, GetStockObject(DEFAULT_GUI_FONT));
    DrawTextW(dc, text, -1, &area, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    SelectObject(dc, old);
}
} // namespace

int MainFrame::run(HINSTANCE instance, int show, const wchar_t* initialPath) {
    std::wstring settingsWarning;
    if(!settingsPath_.empty()) {
        try {settings_=loadAppSettings(settingsPath_);}
        catch(const std::exception& ex){settingsWritable_=false;settingsWarning=message(ex)+L"\n既定値で起動します。この起動中は設定ファイルを上書きしません。\n"+settingsPath_.wstring();}
    }
    UiFontScope fontScope(settings_.font);activeFontPoints_=settings_.font.points-9;
    historyMiB_=settings_.historyMiB;grid_=settings_.grid;overlays_=settings_.overlays;
    paintColors_=settings_.colors;brush_=settings_.brush;fillTolerance_=settings_.fillTolerance;
    toolbarVisible_=settings_.toolbar;statusVisible_=settings_.status;
    canvas_.setGrid(grid_);canvas_.setOverlays(overlays_);
    displayCorrection_=settings_.display;canvas_.setDisplayCorrection(displayCorrection_);
    INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_UPDOWN_CLASS|ICC_TAB_CLASSES|ICC_LISTVIEW_CLASSES|ICC_PROGRESS_CLASS};
    if (!InitCommonControlsEx(&controls)) return 1;
    WNDCLASSW cls{};
    cls.hInstance = instance;
    cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    cls.hIcon = LoadIconW(instance,MAKEINTRESOURCEW(IDI_ALDIBAS));
    cls.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE+1);
    cls.lpszClassName = L"Aldibas.Frame";
    cls.lpfnWndProc = windowProc;
    if (!RegisterClassW(&cls)) return 1;
    cls.hIcon = nullptr;
    cls.style=CS_DBLCLKS;
    cls.lpszClassName = L"Aldibas.Canvas";
    cls.lpfnWndProc = canvasProc;
    cls.hbrBackground = nullptr;
    cls.hCursor = LoadCursorW(nullptr, IDC_CROSS);
    if (!RegisterClassW(&cls)) return 1;

    HMENU menu = CreateMenu();
    HMENU groups[]{CreatePopupMenu(), CreatePopupMenu(), CreatePopupMenu(), CreatePopupMenu(), CreatePopupMenu(), CreatePopupMenu(), CreatePopupMenu()};
    const wchar_t* labels[]{L"ファイル(&F)",L"編集(&E)",L"表示(&V)",L"設定(&S)",L"ウィンドウ(&W)",L"フィルタ(&L)",L"ヘルプ(&H)"};
    for (int i : {0,1,5,2,3,4,6}) AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(groups[i]), labels[i]);
    std::vector<ACCEL> keys;
    HMENU transformMenu=CreatePopupMenu();
    HMENU selectionOperations=CreatePopupMenu();
    HMENU channels=CreatePopupMenu();
    HMENU zoomMenu=CreatePopupMenu();
    recentMenu_=CreatePopupMenu();
    for (const auto& a : actions) {
        HMENU target=groups[a.group];
        if(a.id>=Zoom6&&a.id<=Zoom1600)target=zoomMenu;
        if((a.id>=ChannelNormal && a.id<=ChannelCr) || a.id==MaskOverlay || a.id==MaskImage) target=channels;
        if(a.id>=SelectionReplace && a.id<=SelectionInvert) target=selectionOperations;
        if(a.id==SelectionInvert) AppendMenuW(target,MF_SEPARATOR,0,nullptr);
        if (a.id==Copy || a.id==Crop || a.id==Brightness) AppendMenuW(target,MF_SEPARATOR,0,nullptr);
        if (a.id==Resize || a.id==ArbitraryRotate || a.id==FlipH || a.id==FlipV || a.id==Right90 || a.id==Left90 || a.id==HalfTurn)
            target=transformMenu;
        if(a.id==Exit)AppendMenuW(target,MF_POPUP,reinterpret_cast<UINT_PTR>(recentMenu_),L"最近使った画像");
        AppendMenuW(target, MF_STRING, a.id, a.label);
        if (a.key) keys.push_back({static_cast<BYTE>(FVIRTKEY | a.mods), a.key, a.id});
    }
    AppendMenuW(groups[1],MF_POPUP,reinterpret_cast<UINT_PTR>(transformMenu),L"サイズ変更・反転・回転(&T)");
    AppendMenuW(groups[1],MF_POPUP,reinterpret_cast<UINT_PTR>(selectionOperations),L"選択範囲の合成");
    AppendMenuW(groups[2],MF_POPUP,reinterpret_cast<UINT_PTR>(channels),L"表示チャンネル");
    AppendMenuW(groups[2],MF_POPUP,reinterpret_cast<UINT_PTR>(zoomMenu),L"拡大率");
    syncRecentMenu();
    keys.push_back({FVIRTKEY|FCONTROL,VK_DELETE,Clear});
    keys.push_back({FVIRTKEY|FCONTROL,VK_F6,Switch});
    keys.push_back({FVIRTKEY|FCONTROL|FSHIFT,VK_F6,PreviousTab});
    keys.push_back({FVIRTKEY|FCONTROL,VK_F4,Close});
    for(int i=0;i<10;++i)keys.push_back({FVIRTKEY|FCONTROL,WORD(VK_NUMPAD0+i),WORD(ChannelNormal+i)});
    keys.push_back({FVIRTKEY|FSHIFT,VK_NUMPAD1,MaskOverlay});
    keys.push_back({FVIRTKEY|FSHIFT,VK_NUMPAD2,MaskImage});
    auto accel = CreateAcceleratorTableW(keys.data(), static_cast<int>(keys.size()));
    auto hwnd = CreateWindowExW(0, L"Aldibas.Frame", L"Aldibas", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        CW_USEDEFAULT, CW_USEDEFAULT, 960, 660, nullptr, menu, instance, this);
    if (!hwnd) {
        DestroyMenu(menu);
        if (accel) DestroyAcceleratorTable(accel);
        return 1;
    }
    ShowWindow(hwnd, show);
    UpdateWindow(hwnd);
    if(!settingsWarning.empty())MessageBoxW(hwnd,settingsWarning.c_str(),L"設定の読込み",MB_OK|MB_ICONWARNING);
    if (initialPath) {
        try { open(initialPath); }
        catch (const std::exception& ex) { MessageBoxW(hwnd, message(ex).c_str(), L"Aldibas", MB_ICONERROR); }
    }
    MSG msg{};
    BOOL status{};
    while ((status = GetMessageW(&msg, nullptr, 0, 0)) > 0) {
        if(msg.message==WM_KEYDOWN && (msg.wParam==VK_F2 || msg.wParam==VK_F3 ||
           ((GetKeyState(VK_CONTROL)&0x8000) && ((msg.wParam>='0' && msg.wParam<='9')||(msg.wParam>=VK_NUMPAD0&&msg.wParam<=VK_NUMPAD9)))) &&
           TranslateAcceleratorW(hwnd,accel,&msg)) continue;
        if(msg.message==WM_KEYDOWN && (GetKeyState(VK_CONTROL)&0x8000) && (msg.wParam==VK_TAB||msg.wParam==VK_F6||msg.wParam==VK_F4) && TranslateAcceleratorW(hwnd,accel,&msg))continue;
        if(pixelInfoPanel_ && IsDialogMessageW(pixelInfoPanel_,&msg)) continue;
        if(imageHistogramPanel_ && IsDialogMessageW(imageHistogramPanel_,&msg)) continue;
        if (selectionPanel_ && (msg.hwnd==selectionPanel_ || IsChild(selectionPanel_,msg.hwnd))) {
            const auto control=GetDlgCtrlID(msg.hwnd);
            if (msg.message==WM_KEYDOWN && msg.wParam==VK_RETURN && ((control>=101 && control<=104) || control==121 || control==122 || (control>=131 && control<=137))) continue;
            if (IsDialogMessageW(selectionPanel_,&msg)) continue;
        }
        if (!accel || !TranslateAcceleratorW(hwnd, accel, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    if (accel) DestroyAcceleratorTable(accel);
    return status < 0 ? 1 : static_cast<int>(msg.wParam);
}

LRESULT CALLBACK MainFrame::windowProc(HWND hwnd, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_NCCREATE) {
        auto self = static_cast<MainFrame*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
        self->window_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    auto self = reinterpret_cast<MainFrame*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    try { if (self) return self->handle(hwnd,m,w,l); }
    catch (const std::exception& ex) {
        MessageBoxW(hwnd, message(ex).c_str(), L"Aldibas", MB_ICONERROR);
        return m == WM_CREATE ? -1 : 0;
    }
    return DefWindowProcW(hwnd,m,w,l);
}

LRESULT CALLBACK MainFrame::canvasProc(HWND hwnd, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_NCCREATE) {
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
    }
    auto self = reinterpret_cast<MainFrame*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    try { if (self) return self->handleCanvas(hwnd,m,w,l); }
    catch (const std::exception& ex) { self->cancelCropDrag(); self->cancelPaint(); self->refresh(); MessageBoxW(hwnd, message(ex).c_str(), L"Aldibas", MB_ICONERROR); return 0; }
    return DefWindowProcW(hwnd,m,w,l);
}

void MainFrame::toggleFullScreen() {
    if(!fullScreen_) {
        MONITORINFO monitor{sizeof(monitor)};
        if(!GetMonitorInfoW(MonitorFromWindow(window_,MONITOR_DEFAULTTONEAREST),&monitor) || !GetWindowPlacement(window_,&windowedPlacement_))
            throw std::runtime_error("全画面表示の配置を取得できません。");
        windowedStyle_=GetWindowLongPtrW(window_,GWL_STYLE);
        if(IsZoomed(window_)) ShowWindow(window_,SW_RESTORE);
        fullScreen_=true;
        SetWindowLongPtrW(window_,GWL_STYLE,windowedStyle_ & ~(WS_OVERLAPPEDWINDOW|WS_MAXIMIZE));
        SetWindowPos(window_,nullptr,monitor.rcMonitor.left,monitor.rcMonitor.top,monitor.rcMonitor.right-monitor.rcMonitor.left,monitor.rcMonitor.bottom-monitor.rcMonitor.top,SWP_NOZORDER|SWP_NOACTIVATE|SWP_FRAMECHANGED);
    } else {
        fullScreen_=false;
        SetWindowLongPtrW(window_,GWL_STYLE,windowedStyle_);
        SetWindowPlacement(window_,&windowedPlacement_);
        SetWindowPos(window_,nullptr,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_FRAMECHANGED);
    }
}
void MainFrame::layout() {
    RECT r{};
    GetClientRect(window_, &r);
    RECT previous{}; GetClientRect(canvasWindow_,&previous);
    const bool manual=!fitView_;
    const int extra=std::max(0,activeFontPoints_)*2;
    int x = scaled(window_, 6);
    for (const auto& a : actions) if (a.button) {
        ShowWindow(GetDlgItem(window_,a.id),toolbarVisible_?SW_SHOWNA:SW_HIDE);
        HDC dc=GetDC(window_);auto old=SelectObject(dc,uiFont_);SIZE text{};GetTextExtentPoint32W(dc,a.button,int(wcslen(a.button)),&text);SelectObject(dc,old);ReleaseDC(window_,dc);
        const int width = std::max(scaled(window_,82),int(text.cx)+scaled(window_,16));
        MoveWindow(GetDlgItem(window_, a.id), x, scaled(window_, 4), width, scaled(window_, 27+extra), TRUE);
        x += width + scaled(window_, 4);
    }
    const auto bar = toolbarVisible_?scaled(window_,36+extra):0, footer = statusVisible_?scaled(window_,24+extra):0;
    ShowWindow(status_,statusVisible_?SW_SHOWNA:SW_HIDE);
    MoveWindow(status_, scaled(window_, 8), r.bottom-footer+scaled(window_, 3), std::max(0L,r.right-12), footer, TRUE);
    const int tabHeight=tabsVisible_?scaled(window_,28+extra):0;
    const int closeWidth=scaled(window_,88+extra),listWidth=scaled(window_,70+extra);
    MoveWindow(tabsWindow_,0,bar,std::max(1,int(r.right)-closeWidth-listWidth),tabHeight,TRUE);
    MoveWindow(tabClose_,std::max(0,int(r.right)-closeWidth),bar,closeWidth,tabHeight,TRUE);
    MoveWindow(tabList_,std::max(0,int(r.right)-closeWidth-listWidth),bar,listWidth,tabHeight,TRUE);
    MoveWindow(canvasWindow_, 0, bar+tabHeight, std::max(1L,r.right), std::max(1L,r.bottom-bar-tabHeight-footer), TRUE);
    if(manual) {RECT next{}; GetClientRect(canvasWindow_,&next); view_.x+=(next.right-previous.right)/2.f; view_.y+=(next.bottom-previous.bottom)/2.f;}
    InvalidateRect(canvasWindow_,nullptr,FALSE);
}

void MainFrame::fit() {
    if (!document_) return;
    RECT r{};
    GetClientRect(canvasWindow_, &r);
    view_.fit(document_->image().buffer, r.right, r.bottom);
    fitView_ = true;
}

void MainFrame::refresh(bool changed) {
    if (changed) {
        ++analysisDocumentSerial_;
        cancelCropDrag(); rotatedCropMode_=false; rotatedCrop_.reset(); cropPoints_.clear(); cropSizeManual_=false; cropPreviewGeometry_.reset(); cropPreviewPixels_.clear(); ++cropRevision_;
        cancelPaint();
        undoPaintSource_.reset(); if(paintTool_==PaintTool::Restore) paintTool_=PaintTool::None;
        if (GetCapture() == canvasWindow_) ReleaseCapture();
        selection_ = {};
        selectionRaster_.reset(); selectionBase_={}; selectionGesture_=false; currentEllipse_=false;
        selectionPolygon_.clear();
        polygonDraft_.clear();
        canvas_.clearImage();
        fit();
    }
    std::wstring title = L"Aldibas", info = L"Ctrl+Nで新規画像を作成、Ctrl+Oまたはドロップで画像を開きます。";
    if (document_) {
        const auto& b = document_->image().buffer;
        title = (document_->dirty() ? L"* " : L"") + (document_->path().empty() ? std::wstring(L"未保存の画像") : document_->path().filename().wstring()) + L" — Aldibas";
        info = std::format(L"{} × {}   {} bit   {:.0f}%    ", b.width,b.height,b.depth,view_.scale*100);
        info += selection_.width() > 0 && selection_.height() > 0
            ? std::format(L"{} {} × {}    Enterで切り抜き、Escで解除",selectionRaster_ ? L"選択マスク" : !selectionPolygon_.empty() ? L"多角形選択" : currentEllipse_ ? L"楕円選択" : L"選択",selection_.width(),selection_.height())
            : similarSelection_ ? L"画像内をクリックして近似色を選択  •  Ctrl+Shiftで追加  •  Ctrlで削除" : polygonMode_ ? L"クリックで頂点を指定  •  Enterまたはダブルクリックで確定  •  Escで中止" : L"ドラッグで範囲選択  •  ホイールで拡大縮小  •  中ボタンで移動";
        if (!polygonDraft_.empty()) info=std::format(L"多角形 {}点（最大256点）  •  クリックで頂点を追加  •  Enter／ダブルクリックで確定  •  Escで中止",polygonDraft_.size());
        if (eyedropper_) {
            const auto& fg=paintColors_.foreground; const auto& bg=paintColors_.background;
            auto prefix=std::format(L"{} × {}   {} bit   {:.0f}%    ",b.width,b.height,b.depth,view_.scale*100);
            info=prefix+std::format(L"スポイト 左:描画色 / 右:背景色 / Esc:終了  描画RGB({},{},{}) 背景RGB({},{},{})",
                fg.sample(0,b.depth),fg.sample(1,b.depth),fg.sample(2,b.depth),bg.sample(0,b.depth),bg.sample(1,b.depth),bg.sample(2,b.depth));
        }
        if(paintTool_!=PaintTool::None) {
            const auto name=paintTool_==PaintTool::Fill?L"塗りつぶし":paintTool_==PaintTool::Line?L"直線ペン":paintTool_==PaintTool::Spray?L"スプレー":paintTool_==PaintTool::Restore?L"アンドゥペン":L"ペン";
            info=std::format(L"{} × {}   {} bit   {:.0f}%    {}  {}px / {}%  {}  Esc:{}",
                b.width,b.height,b.depth,view_.scale*100,name,brush_.width,brush_.opacity,paintTool_==PaintTool::Restore?L"なぞって編集前の画素へ（左右共通）":L"左:描画色 / 右:背景色",paintStroke_?L"描画を中止":L"ツール終了");
            if(paintTool_==PaintTool::Spray) info+=std::format(L"  密度{}%",brush_.density);
            else if(brush_.accumulate && paintTool_!=PaintTool::Fill) info+=L"  重ね塗り強化";
        }
        if(noTool_)info=std::format(L"{} × {}   {} bit   {:.0f}%    マウス操作ツールなし  •  中ボタンで移動 / ホイールで拡大縮小",b.width,b.height,b.depth,view_.scale*100);
        if(rotatedCropMode_) {
            auto state=rotatedCrop_?std::format(L"3点切り抜き  傾き {:.3f}° / 出力 {} × {}  •  点をドラッグ / Ctrl+ドラッグで回転  •  Enterで確定 / Escで中止",rotatedCrop_->angle,rotatedCrop_->outputWidth,rotatedCrop_->outputHeight):std::format(L"3点切り抜き  {}/3点  •  左上 → 右上 → 右下の順にクリック  •  Escで中止",cropPoints_.size());
            info=std::format(L"{} × {}   {} bit    {}",b.width,b.height,b.depth,state);
        }
    }
    SetWindowTextW(window_, title.c_str());
    if(document_ && displayChannel_!=DisplayChannel::Normal) {
        const wchar_t* names[]{L"通常",L"R",L"G",L"B",L"H",L"L",L"S",L"Y",L"Cb",L"Cr"};
        info=std::format(L"[{}成分] ",names[int(displayChannel_)])+info;
    }
    SetWindowTextW(status_, info.c_str());
    if(document_ && overlays_.mask!=MaskView::None) SetWindowTextW(status_,((overlays_.mask==MaskView::Overlay?L"[選択マスク: 重ね表示] ":L"[選択マスク: 白黒画像] ")+info).c_str());
    syncSelectionPanel(changed);
    if(selectionPanel_) EnableWindow(selectionPanel_,IsWindowEnabled(window_) && !paintStroke_ && !cropDragging_);
    const auto tool=noTool_?NoTool:zoomTool_?ZoomTool:paintTool_==PaintTool::Freehand?Pen:paintTool_==PaintTool::Line?LinePen:paintTool_==PaintTool::Fill?Fill:paintTool_==PaintTool::Spray?Spray:paintTool_==PaintTool::Restore?UndoPen:eyedropper_?Eyedropper:similarSelection_?SimilarSelect:polygonMode_?PolygonSelect:ellipseSelection_?EllipseSelect:RectSelect;
    for(int id:{NoTool,RectSelect,EllipseSelect,PolygonSelect,SimilarSelect,Eyedropper,Pen,LinePen,Fill,Spray,UndoPen,ThreePointCrop}) CheckMenuItem(GetMenu(window_),id,MF_BYCOMMAND|((id==(rotatedCropMode_?ThreePointCrop:tool))?MF_CHECKED:MF_UNCHECKED));
    CheckMenuItem(GetMenu(window_),ZoomTool,MF_BYCOMMAND|(zoomTool_?MF_CHECKED:MF_UNCHECKED));
    CheckMenuRadioItem(GetMenu(window_),SelectionReplace,SelectionIntersect,SelectionReplace+int(selectionOperation_),MF_BYCOMMAND);
    for (const auto& a : actions) {
        bool enabled = document_!=nullptr || a.id == Capture || a.id == Paste || a.id == Open || a.id == New || a.id == Exit || a.id == HistorySettings;
        if(a.id>=Zoom6&&a.id<=Zoom1600)CheckMenuItem(GetMenu(window_),a.id,MF_BYCOMMAND|((document_&&std::abs(view_.scale-commandZooms[size_t(a.id-Zoom6)])<.00001f)?MF_CHECKED:MF_UNCHECKED));
        if(a.id==ViewportCopy&&document_){RECT area{};GetClientRect(canvasWindow_,&area);const auto visible=view_.visibleRect(document_->image().buffer,area.right,area.bottom);enabled=visible.width()>0&&visible.height()>0;}
        if(a.id==PixelInfo || a.id==ImageHistogramWindow || a.id==GridToggle || a.id==GridOptions) enabled=true;
        if(a.id==FullScreen || a.id==ToolbarToggle || a.id==StatusToggle) {enabled=true; const bool on=a.id==FullScreen?fullScreen_:a.id==ToolbarToggle?toolbarVisible_:statusVisible_; CheckMenuItem(GetMenu(window_),a.id,MF_BYCOMMAND|(on?MF_CHECKED:MF_UNCHECKED));}
        if(a.id==GridToggle) CheckMenuItem(GetMenu(window_),a.id,MF_BYCOMMAND|(grid_.enabled?MF_CHECKED:MF_UNCHECKED));
        if(a.id==SelectionBoundary || a.id==PixelGrid || a.id==MaskOverlay || a.id==MaskImage) {
            enabled=true;
            const bool checked=a.id==SelectionBoundary?overlays_.selectionBoundary:a.id==PixelGrid?overlays_.pixelGrid:a.id==MaskOverlay?overlays_.mask==MaskView::Overlay:overlays_.mask==MaskView::Image;
            CheckMenuItem(GetMenu(window_),a.id,MF_BYCOMMAND|(checked?MF_CHECKED:MF_UNCHECKED));
        }
        if(a.id>=ChannelNormal && a.id<=ChannelCr) CheckMenuItem(GetMenu(window_),a.id,MF_BYCOMMAND|(overlays_.mask==MaskView::None && int(displayChannel_)==a.id-ChannelNormal?MF_CHECKED:MF_UNCHECKED));
        if(a.id==PaintColorSettings || a.id==SwapPaintColors || a.id==ResetPaintColors || a.id==BrushOptions || a.id==CommonSaveSettings || a.id==RecentSettings || a.id==MonitorCorrection || a.id==FontSettings || a.id==About || a.id==LicenseInfo) enabled=true;
        if (a.id == Switch || a.id==PreviousTab) enabled = tabStore_.size()>1;
        if(a.id==TabList||a.id==BatchPrepare)enabled=document_!=nullptr;
        if (a.id == MinimizeAll) enabled=true;
        if (a.id == Undo) enabled = document_ && document_->canUndo();
        if (a.id == Redo) enabled = document_ && document_->canRedo();
        if(a.id==UndoPen) enabled=document_ && (document_->canUndoPaint() || (paintTool_==PaintTool::Restore && undoPaintSource_));
        if (a.id == NumericSelection) enabled=document_ && polygonDraft_.empty() && (!polygonMode_ || selection_.width()>0);
        if(a.id==NumericSelection && rotatedCropMode_) enabled=true;
        if (a.id == ClearHistory) enabled = document_ && (document_->canUndo() || document_->canRedo());
        if (a.id == Crop || a.id == Clear) enabled = selection_.width()>0 && selection_.height()>0;
        if (a.id==Crop) {
            enabled=enabled || polygonDraft_.size()>=3;
            if (selectionPanel_ && panelSupported_ && !panelValid_) enabled=false;
            if(rotatedCropMode_) enabled=rotatedCrop_.has_value() && (!selectionPanel_ || panelValid_);
            ModifyMenuW(GetMenu(window_),Crop,MF_BYCOMMAND|MF_STRING,Crop,rotatedCropMode_?L"傾きを補正して切り抜く\tEnter":polygonDraft_.empty()?a.label:L"多角形を確定\tEnter");
        }
        if(a.id==Clear && zoomTool_) enabled=true;
        if (a.id==Clear && (selectionGesture_ || eyedropper_ || paintTool_!=PaintTool::None)) enabled=true;
        if(a.id==Clear) ModifyMenuW(GetMenu(window_),Clear,MF_BYCOMMAND|MF_STRING,Clear,paintStroke_?L"描画を中止\tEsc":paintTool_!=PaintTool::None?L"描画ツールを終了\tEsc":eyedropper_?L"スポイトを終了\tEsc":a.label);
        if(a.id==Clear && rotatedCropMode_) { enabled=true; ModifyMenuW(GetMenu(window_),Clear,MF_BYCOMMAND|MF_STRING,Clear,L"3点切り抜きを中止\tEsc"); }
        if (!polygonDraft_.empty() && (a.group==1 || a.group==5) && a.id!=Clear && a.id!=Crop &&
            a.id!=NoTool && a.id!=RectSelect && a.id!=EllipseSelect && a.id!=PolygonSelect && a.id!=SimilarSelect && a.id!=Eyedropper && a.id!=Pen && a.id!=LinePen && a.id!=Fill && a.id!=Spray && a.id!=UndoPen && a.id!=ThreePointCrop && a.id!=Paste) enabled=false;
        if(paintStroke_) enabled=a.id==Clear||a.id==NoTool;
        if(rotatedCropMode_ && (a.group==1 || a.group==5) && a.id!=NoTool && a.id!=Crop && a.id!=Clear && a.id!=NumericSelection && a.id!=ThreePointCrop && a.id!=RectSelect && a.id!=EllipseSelect && a.id!=PolygonSelect && a.id!=SimilarSelect && a.id!=Eyedropper && a.id!=Pen && a.id!=LinePen && a.id!=Fill && a.id!=Spray && a.id!=UndoPen) enabled=false;
        if(cropDragging_) enabled=a.id==Clear||a.id==NoTool;
        EnableMenuItem(GetMenu(window_), a.id, MF_BYCOMMAND | (enabled ? MF_ENABLED : MF_GRAYED));
        if (a.button) EnableWindow(GetDlgItem(window_,a.id), enabled);
    }
    if(recentMenu_)for(size_t i=0;i<settings_.recent.paths.size();++i)EnableMenuItem(recentMenu_,RecentFirst+UINT(i),MF_BYCOMMAND|((paintStroke_||cropDragging_||zoomDragging_||selectionGesture_||panning_)?MF_GRAYED:MF_ENABLED));
    syncAnalysisPanels();
    syncTabs();
    InvalidateRect(canvasWindow_, nullptr, FALSE);
}

std::filesystem::path MainFrame::chooseFile(bool saving) {
    std::array<wchar_t,32768> name{};
    bool bmp=false, jpeg=false, tiff=false, webp=false, gif=false;
    if (saving && document_) {
        auto filename=document_->path().filename();
        bmp=_wcsicmp(filename.extension().c_str(),L".bmp")==0;
        jpeg=isJpegPath(filename);
        tiff=isTiffPath(filename);
        webp=isWebPPath(filename);
        gif=_wcsicmp(filename.extension().c_str(),L".gif")==0;
        if (!filename.empty() && !bmp && !jpeg && !tiff && !webp && !gif) filename.replace_extension(L".png");
        wcsncpy_s(name.data(),name.size(),filename.c_str(),_TRUNCATE);
    }
    OPENFILENAMEW ofn{sizeof(ofn)};
    ofn.hwndOwner = window_;
    ofn.lpstrFilter = saving ? L"PNG 画像 (*.png)\0*.png\0BMP 画像 (*.bmp)\0*.bmp\0JPEG 画像 (*.jpg;*.jpeg)\0*.jpg;*.jpeg\0TIFF 画像 (*.tif;*.tiff)\0*.tif;*.tiff\0WebP 画像 (*.webp)\0*.webp\0GIF 画像 (*.gif)\0*.gif\0\0"
                             : L"画像 (*.png;*.bmp;*.jpg;*.jpeg;*.tif;*.tiff;*.webp;*.gif;*.avif)\0*.png;*.bmp;*.jpg;*.jpeg;*.tif;*.tiff;*.webp;*.gif;*.avif\0\0";
    ofn.nFilterIndex=bmp ? 2 : jpeg ? 3 : tiff ? 4 : webp ? 5 : gif ? 6 : 1;
    ofn.lpstrFile = name.data();
    ofn.nMaxFile = static_cast<DWORD>(name.size());
    ofn.lpstrDefExt = webp ? L"webp" : gif ? L"gif" : L"png";
    ofn.Flags = OFN_EXPLORER | OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST | (saving ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
    if (saving ? GetSaveFileNameW(&ofn) : GetOpenFileNameW(&ofn)) return name.data();
    if (CommDlgExtendedError()) throw std::runtime_error("ファイル選択ダイアログを開けません。");
    return {};
}

bool MainFrame::save(bool as, bool detailed) {
    if (!document_) return false;
    const auto ext=document_->path().extension().wstring();
    bool currentGif=_wcsicmp(ext.c_str(),L".gif")==0;
    as = as || (_wcsicmp(ext.c_str(),L".png") && _wcsicmp(ext.c_str(),L".bmp") && !isJpegPath(document_->path()) && !isTiffPath(document_->path()) && !isWebPPath(document_->path()) && !currentGif);
    as = as || document_->image().multiplePages;
    auto path = as ? chooseFile(true) : document_->path();
    while(!path.empty() && tabStore_.state(tabStore_.activeIndex()).savedElsewhere && sameSaveTarget(path,document_->path())) {
        const auto answer=MessageBoxW(window_,
            L"この画像の保存先は、別のタブから保存されています。\n\n"
            L"はい：このタブの内容で上書き\nいいえ：名前を付けて保存\nキャンセル：保存を中止",
            L"別のタブによる保存",MB_YESNOCANCEL|MB_ICONWARNING|MB_DEFBUTTON3);
        if(answer==IDCANCEL) return false;
        if(answer==IDYES) break;
        path=chooseFile(true);
    }
    if (path.empty()) return false;
    const auto peers=savingPeers(path);
    bool gifOutput=_wcsicmp(path.extension().c_str(),L".gif")==0;
    if (document_->image().multiplePages && std::filesystem::exists(path) &&
        std::filesystem::equivalent(path,document_->path()))
        throw std::invalid_argument("複数ページ・フレームの原本を保護するため、別の保存先を選んでください。");
    int compression=document_->tiffCompression;
    if (detailed && isTiffPath(path)) {
        auto result=appDialogBox(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(207),window_,tiffDialog,
                                   reinterpret_cast<LPARAM>(&compression));
        if (result<0) throw std::runtime_error("TIFF設定を開けません。");
        if (result!=IDOK) return false;
    }
    auto indexed=document_->indexedOptions;
    if (detailed && _wcsicmp(path.extension().c_str(),L".png")==0) {
        IndexedDialogState state{&indexed,false};
        auto result=appDialogBox(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(106),window_,
                                   indexedDialog,reinterpret_cast<LPARAM>(&state));
        if (result==-1) throw std::runtime_error("PNG保存設定を開けません。");
        if (result!=IDOK) return false;
    }
    if (detailed && gifOutput) {
        indexed.png8=true;
        IndexedDialogState state{&indexed,true};
        auto result=appDialogBox(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(106),window_,indexedDialog,reinterpret_cast<LPARAM>(&state));
        if (result==-1) throw std::runtime_error("GIF保存設定を開けません。");
        if (result!=IDOK) return false;
        indexed.png8=false;
    }
    auto webp=document_->webpOptions;
    if (isWebPPath(path) && detailed) {
        auto result=appDialogBox(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(208),window_,webpDialog,
                                    reinterpret_cast<LPARAM>(&webp));
        if (result<0) throw std::runtime_error("WebP保存設定を表示できません。");
        if (result!=IDOK) return false;
    }
    auto options=document_->jpegOptions;
    if (isJpegPath(path) && (detailed || hasTransparency(document_->image()))) {
        JpegDialogState state{document_->image(),io_,options,displayCorrection_};
        GUID id{};
        check(CoCreateGuid(&id),"プレビュー名を作成できません。");
        wchar_t name[40]{};
        StringFromGUID2(id,name,40);
        state.temporary=path.parent_path()/(std::wstring(name)+L".jpg");
        auto result=appDialogBox(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(206),window_,jpegDialog,
                                   reinterpret_cast<LPARAM>(&state));
        if (result<0) throw std::runtime_error("JPEG保存プレビューを表示できません。");
        if (result!=IDOK) return false;
        options=state.options;
        if(!state.output || state.ready!=state.generation)throw std::logic_error("最新のプレビューがありません。");
        state.output->publish(std::filesystem::absolute(path),FilePublishPolicy::ReplaceExisting);
        document_->jpegOptions=options;
        document_->markSaved(std::move(path));
        notifySaved(peers);
        refresh();
        rememberFile(document_->path());
        return true;
    }
    if(isWebPPath(path)){
        WebPSaveProgress progress{document_->image(),path,webp};
        const bool previous=modalPreviewActive_;modalPreviewActive_=true;
        struct Guard{bool& value;bool previous;~Guard(){value=previous;}} guard{modalPreviewActive_,previous};
        const auto result=appDialogBox(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(231),window_,webpSaveProgress,reinterpret_cast<LPARAM>(&progress));
        if(progress.error)std::rethrow_exception(progress.error);
        if(result==-1)throw std::runtime_error("WebP保存画面を表示できません。");
        if(result!=IDOK)return false;
    }else io_.save(path,document_->image(),indexed.interlaced,options,compression,webp,indexed);
    if (isTiffPath(path)) document_->tiffCompression=compression;
    if (isJpegPath(path)) document_->jpegOptions=options;
    if (isWebPPath(path)) document_->webpOptions=webp;
    if (_wcsicmp(path.extension().c_str(),L".png")==0 || gifOutput) document_->indexedOptions=indexed;
    document_->markSaved(std::move(path));
    notifySaved(peers);
    refresh();
    rememberFile(document_->path());
    return true;
}
bool MainFrame::mayReplace() {
    if (!document_ || (!document_->path().empty() && !document_->dirty())) return true;
    const auto& b=document_->image().buffer;
    const auto name=document_->path().empty()?tabName(tabStore_.activeIndex()):document_->path().wstring()+L"\n"+tabName(tabStore_.activeIndex());
    const auto text=std::format(L"次の画像を保存しますか？\n\n{}\n{} × {} px / {} bit\n\nキャンセルすると、この画像を保持して操作を中止します。",name,b.width,b.height,b.depth);
    const bool previous=modalPreviewActive_;
    modalPreviewActive_=true;
    struct Guard {bool& flag;bool value;~Guard(){flag=value;}} guard{modalPreviewActive_,previous};
    const auto answer = MessageBoxW(window_,text.c_str(),L"画像の保存確認",MB_YESNOCANCEL|MB_ICONQUESTION);
    return answer == IDNO || (answer == IDYES && save(false));
}
bool MainFrame::closeCurrent() {
    if(!document_)return true;
    if(!mayReplace())return false;
    stopTabGesture();
    tabStore_.closeCurrent();document_=tabStore_.current();
    restoreTab();
    return true;
}
bool MainFrame::closeAll() {
    while(document_)if(!closeCurrent())return false;
    return true;
}
void MainFrame::open(const std::filesystem::path& path) {
    ImageDocument next(io_.load(path),path,size_t(historyMiB_)<<20);
    addDocument(std::move(next));rememberFile(document_->path());
}
void MainFrame::addDocument(ImageDocument next,bool inheritSaveSettings) {
    if(!inheritSaveSettings)applySaveDefaults(next,settings_.save);
    tabStore_.reserveAppend();
    stopTabGesture();zoomTool_=false;rememberTab();
    tabStore_.append(std::move(next));document_=tabStore_.current();
    refresh(true);
}
AppSettings MainFrame::sessionSettings() const {
    auto result=settings_;result.display=displayCorrection_;result.historyMiB=historyMiB_;result.grid=grid_;result.overlays=overlays_;
    result.colors=paintColors_;result.brush=brush_;result.fillTolerance=fillTolerance_;
    result.toolbar=toolbarVisible_;result.status=statusVisible_;return result;
}
void MainFrame::writeSettings(const AppSettings& settings) {
    if(settingsPath_.empty())return;
    if(!settingsWritable_)throw std::runtime_error("読み込めなかった設定ファイルを保護しているため、設定を保存できません。");
    saveAppSettings(settingsPath_,settings);
}
void MainFrame::setDisplayCorrection(const DisplayCorrection& settings){
    validateDisplayCorrection(settings);displayCorrection_=settings;canvas_.setDisplayCorrection(settings);
    cropPreviewGeometry_.reset();cropPreviewPixels_.clear();
    if(canvasWindow_)InvalidateRect(canvasWindow_,nullptr,FALSE);
    if(selectionPanel_)InvalidateRect(selectionPanel_,nullptr,FALSE);
}
void MainFrame::syncRecentMenu() {
    if(!recentMenu_)return;
    while(GetMenuItemCount(recentMenu_)>0)DeleteMenu(recentMenu_,0,MF_BYPOSITION);
    const auto& recent=settings_.recent;
    if(recent.paths.empty())AppendMenuW(recentMenu_,MF_STRING|MF_GRAYED,0,recent.limit?L"履歴はありません":L"履歴の記録は停止中");
    else for(size_t i=0;i<recent.paths.size();++i){const auto label=recentMenuLabel(i,recent.paths[i]);AppendMenuW(recentMenu_,MF_STRING,RecentFirst+i,label.c_str());}
    if(window_)DrawMenuBar(window_);
}
void MainFrame::rememberFile(const std::filesystem::path& path) {
    if(!settings_.recent.limit||path.empty())return;
    try {
        auto next=settings_.recent;rememberRecentFile(next,path);settings_.recent=std::move(next);syncRecentMenu();
        if(settingsWritable_)writeSettings(sessionSettings());
    }catch(const std::exception& ex){SetWindowTextW(status_,(L"画像の処理は完了しました。ファイル履歴の保存に失敗しました: "+message(ex)).c_str());}
}
void MainFrame::finishPolygon() {
    if (!document_) return;
    if (polygonDraft_.size()>3 && polygonDraft_.front()==polygonDraft_.back()) polygonDraft_.pop_back();
    auto bounds=polygonBounds(polygonDraft_,document_->image().buffer.width,document_->image().buffer.height);
    if (!bounds) {
        SetWindowTextW(status_,L"面積のある多角形を3点以上で指定してください。");
        return;
    }
    try { applySelection({*bounds,false,std::move(polygonDraft_)},selectionBase_,gestureOperation_); }
    catch (...) { cancelSelectionGesture(); refresh(); throw; }
    polygonDraft_.clear();
    refresh();
}
void MainFrame::setSelection(SelectionMask mask) {
    if (!mask.active()) mask={}; // An empty operation result explicitly clears the visible selection.
    selection_=mask.region; currentEllipse_=mask.ellipse;
    selectionPolygon_=std::move(mask.polygon); selectionRaster_=std::move(mask.raster);
}
void MainFrame::applySelection(SelectionMask mask,const SelectionMask& base,SelectionOperation operation) {
    if (!document_) return;
    auto result=combineSelections(base,mask,operation,document_->image().buffer.width,document_->image().buffer.height);
    setSelection(std::move(result));
    selectionGesture_=false; selectionBase_={};
}
void MainFrame::cancelSelectionGesture() {
    if (selectionGesture_) setSelection(std::move(selectionBase_));
    selectionGesture_=false; selectionBase_={}; polygonDraft_.clear();
}
void MainFrame::cancelPaint() {
    if(canvasWindow_) KillTimer(canvasWindow_,SprayTimer);
    paintStroke_.reset(); lastPaintPoint_.reset();
    if(GetCapture()==canvasWindow_) ReleaseCapture();
    if(canvasWindow_) InvalidateRect(canvasWindow_,nullptr,FALSE);
}
void MainFrame::updatePaint(POINT point) {
    if(!paintStroke_ || !document_) return;
    const auto& image=document_->image().buffer;
    const double x=(point.x-view_.x)/view_.scale,y=(point.y-view_.y)/view_.scale;
    if(x<0 || y<0 || x>=image.width || y>=image.height) { lastPaintPoint_.reset(); return; }
    SelectionPoint q{int(std::floor(x)),int(std::floor(y))};
    if(paintTool_==PaintTool::Line) {
        PaintStroke candidate(image.width,image.height,paintRight_?paintColors_.background:paintColors_.foreground,brush_,selectionMask(),document_->historyLimit()/image.pixelBytes());
        candidate.segment(paintAnchor_,q); paintStroke_=std::move(candidate);
    } else if(paintTool_!=PaintTool::Spray) paintStroke_->segment(lastPaintPoint_.value_or(q),q);
    lastPaintPoint_=q; InvalidateRect(canvasWindow_,nullptr,FALSE);
}
SelectionOperation MainFrame::selectionOperation(WPARAM keys) const {
    if (keys&MK_CONTROL) return keys&MK_SHIFT?SelectionOperation::Add:SelectionOperation::Subtract;
    return selectionOperation_;
}
void MainFrame::cancelZoom() {
    if(!zoomDragging_) return;
    zoomDragging_=false; view_=zoomOriginal_; fitView_=zoomFitOriginal_;
    if(GetCapture()==canvasWindow_) ReleaseCapture();
}
void MainFrame::command(int id) {
    if(modalPreviewActive_||!IsWindowEnabled(window_)) return;
    const auto preset=commandZoom(id);
    const bool legacySelection=id==802||id==804;
    id=canonicalCommand(id);
    if(id==NoTool||legacySelection){
        if(!document_)return;
        stopTabGesture();zoomTool_=false;paintTool_=PaintTool::None;undoPaintSource_.reset();eyedropper_=false;
        rotatedCropMode_=false;cropPoints_.clear();rotatedCrop_.reset();cropPreviewGeometry_.reset();cropPreviewPixels_.clear();++cropRevision_;
        noTool_=id==NoTool;similarSelection_=false;polygonMode_=legacySelection&&!selectionPolygon_.empty();ellipseSelection_=legacySelection&&currentEllipse_;
        if(legacySelection)showSelectionPanel();
        refresh();return;
    }
    if(id==Switch||id==PreviousTab){if(tabStore_.size()>1)switchTab((tabStore_.activeIndex()+tabStore_.size()+(id==Switch?1:-1))%tabStore_.size());return;}
    if(id==TabList){showTabList();return;}
    if(id==BatchPrepare){
        if(!document_||paintStroke_||cropDragging_||zoomDragging_||selectionGesture_||panning_)return;
        std::vector<BatchDialogSource> sources;for(size_t i=0;i<tabStore_.size();++i){const auto& doc=tabDocument(i);sources.push_back({{tabStore_.state(i).id,doc.path(),true},tabName(i),&doc.image()});}
        modalPreviewActive_=true;
        try{
            showBatchJpegExport(window_,sources,document_->jpegOptions,[&](HWND owner,uint64_t id,const PngImage& image,const JpegOptions& options)->std::optional<BatchPreviewSummary>{
                GUID guid{};check(CoCreateGuid(&guid),"プレビュー名を作成できません。");wchar_t name[40]{};StringFromGUID2(guid,name,40);
                auto folder=std::filesystem::temp_directory_path()/(std::wstring(L"aldibas-batch-preview-")+name);
                if(!std::filesystem::create_directory(folder))throw std::runtime_error("プレビューの一時フォルダーを作成できません。");
                struct FolderGuard{std::filesystem::path p;~FolderGuard(){RemoveDirectoryW(p.c_str());}}guard{folder};
                JpegDialogState state{image,io_,options,displayCorrection_};state.temporary=folder/L"preview.jpg";state.previewOnly=true;state.sourceId=id;
                auto result=appDialogBox(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(206),owner,jpegDialog,reinterpret_cast<LPARAM>(&state));
                if(result==-1)throw std::runtime_error("代表画像のプレビューを開けません。");if(result!=IDOK)return {};return BatchPreviewSummary{state.options,state.bytes};
            });
        }catch(...){modalPreviewActive_=false;throw;}
        modalPreviewActive_=false;refresh();return;
    }
    if(id==About){
        if(paintStroke_||cropDragging_||zoomDragging_||selectionGesture_||panning_)return;
        modalPreviewActive_=true;
        try{if(appDialogBox(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(226),window_,aboutDialog,0)==-1)throw std::runtime_error("バージョン情報を開けません。");}
        catch(...){modalPreviewActive_=false;throw;}
        modalPreviewActive_=false;refresh();return;
    }
    if(id==LicenseInfo){
        if(paintStroke_||cropDragging_||zoomDragging_||selectionGesture_||panning_)return;
        const bool previous=modalPreviewActive_;modalPreviewActive_=true;
        struct Guard {bool& value;bool previous;~Guard(){value=previous;}} guard{modalPreviewActive_,previous};
        showLicenseDialog(window_);return;
    }
    if(id==FontSettings){
        if(paintStroke_||cropDragging_||zoomDragging_||selectionGesture_||panning_)return;
        auto next=sessionSettings();modalPreviewActive_=true;
        try{if(editUiFont(window_,next.font)){writeSettings(next);settings_=std::move(next);}}
        catch(...){modalPreviewActive_=false;throw;}
        modalPreviewActive_=false;refresh();return;
    }
    if(id==MonitorCorrection){
        if(paintStroke_||cropDragging_||zoomDragging_||selectionGesture_||panning_)return;
        auto next=sessionSettings();const auto original=displayCorrection_;modalPreviewActive_=true;
        try{if(editDisplayCorrection(window_,next.display,[&](const auto& s){setDisplayCorrection(s);})){writeSettings(next);settings_=std::move(next);setDisplayCorrection(settings_.display);}else setDisplayCorrection(original);}
        catch(...){setDisplayCorrection(original);modalPreviewActive_=false;throw;}
        modalPreviewActive_=false;refresh();return;
    }
    if(id>=RecentFirst&&id<RecentFirst+int(MaxRecentFiles)) {
        if(paintStroke_||cropDragging_||zoomDragging_||selectionGesture_||panning_)return;
        const auto index=size_t(id-RecentFirst);if(index>=settings_.recent.paths.size())return;
        const auto path=settings_.recent.paths[index];open(path);return;
    }
    if(id==RecentSettings) {
        if(paintStroke_||cropDragging_||zoomDragging_||selectionGesture_||panning_)return;
        auto next=sessionSettings();modalPreviewActive_=true;
        try{if(editRecentFiles(window_,next.recent)){writeSettings(next);settings_=std::move(next);syncRecentMenu();}}
        catch(...){modalPreviewActive_=false;throw;}
        modalPreviewActive_=false;refresh();return;
    }
    if(id==CommonSaveSettings) {
        if(paintStroke_||cropDragging_||zoomDragging_||selectionGesture_||panning_)return;
        auto candidate=sessionSettings();modalPreviewActive_=true;
        try {if(editSaveDefaults(window_,candidate.save)){writeSettings(candidate);settings_=std::move(candidate);}}
        catch(...){modalPreviewActive_=false;throw;}
        modalPreviewActive_=false;refresh();return;
    }
    if(id==MinimizeAll) {
        if(paintStroke_||cropDragging_||zoomDragging_||selectionGesture_||panning_)return;
        ShowWindow(window_,SW_MINIMIZE);return;
    }
    if(id==Capture || id==Wallpaper) {
        if(paintStroke_||cropDragging_||zoomDragging_||selectionGesture_||panning_||(id==Wallpaper&&!document_))return;
        modalPreviewActive_=true;
        try {
            if(id==Capture) {
                auto captured=showScreenCapture(window_);
                modalPreviewActive_=false;
                if(captured)addDocument(ImageDocument(std::move(*captured),{},size_t(historyMiB_)<<20));
            } else {showWallpaper(window_,io_,document_->image());modalPreviewActive_=false;}
        } catch(...) {modalPreviewActive_=false;refresh();throw;}
        refresh();return;
    }
    if(id==FullScreen || id==ToolbarToggle || id==StatusToggle) {
        cancelZoom(); cancelCropDrag(); cancelPaint();
        if(id==FullScreen) toggleFullScreen();
        else {if(id==ToolbarToggle) toolbarVisible_=!toolbarVisible_; else statusVisible_=!statusVisible_; layout();}
        refresh(); return;
    }
    if(id==ImageInfo) {
        if(!document_ || paintStroke_ || cropDragging_) return;
        cancelZoom(); modalPreviewActive_=true;
        try {showImageInformation(window_,*document_);}
        catch(...) {modalPreviewActive_=false; throw;}
        modalPreviewActive_=false; refresh(); return;
    }
    const bool interruptedZoom=zoomDragging_;
    cancelZoom();
    if(id==Clear && interruptedZoom) {refresh(); return;}
    if(id==ZoomTool) {
        if(!document_ || paintStroke_ || cropDragging_) return;
        cancelSelectionGesture(); cancelPaint(); polygonDraft_.clear(); rotatedCropMode_=false;
        paintTool_=PaintTool::None; eyedropper_=false;
        noTool_=false;zoomTool_=!zoomTool_; refresh(); return;
    }
    if(id==Clear && zoomTool_) {
        if(zoomDragging_) {view_=zoomOriginal_; zoomDragging_=false; ReleaseCapture();}
        else zoomTool_=false;
        refresh(); return;
    }
    if(id!=ZoomIn && id!=ZoomOut && id!=Fit && id!=ZoomQuick && !(id>=Zoom6 && id<=Zoom1600)) zoomTool_=false;

    if(id==ZoomQuick || (id>=Zoom6 && id<=Zoom1600)) {
        if(!document_ || paintStroke_ || cropDragging_) return;
        const float next=id==ZoomQuick?(std::abs(view_.scale-1.f)<.0001f?8.f:1.f):*preset;
        RECT rect{}; GetClientRect(canvasWindow_,&rect);
        const float x=rect.right/2.f,y=rect.bottom/2.f;
        view_.x=x-(x-view_.x)*next/view_.scale;
        view_.y=y-(y-view_.y)*next/view_.scale;
        view_.scale=next; fitView_=false; refresh(); return;
    }

    if(id==SelectionBoundary || id==PixelGrid || id==MaskOverlay || id==MaskImage) {
        if(paintStroke_ || cropDragging_) return;
        if(id==SelectionBoundary) overlays_.selectionBoundary=!overlays_.selectionBoundary;
        else if(id==PixelGrid) overlays_.pixelGrid=!overlays_.pixelGrid;
        else {const auto mode=id==MaskOverlay?MaskView::Overlay:MaskView::Image; overlays_.mask=overlays_.mask==mode?MaskView::None:mode;}
        canvas_.setOverlays(overlays_); refresh(); return;
    }
    if(id==GridToggle) {
        grid_.enabled=!grid_.enabled; canvas_.setGrid(grid_); refresh(); return;
    }
    if(id==GridOptions) {
        modalPreviewActive_=true;
        auto preview=[&](const GridSettings& next) {canvas_.setGrid(next); InvalidateRect(canvasWindow_,nullptr,FALSE);};
        try {editGrid(window_,grid_,preview);}
        catch(...) {modalPreviewActive_=false; canvas_.setGrid(grid_); InvalidateRect(canvasWindow_,nullptr,FALSE); throw;}
        modalPreviewActive_=false; refresh(); return;
    }
    if(id==PixelInfo) {showPixelInfo(); return;}
    if(id==ImageHistogramWindow) {showImageHistogram(); return;}
    if(id>=ChannelNormal && id<=ChannelCr) {
        if(document_ && !paintStroke_ && !cropDragging_) {displayChannel_=DisplayChannel(id-ChannelNormal); overlays_.mask=MaskView::None; canvas_.setOverlays(overlays_); canvas_.clearImage(); refresh();}
        return;
    }
    if(id==408) id=Brightness; // Legacy brightness filter opens the integrated color adjustment UI.
    const std::pair<int,FilterKind> filterCommands[]{
        {FilterSharpen,FilterKind::Sharpen},{FilterGaussian,FilterKind::Gaussian},{FilterAverage,FilterKind::Average},
        {FilterBlur,FilterKind::Blur},{FilterMedian,FilterKind::Median},{FilterNoise,FilterKind::Noise},
        {FilterSobel,FilterKind::Sobel},{FilterMosaic,FilterKind::Mosaic},{FilterInvert,FilterKind::Invert},
        {FilterMotion,FilterKind::Motion},{FilterCustom,FilterKind::Custom},{FilterSg,FilterKind::SgSmooth},{FilterSgDetail,FilterKind::SgDetail},{FilterHampel,FilterKind::Hampel}};
    for(const auto& [command,kind]:filterCommands) if(id==command) {
        if(!document_ || paintStroke_ || rotatedCropMode_ || !polygonDraft_.empty()) return;
        FilterOptions options; options.kind=kind; options.mask=selectionMask(); resetFilterKernel(options);
        modalPreviewActive_=true;
        auto preview=[&](const PngImage* next,Rect region) {
            filterPreview_=next; filterPreviewRegion_=region;
            canvas_.invalidateFilterPreview(); InvalidateRect(canvasWindow_,nullptr,FALSE);
        };
        std::optional<PngImage> accepted;
        try {accepted=editFilter(window_,document_->image(),document_->historyLimit(),options,preview);}
        catch(...) {filterPreview_=nullptr; modalPreviewActive_=false; canvas_.invalidateFilterPreview(); InvalidateRect(canvasWindow_,nullptr,FALSE); throw;}
        filterPreview_=nullptr; modalPreviewActive_=false; canvas_.invalidateFilterPreview();
        if(accepted && document_->commitFilter(options,std::move(accepted->buffer)))canvas_.clearImage();
        refresh();
        return;
    }
    if(id==Composite && document_ && !paintStroke_ && !rotatedCropMode_ && polygonDraft_.empty()) {
        CompositeOptions options; options.mask=selectionMask();
        std::optional<PngImage> prepared;
        const auto originalView=view_;
        modalPreviewActive_=true;
        bool accepted=false;
        auto preview=[&](const PngImage* source,const CompositeOptions& next,const View& view) {
            compositeSource_=source; compositeOptions_=next; view_=view;
            canvas_.clearImage(); InvalidateRect(canvasWindow_,nullptr,FALSE); UpdateWindow(canvasWindow_);
        };
        try {
            std::vector<std::wstring> sourceLabels;for(size_t i=0;i<tabStore_.size();++i)if(i!=tabStore_.activeIndex())sourceLabels.push_back(tabName(i));
            auto sources=tabStore_.inactive();
            accepted=editComposite(window_,canvasWindow_,io_,document_->image(),sources,originalView,prepared,options,preview,displayCorrection_,sourceLabels);
        }
        catch(...) { compositeSource_=nullptr; modalPreviewActive_=false; view_=originalView; canvas_.clearImage(); InvalidateRect(canvasWindow_,nullptr,FALSE); throw; }
        compositeSource_=nullptr; modalPreviewActive_=false; view_=originalView; canvas_.clearImage();
        if(accepted && prepared && document_->composite(*prepared,options)) refresh(true); else refresh();
        return;
    }

    if(cropDragging_) { if(id==Clear) { cancelCropDrag(); refresh(); } return; }
    auto leaveCrop=[&](){rotatedCropMode_=false; cropPoints_.clear(); rotatedCrop_.reset(); cropPreviewGeometry_.reset(); cropPreviewPixels_.clear(); ++cropRevision_;};
    if(rotatedCropMode_ && id==Clear) { leaveCrop(); refresh(); return; }
    if(rotatedCropMode_ && id==Crop) { finishRotatedCrop(false); return; }
    if(rotatedCropMode_) {
        auto action=std::find_if(std::begin(actions),std::end(actions),[&](const Action& item){return item.id==id;});
        if(action!=std::end(actions) && (action->group==1 || action->group==5) && id!=NumericSelection && id!=ThreePointCrop && id!=RectSelect && id!=EllipseSelect && id!=PolygonSelect && id!=SimilarSelect && id!=Eyedropper && id!=Pen && id!=LinePen && id!=Fill && id!=Spray && id!=UndoPen) return;
    }
    if(paintStroke_) { if(id==Clear) { cancelPaint(); refresh(); } return; }
    if(id==ThreePointCrop && document_) {
        noTool_=false;
        if(!rotatedCropMode_) { cancelSelectionGesture(); cancelPaint(); undoPaintSource_.reset(); paintTool_=PaintTool::None; eyedropper_=false; cropSizeManual_=false; cropPoints_.clear(); rotatedCrop_.reset(); rotatedCropMode_=true; ++cropRevision_; }
        showSelectionPanel(); refresh(); return;
    }
    if(id==Clear && paintTool_!=PaintTool::None) { paintTool_=PaintTool::None; undoPaintSource_.reset(); refresh(); return; }
    if(id==BrushOptions) {
        BrushOptionsData data{brush_,fillTolerance_};
        auto result=appDialogBox(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(213),window_,brushDialog,reinterpret_cast<LPARAM>(&data));
        if(result==-1) throw std::runtime_error("描画設定を開けません。");
        if(result==IDOK) { brush_=data.brush; fillTolerance_=data.tolerance; }
        refresh(); return;
    }
    if((id==Pen || id==LinePen || id==Fill || id==Spray || id==UndoPen) && document_) {
        auto restore=id==UndoPen?document_->captureUndoPaintSource():std::shared_ptr<const UndoPaintSource>{};
        if(id==UndoPen && !restore) { SetWindowTextW(status_,L"アンドゥペンには、現在と同じ寸法・深度の直前編集の履歴が必要です。"); return; }
        noTool_=false;
        leaveCrop();
        cancelSelectionGesture(); cancelPaint();
        undoPaintSource_=std::move(restore);
        paintTool_=id==Pen?PaintTool::Freehand:id==LinePen?PaintTool::Line:id==Spray?PaintTool::Spray:id==UndoPen?PaintTool::Restore:PaintTool::Fill;
        eyedropper_=false; refresh(); return;
    }
    if(id==PaintColorSettings) {
        const std::vector<std::uint8_t> emptyProfile;
        editPaintColors(window_,io_,paintColors_,document_?document_->image().buffer.depth:8,document_?document_->image().icc:emptyProfile,displayCorrection_);
        refresh(); return;
    }
    if(id==SwapPaintColors || id==ResetPaintColors) {
        if(id==SwapPaintColors) paintColors_.swap(); else paintColors_.reset();
        refresh(); return;
    }
    if(id==Eyedropper && document_) {
        noTool_=false;
        leaveCrop();
        undoPaintSource_.reset();
        paintTool_=PaintTool::None;
        cancelSelectionGesture();
        if(GetCapture()==canvasWindow_) ReleaseCapture();
        eyedropper_=true; refresh(); return;
    }
    if(id==Clear && eyedropper_) { eyedropper_=false; refresh(); return; }
    if (id==NumericSelection) { noTool_=false;showSelectionPanel();refresh();return; }
    if (id==Crop && selectionPanel_ && panelSupported_ && !panelValid_) return;
    if (id>=SelectionReplace && id<=SelectionIntersect) { selectionOperation_=SelectionOperation(id-SelectionReplace); refresh(); return; }
    if (id==SelectionInvert && document_) {
        cancelSelectionGesture();
        if (GetCapture()==canvasWindow_) ReleaseCapture();
        auto result=invertSelection(selectionMask(),document_->image().buffer.width,document_->image().buffer.height);
        setSelection(std::move(result)); refresh(); return;
    }
    if (id==SimilarSelect && document_) {
        SimilarOptions options{similarTolerance_,similarContiguous_};
        auto result=appDialogBox(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(211),window_,similarDialog,reinterpret_cast<LPARAM>(&options));
        if(result==-1) throw std::runtime_error("近似色選択の設定を開けません。");
        if(result!=IDOK) return;
        cancelSelectionGesture();
        if (GetCapture()==canvasWindow_) ReleaseCapture();
        if (!similarSelection_ && selectionOperation_==SelectionOperation::Replace) setSelection({});
        similarTolerance_=options.tolerance; similarContiguous_=options.contiguous;
        leaveCrop();
        undoPaintSource_.reset();
        paintTool_=PaintTool::None;
        eyedropper_=false;
        noTool_=false;similarSelection_=true; ellipseSelection_=false; polygonMode_=false;
        refresh(); return;
    }
    if (id==RectSelect || id==EllipseSelect || id==PolygonSelect) {
        noTool_=false;
        leaveCrop();
        undoPaintSource_.reset();
        paintTool_=PaintTool::None;
        eyedropper_=false;
        cancelSelectionGesture();
        if (GetCapture()==canvasWindow_) ReleaseCapture();
        ellipseSelection_=id==EllipseSelect;
        polygonMode_=id==PolygonSelect;
        similarSelection_=false;
        if(selectionOperation_==SelectionOperation::Replace) setSelection({});
        refresh();
        return;
    }
    if (id==Crop && !polygonDraft_.empty()) { finishPolygon(); return; }
    if (id==HistorySettings) {
        auto result=appDialogBox(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(185),window_,
                                    historyDialog,reinterpret_cast<LPARAM>(&historyMiB_));
        if (result==-1) throw std::runtime_error("履歴設定画面を開けません。");
        if (result==IDOK) {
            const size_t bytes=size_t(historyMiB_) << 20;
            tabStore_.setHistoryLimit(bytes);
            if(undoPaintSource_ && undoPaintSource_->buffer.pixels.size()>bytes) {
                undoPaintSource_.reset(); if(paintTool_==PaintTool::Restore) paintTool_=PaintTool::None;
            }
            refresh();
        }
        return;
    }
    if (id == New) {
        NewImageOptions options;
        auto result=appDialogBox(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(102),window_,newImageDialog,reinterpret_cast<LPARAM>(&options));
        if (result==-1) throw std::runtime_error("新規画像の設定画面を開けません。");
        if (result==IDOK) {
            InputMemoryScope memory(checkProcessInputMemory);
            addDocument(ImageDocument::create(options.width,options.height,options.depth,options.transparent,size_t(historyMiB_)<<20));
        }
    } else if (id == Open) {
        auto path = chooseFile(false);
        if (!path.empty()) open(path);
    } else if (id == Paste) {
        try {
            addDocument(ImageDocument(pasteImage(window_, io_), {}, size_t(historyMiB_) << 20));
        } catch (const std::exception& ex) { SetWindowTextW(status_, message(ex).c_str()); }
    } else if (id == Exit) SendMessageW(window_, WM_CLOSE, 0, 0);
    else if(id==CloseAll) {closeAll();}
    else if (document_) {
        switch (id) {
        case Duplicate: {
            InputMemoryScope memory(checkProcessInputMemory);
            addDocument(document_->duplicate(),true);
            break;
        }
        case ViewportCopy:{
            InputMemoryScope memory(checkProcessInputMemory);
            if(!polygonDraft_.empty())break;
            RECT area{};GetClientRect(canvasWindow_,&area);
            const auto visible=view_.visibleRect(document_->image().buffer,area.right,area.bottom);
            if(visible.width()>0&&visible.height()>0){auto image=copySelection(document_->image(),visible);addDocument(ImageDocument(std::move(image),{},size_t(historyMiB_)<<20));}
            break;
        }
        case ClearHistory:
            if ((document_->canUndo() || document_->canRedo()) &&
                MessageBoxW(window_,L"現在の画像のUndo／Redo履歴を解放します。履歴は復元できません。続けますか？",L"編集履歴を解放",MB_YESNO|MB_DEFBUTTON2|MB_ICONQUESTION)==IDYES) {
                document_->clearHistory();
                undoPaintSource_.reset(); if(paintTool_==PaintTool::Restore) paintTool_=PaintTool::None;
                refresh();
            }
            break;
        case Copy: case CopyAll:
            copyImage(window_, io_, document_->image(), id == Copy ? selection_ : Rect{},id==Copy ? selectionMask() : SelectionMask{});
            break;
        case Close:
            closeCurrent();
            break;
        case SaveOptions: save(true,true); break;
        case Save: case SaveAs: save(id == SaveAs); break;
        case Hue: case Saturation: case Gamma: case Brightness: {
            auto r=selection_;
            const auto& b=document_->image().buffer;
            const bool selected = r.width()>0 && r.height()>0;
            if (!selected) r={0,0,b.width,b.height};
            ToneSettings tone(document_->image(),r,selected,document_->historyLimit(),selectionMask());
            tone.focus=id==Hue ? 113 : id==Saturation ? 114 : id==Gamma ? 111 : 101;
            modalPreviewActive_=true;
            auto result=appDialogBox(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(123),window_,toneDialog,reinterpret_cast<LPARAM>(&tone));
            tone.job.shutdown();
            modalPreviewActive_=false;
            if (result==-1) throw std::runtime_error("色調整画面を開けません。");
            previewRegion_={}; previewCurve_.clear();
            filterPreview_=nullptr; canvas_.clearImage();
            InvalidateRect(canvasWindow_,nullptr,FALSE);
            if (result==IDOK && tone.patch && document_->commitAdjustment(r,std::move(tone.patch->buffer))) {
                canvas_.clearImage();
                refresh();
            }
            break;
        }
        case CustomCurve: {
            CurveSettings settings;
            auto result=appDialogBox(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(127),window_,curveDialog,
                                        reinterpret_cast<LPARAM>(&settings));
            customPreview_={};
            previewRegion_={};
            InvalidateRect(canvasWindow_,nullptr,FALSE);
            if (result==-1) throw std::runtime_error("カスタムカーブ画面を開けません。");
            if (result!=IDOK || std::all_of(settings.channels.begin(),settings.channels.end(),
                                            [](const Knots& points){ return points==identity; })) break;
            const auto& image=document_->image().buffer;
            auto curves=customCurves(settings,image.depth);
            Rect region=selection_;
            if (region.width()<=0 || region.height()<=0) region={0,0,image.width,image.height};
            if (document_->applyCurves(region,{curves[0],curves[1],curves[2]},0,0,selectionMask())) {
                canvas_.clearImage();
                refresh();
            }
            break;
        }
        case Resize: case ArbitraryRotate: {
            modalPreviewActive_=true;
            std::optional<PngImage> result;
            try{const auto& color=paintColors_.background;result=editGeometry(window_,*document_,id==ArbitraryRotate,{uint16_t(color.sample(0,16)),uint16_t(color.sample(1,16)),uint16_t(color.sample(2,16))});}
            catch(...){modalPreviewActive_=false;throw;}
            modalPreviewActive_=false;
            if(result&&document_->commitGeometry(std::move(*result)))refresh(true);else refresh();
            break;
        }
        case FlipH: case FlipV: case Right90: case Left90: case HalfTurn: {
            Transform op = Transform::HalfTurn;
            if (id == FlipH) op = Transform::FlipH;
            if (id == FlipV) op = Transform::FlipV;
            if (id == Right90) op = Transform::Right90;
            if (id == Left90) op = Transform::Left90;
            document_->transform(op);
            refresh(true);
            break;
        }
        case Crop:
            if (selection_.width()>0 && selection_.height()>0 && document_->crop(selection_,selectionMask())) refresh(true);
            break;
        case Undo: if (document_->undo()) refresh(true); break;
        case Redo: if (document_->redo()) refresh(true); break;
        case Clear:
            if (selectionGesture_) cancelSelectionGesture();
            else setSelection({});
            if (GetCapture()==canvasWindow_) ReleaseCapture();
            polygonDraft_.clear(); refresh(); break;
        case Fit: fit(); refresh(); break;
        case ZoomIn: case ZoomOut: {
            RECT r{};
            GetClientRect(canvasWindow_, &r);
            POINT pt{r.right/2,r.bottom/2};
            ClientToScreen(canvasWindow_,&pt);
            SendMessageW(canvasWindow_,WM_MOUSEWHEEL,MAKEWPARAM(0,id==ZoomIn?WHEEL_DELTA:-WHEEL_DELTA),MAKELPARAM(pt.x,pt.y));
            break;
        }
        }
    }
}

void MainFrame::updateWindowIcons(unsigned dpi) {
    const auto instance=GetModuleHandleW(nullptr);
    auto load=[&](int x,int y){return static_cast<HICON>(LoadImageW(instance,MAKEINTRESOURCEW(IDI_ALDIBAS),IMAGE_ICON,
        GetSystemMetricsForDpi(x,dpi),GetSystemMetricsForDpi(y,dpi),0));};
    const auto iconLarge=load(SM_CXICON,SM_CYICON),iconSmall=load(SM_CXSMICON,SM_CYSMICON);
    if(!iconLarge || !iconSmall){if(iconLarge)DestroyIcon(iconLarge);if(iconSmall)DestroyIcon(iconSmall);return;}
    SendMessageW(window_,WM_SETICON,ICON_BIG,reinterpret_cast<LPARAM>(iconLarge));
    SendMessageW(window_,WM_SETICON,ICON_SMALL,reinterpret_cast<LPARAM>(iconSmall));
    if(largeIcon_)DestroyIcon(largeIcon_);if(smallIcon_)DestroyIcon(smallIcon_);
    largeIcon_=iconLarge;smallIcon_=iconSmall;
}
LRESULT MainFrame::handle(HWND hwnd, UINT m, WPARAM w, LPARAM l) {
    if(screenColorMessage(io_,hwnd,m,w))return 0;
    switch (m) {
    case CurvePreviewMessage:
        if (document_) {
            const auto& settings=*reinterpret_cast<const CurveSettings*>(l);
            const auto& image=document_->image().buffer;
            previewRegion_=selection_;
            if (previewRegion_.width()<=0 || previewRegion_.height()<=0)
                previewRegion_={0,0,image.width,image.height};
            if (std::all_of(settings.channels.begin(),settings.channels.end(),
                            [](const Knots& points){ return points==identity; })) customPreview_={};
            else customPreview_=customCurves(settings,image.depth);
            InvalidateRect(canvasWindow_,nullptr,FALSE);
        }
        return 0;
    case TonePreviewMessage:
        if (w && document_) {
            const auto& tone=*reinterpret_cast<const ToneSettings*>(l);
            filterPreview_=tone.patch?&*tone.patch:nullptr;
            filterPreviewRegion_=tone.region;
        } else {
            filterPreview_=nullptr;
            previewRegion_={};
            previewCurve_.clear();
        }
        canvas_.invalidateFilterPreview();
        InvalidateRect(canvasWindow_,nullptr,FALSE);
        return 0;
    case WM_CREATE: {
        updateWindowIcons(GetDpiForWindow(hwnd));
        HINSTANCE inst = reinterpret_cast<CREATESTRUCTW*>(l)->hInstance;
        uiFont_=createUiFont(GetDpiForWindow(hwnd));
        for (const auto& a : actions) if (a.button) {
            HWND btn = CreateWindowW(L"BUTTON",a.button,WS_CHILD|WS_VISIBLE|BS_PUSHBUTTON,0,0,0,0,hwnd,
                reinterpret_cast<HMENU>(static_cast<UINT_PTR>(a.id)),inst,nullptr);
            SendMessageW(btn,WM_SETFONT,reinterpret_cast<WPARAM>(uiFont_),FALSE);
        }
        status_ = CreateWindowW(L"STATIC",L"",WS_CHILD|WS_VISIBLE|SS_NOPREFIX,0,0,0,0,hwnd,nullptr,inst,nullptr);
        SendMessageW(status_,WM_SETFONT,reinterpret_cast<WPARAM>(uiFont_),FALSE);
        canvasWindow_ = CreateWindowW(L"Aldibas.Canvas",L"",WS_CHILD|WS_VISIBLE,0,0,1,1,hwnd,nullptr,inst,this);
        if (!canvasWindow_) return -1;
        tabsWindow_=CreateWindowExW(0,WC_TABCONTROLW,L"",WS_CHILD|TCS_SINGLELINE|TCS_TOOLTIPS|TCS_FOCUSNEVER,0,0,1,1,hwnd,reinterpret_cast<HMENU>(961),inst,nullptr);
        tabClose_=CreateWindowW(L"BUTTON",L"閉じる ×",WS_CHILD|BS_PUSHBUTTON,0,0,1,1,hwnd,reinterpret_cast<HMENU>(Close),inst,nullptr);
        tabList_=CreateWindowW(L"BUTTON",L"一覧 ▾",WS_CHILD|BS_PUSHBUTTON,0,0,1,1,hwnd,reinterpret_cast<HMENU>(TabList),inst,nullptr);
        if(!tabsWindow_||!tabClose_||!tabList_)return -1;
        SendMessageW(TabCtrl_GetToolTips(tabsWindow_),TTM_SETMAXTIPWIDTH,0,scaled(hwnd,600));
        for(auto control:{tabsWindow_,tabClose_,tabList_})SendMessageW(control,WM_SETFONT,reinterpret_cast<WPARAM>(uiFont_),FALSE);
        DragAcceptFiles(hwnd,TRUE);
        layout();
        refresh();
        return 0;
    }
    case WM_SIZE: if (canvasWindow_ && w!=SIZE_MINIMIZED) {layout();refresh();} return 0;
    case WM_DPICHANGED: {
        updateWindowIcons(HIWORD(w));
        auto nextFont=createUiFont(HIWORD(w));auto oldFont=uiFont_;uiFont_=nextFont;
        for(const auto& a:actions)if(a.button)SendDlgItemMessageW(hwnd,a.id,WM_SETFONT,reinterpret_cast<WPARAM>(uiFont_),TRUE);
        for(auto control:{tabsWindow_,tabClose_,tabList_,status_})SendMessageW(control,WM_SETFONT,reinterpret_cast<WPARAM>(uiFont_),TRUE);if(oldFont)DeleteObject(oldFont);
        auto r = reinterpret_cast<RECT*>(l);
        MONITORINFO monitor{sizeof(monitor)};
        if(fullScreen_ && GetMonitorInfoW(MonitorFromRect(r,MONITOR_DEFAULTTONEAREST),&monitor)) r=&monitor.rcMonitor;
        SetWindowPos(hwnd,nullptr,r->left,r->top,r->right-r->left,r->bottom-r->top,SWP_NOZORDER|SWP_NOACTIVATE);
        return 0;
    }
    case WM_NOTIFY: {
        auto* notification=reinterpret_cast<NMHDR*>(l);
        if(notification->hwndFrom==tabsWindow_&&notification->code==TCN_SELCHANGE){const auto index=TabCtrl_GetCurSel(tabsWindow_);if(index>=0)switchTab(size_t(index));return 0;}
        if(notification->code==TTN_GETDISPINFOW&&notification->hwndFrom==TabCtrl_GetToolTips(tabsWindow_)){
            auto* info=reinterpret_cast<NMTTDISPINFOW*>(l);auto index=size_t(info->hdr.idFrom);
            if(index<tabStore_.size()){const auto& d=tabDocument(index);tabTooltip_=d.path().empty()?tabName(index):d.path().wstring();info->lpszText=tabTooltip_.data();}return 0;
        }
        break;
    }
    case WM_COMMAND: command(LOWORD(w)); return 0;
    case WM_ENABLE:
        if (selectionPanel_) EnableWindow(selectionPanel_,w!=FALSE && !paintStroke_ && !cropDragging_);
        if(pixelInfoPanel_) EnableWindow(pixelInfoPanel_,w!=FALSE);
        if(imageHistogramPanel_) EnableWindow(imageHistogramPanel_,w!=FALSE);
        return 0;
    case WM_MOUSEWHEEL:
        if (document_) return SendMessageW(canvasWindow_, m, w, l);
        break;
    case WM_DROPFILES: {
        auto drop = reinterpret_cast<HDROP>(w);
        struct DropGuard { HDROP drop; ~DropGuard(){ DragFinish(drop); } } guard{drop};
        if(modalPreviewActive_||!IsWindowEnabled(hwnd)) return 0;
        for(UINT i=0;i<DragQueryFileW(drop,0xffffffff,nullptr,0);++i){
        const auto length = DragQueryFileW(drop,i,nullptr,0);
        if (length) {
            std::wstring path(length+1,L'\0');
            DragQueryFileW(drop,i,path.data(),length+1);
            path.resize(length);
            try{open(path);}catch(const std::exception& ex){MessageBoxW(hwnd,message(ex).c_str(),L"画像の読み込み",MB_OK|MB_ICONERROR);}
        }}
        return 0;
    }
    case WM_CLOSE:
        if(modalPreviewActive_) return 0;
        cancelZoom(); zoomTool_=false;
        cancelCropDrag();
        cancelPaint();
        refresh();
        if(!closeAll())return 0;
        if(settingsWritable_ && !settingsPath_.empty()) {
            try{writeSettings(sessionSettings());}
            catch(const std::exception& ex){MessageBoxW(hwnd,(message(ex)+L"\n画像の保存とは別に、設定の保存だけが失敗しました。").c_str(),L"設定の保存",MB_OK|MB_ICONWARNING);}
        }
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    case WM_NCDESTROY:
        if(uiFont_){DeleteObject(uiFont_);uiFont_=nullptr;}
        if(largeIcon_){DestroyIcon(largeIcon_);largeIcon_=nullptr;}
        if(smallIcon_){DestroyIcon(smallIcon_);smallIcon_=nullptr;}
        break;
    }
    return DefWindowProcW(hwnd,m,w,l);
}

LRESULT MainFrame::handleCanvas(HWND hwnd, UINT m, WPARAM w, LPARAM l) {
    if(m==WM_MOUSEMOVE) {
        inspectedClient_=POINT{GET_X_LPARAM(l),GET_Y_LPARAM(l)};
        if(!trackingInspector_) {TRACKMOUSEEVENT track{sizeof(track),TME_LEAVE,hwnd,0}; trackingInspector_=TrackMouseEvent(&track)!=FALSE;}
        syncPixelInfo();
    } else if(m==WM_MOUSELEAVE) {trackingInspector_=false; inspectedClient_.reset(); syncPixelInfo();}
    if(m==WM_SETCURSOR&&noTool_&&LOWORD(l)==HTCLIENT){SetCursor(LoadCursorW(nullptr,IDC_ARROW));return TRUE;}
    if(m==WM_SETCURSOR && (eyedropper_ || paintTool_!=PaintTool::None || rotatedCropMode_) && document_ && LOWORD(l)==HTCLIENT) {
        SetCursor(LoadCursorW(nullptr,IDC_CROSS)); return TRUE;
    }
    if (m == WM_ERASEBKGND) return 1;
    if (m == WM_PAINT) {
        PAINTSTRUCT ps{};
        auto dc = BeginPaint(hwnd,&ps);
        RECT r{};
        GetClientRect(hwnd,&r);
        try {
            if (document_ && compositeSource_) canvas_.drawComposite(hwnd,io_,document_->image(),*compositeSource_,compositeOptions_,view_,displayChannel_);
            else if (document_) {
                bool custom=!customPreview_[0].empty();
                std::array<std::span<const std::uint16_t>,3> curves;
                for (int c=0;c<3;++c) curves[c]=custom ? customPreview_[c] : previewCurve_;
                std::vector<CropPoint> outline;
                if(rotatedCropMode_) {
                    auto geometry=rotatedCrop_;
                    if(!geometry && cropPoints_.size()==2) geometry=cropFromThreePoints({cropPoints_[0],cropPoints_[1],cropHover_},document_->image().buffer.width,document_->image().buffer.height);
                    if(geometry) { auto corners=geometry->corners(); outline.assign(corners.begin(),corners.end()); }
                    else { outline=cropPoints_; if(!outline.empty()) outline.push_back(cropHover_); }
                }
                canvas_.draw(hwnd,io_,document_->image(),view_,rotatedCropMode_?Rect{}:selection_,previewRegion_,curves,
                             custom ? 0 : previewHue_,custom ? 0 : previewSaturation_,rotatedCropMode_?SelectionMask{}:selectionMask(),polygonDraft_,polygonHover_,
                             !rotatedCropMode_ && selectionCorners_ && polygonDraft_.empty(),
                             selectionPanel_ && panelPolygon_ && panelSupported_ ? panelVertexIndex_ : -1,paintStroke_?&*paintStroke_:nullptr,outline,rotatedCropMode_?std::span<const CropPoint>(cropPoints_):std::span<const CropPoint>{},cropPointIndex_,filterPreview_,displayChannel_,filterPreviewRegion_);
            }
            else {
                const auto text=L"ここに画像をドロップ（PNG / JPEG / GIF / BMP / TIFF / WebP / AVIF など）";
                if(!canvas_.drawMessage(hwnd,text)) drawTextPanel(dc,r,text);
            }
        } catch (const std::exception& ex) {
            if(cropDragging_) { cancelCropDrag(); refresh(); }
            if(paintStroke_) { cancelPaint(); refresh(); }
            auto text = message(ex);
            drawTextPanel(dc,r,text.c_str());
            SetWindowTextW(status_,text.c_str());
        }
        EndPaint(hwnd,&ps);
        return 0;
    }
    if (m == WM_SIZE) {
        if(zoomDragging_) {cancelZoom(); refresh();}
        if(cropDragging_) { cancelCropDrag(); refresh(); }
        if(paintStroke_) { cancelPaint(); refresh(); }
        canvas_.resize();
        if (fitView_ && canvasWindow_) fit();
        syncPixelInfo();
        InvalidateRect(hwnd,nullptr,FALSE);
        return 0;
    }
    if (!document_) return DefWindowProcW(hwnd,m,w,l);
    const auto& b = document_->image().buffer;
    POINT p{GET_X_LPARAM(l),GET_Y_LPARAM(l)};
    if(noTool_&&(m==WM_LBUTTONDOWN||m==WM_LBUTTONDBLCLK||m==WM_RBUTTONDOWN||m==WM_RBUTTONDBLCLK)){SetFocus(hwnd);return 0;}
    if(zoomTool_) {
        if(zoomDragging_ && (m==WM_MOUSEWHEEL || m==WM_MBUTTONDOWN)) return 0;
        auto zoom=[&](float scale,POINT anchor,const View& base) {
            view_.scale=std::clamp(scale,.06f,16.f);
            view_.x=anchor.x-(anchor.x-base.x)*view_.scale/base.scale;
            view_.y=anchor.y-(anchor.y-base.y)*view_.scale/base.scale;
            fitView_=false; refresh();
        };
        if(m==WM_LBUTTONDOWN || m==WM_LBUTTONDBLCLK) {SetFocus(hwnd); zoomStart_=p; zoomOriginal_=view_; zoomFitOriginal_=fitView_; zoomMoved_=false; zoomDragging_=true; SetCapture(hwnd); return 0;}
        if(m==WM_MOUSEMOVE && zoomDragging_) {
            if(std::abs(p.y-zoomStart_.y)>3 || std::abs(p.x-zoomStart_.x)>3) zoomMoved_=true;
            if(zoomMoved_) zoom(zoomOriginal_.scale*std::pow(2.f,(zoomStart_.y-p.y)/100.f),zoomStart_,zoomOriginal_);
            return 0;
        }
        if(m==WM_LBUTTONUP && zoomDragging_) {
            zoomMoved_=zoomMoved_ || std::abs(p.y-zoomStart_.y)>3 || std::abs(p.x-zoomStart_.x)>3;
            zoomDragging_=false;
            if(zoomMoved_) zoom(zoomOriginal_.scale*std::pow(2.f,(zoomStart_.y-p.y)/100.f),zoomStart_,zoomOriginal_);
            else zoom(zoomOriginal_.scale*1.25f,zoomStart_,zoomOriginal_);
            ReleaseCapture(); return 0;
        }
        if(m==WM_RBUTTONDOWN || m==WM_RBUTTONDBLCLK) {cancelZoom(); zoom(view_.scale/1.25f,p,View{view_}); return 0;}
        if(m==WM_CAPTURECHANGED && zoomDragging_) {cancelZoom(); refresh(); return 0;}
    }

    if(m==WM_TIMER && w==SprayTimer) {
        if(paintStroke_ && paintTool_==PaintTool::Spray && lastPaintPoint_) {
            paintStroke_->spray(*lastPaintPoint_); InvalidateRect(hwnd,nullptr,FALSE);
        }
        return 0;
    }
    if(rotatedCropMode_) {
        if(m==WM_LBUTTONDBLCLK || m==WM_RBUTTONDBLCLK) return 0;
        if(cropDragging_ && (m==WM_MOUSEWHEEL || m==WM_MBUTTONDOWN)) return 0;
        if(m==WM_LBUTTONDOWN) {
            SetFocus(hwnd);
            const double fx=(p.x-view_.x)/view_.scale,fy=(p.y-view_.y)/view_.scale;
            if(fx<0 || fy<0 || fx>b.width || fy>b.height) return 0;
            const auto p0=view_.imagePoint(p,b); const CropPoint q{double(p0.x),double(p0.y)};
            if(cropPoints_.size()<3) {
                auto points=cropPoints_; points.push_back(q); cropPointIndex_=int(points.size())-1;
                if(setCropPoints(std::move(points))) refresh();
                else SetWindowTextW(status_,L"画像内に収まる、幅と高さが1px以上の3点を指定してください。");
                return 0;
            }
            int picked=-1; double best=7.*GetDpiForWindow(hwnd)/96;
            for(size_t i=0;i<cropPoints_.size();++i) {
                const double distance=std::hypot(p.x-(view_.x+cropPoints_[i].x*view_.scale),p.y-(view_.y+cropPoints_[i].y*view_.scale));
                if(distance<best) { best=distance; picked=int(i); }
            }
            if(w&MK_CONTROL) {
                if(!rotatedCrop_ || std::hypot(fx-rotatedCrop_->origin.x,fy-rotatedCrop_->origin.y)<1) { SetWindowTextW(status_,L"P1から離れた位置でCtrl+ドラッグすると回転できます。"); return 0; }
                cropRotating_=true; cropDragAngle_=std::atan2(fy-rotatedCrop_->origin.y,fx-rotatedCrop_->origin.x);
            } else if(picked>=0) { cropRotating_=false; cropDragPoint_=picked; cropPointIndex_=picked; }
            else { SetWindowTextW(status_,L"点をドラッグして移動、Ctrl+ドラッグでP1を中心に回転できます。"); return 0; }
            cropDragBase_=rotatedCrop_; cropDragPoints_=cropPoints_; cropDragging_=true; SetCapture(hwnd); ++cropRevision_; refresh(); return 0;
        }
        if((m==WM_MOUSEMOVE || m==WM_LBUTTONUP) && cropDragging_) {
            bool valid{};
            if(cropRotating_ && cropDragBase_) {
                const double fx=(p.x-view_.x)/view_.scale,fy=(p.y-view_.y)/view_.scale;
                auto candidate=*cropDragBase_;
                candidate.angle=std::remainder(candidate.angle+(std::atan2(fy-candidate.origin.y,fx-candidate.origin.x)-cropDragAngle_)*180/std::numbers::pi,360.);
                valid=setCropGeometry(candidate);
            } else if(cropDragPoint_>=0) {
                auto points=cropPoints_; auto point=view_.imagePoint(p,b); points[cropDragPoint_]={double(point.x),double(point.y)};
                valid=setCropPoints(std::move(points));
            }
            if(m==WM_LBUTTONUP) { cropDragging_=cropRotating_=false; cropDragBase_.reset(); cropDragPoints_.clear(); cropDragPoint_=-1; ++cropRevision_; ReleaseCapture(); }
            if(valid || m==WM_LBUTTONUP) refresh(); else SetWindowTextW(status_,L"切り抜き枠が画像内に収まる位置・角度にしてください。");
            return 0;
        }
        if(m==WM_MOUSEMOVE && !cropDragging_ && !cropPoints_.empty() && cropPoints_.size()<3 && !panning_) {
            auto point=view_.imagePoint(p,b); cropHover_={double(point.x),double(point.y)}; InvalidateRect(hwnd,nullptr,FALSE); return 0;
        }
    }
    if(paintStroke_) {
        const UINT releaseMessage=paintRight_?WM_RBUTTONUP:WM_LBUTTONUP;
        const bool up=m==releaseMessage;
        if((m==WM_MOUSEMOVE && (w&(paintRight_?MK_RBUTTON:MK_LBUTTON))) || up) {
            updatePaint(p);
            if(up) {
                const bool changed=document_->paint(*paintStroke_);
                cancelPaint(); if(changed) canvas_.clearImage(); refresh();
            }
            return 0;
        }
        if(m==WM_MOUSEWHEEL || m==WM_LBUTTONDOWN || m==WM_RBUTTONDOWN || m==WM_MBUTTONDOWN) return 0;
    }
    if(paintTool_!=PaintTool::None && (m==WM_LBUTTONDOWN || m==WM_RBUTTONDOWN)) {
        SetFocus(hwnd);
        const double x=(p.x-view_.x)/view_.scale,y=(p.y-view_.y)/view_.scale;
        if(x<0 || y<0 || x>=b.width || y>=b.height) return 0;
        const SelectionPoint q{int(std::floor(x)),int(std::floor(y))};
        const auto color=m==WM_RBUTTONDOWN?paintColors_.background:paintColors_.foreground;
        if(paintTool_==PaintTool::Fill) {
            auto previous=SetCursor(LoadCursorW(nullptr,IDC_WAIT));
            struct Guard { HCURSOR cursor; ~Guard(){SetCursor(cursor);} } guard{previous};
            if(document_->fill(q.x,q.y,color,brush_.opacity,fillTolerance_,selectionMask())) canvas_.clearImage();
            refresh(); return 0;
        }
        paintRight_=m==WM_RBUTTONDOWN; paintAnchor_=q; lastPaintPoint_=q;
        paintStroke_.emplace(b.width,b.height,color,brush_,selectionMask(),document_->historyLimit()/b.pixelBytes(),paintTool_==PaintTool::Restore?undoPaintSource_:nullptr);
        if(paintTool_==PaintTool::Spray) {
            paintStroke_->setRandomSeed(std::uint32_t(GetTickCount64())^GetCurrentProcessId()); paintStroke_->spray(q);
            if(!SetTimer(hwnd,SprayTimer,50,nullptr)) throw std::runtime_error("スプレーのタイマーを開始できません。");
        } else paintStroke_->segment(q,q);
        SetCapture(hwnd); refresh(); return 0;
    }
    if(paintTool_!=PaintTool::None && (m==WM_LBUTTONDBLCLK || m==WM_RBUTTONDBLCLK)) return 0;
    if(eyedropper_ && (m==WM_LBUTTONDOWN || m==WM_RBUTTONDOWN)) {
        SetFocus(hwnd);
        const double x=(p.x-view_.x)/view_.scale,y=(p.y-view_.y)/view_.scale;
        if(x<0 || y<0 || x>=b.width || y>=b.height) return 0;
        if(auto color=sampleOriginalColor(document_->image(),int(std::floor(x)),int(std::floor(y)))) {
            (m==WM_LBUTTONDOWN?paintColors_.foreground:paintColors_.background)=*color;
            refresh();
        }
        return 0;
    }
    switch (m) {
    case WM_LBUTTONDBLCLK: {
        if (similarSelection_ || eyedropper_) return 0;
        if (polygonMode_ && !polygonDraft_.empty()) { finishPolygon(); return 0; }
        const double x=(p.x-view_.x)/view_.scale, y=(p.y-view_.y)/view_.scale;
        if (selection_.width()>0 && selection_.height()>0 &&
            x>=selection_.left && x<selection_.right && y>=selection_.top && y<selection_.bottom &&
            selectionMask().contains(int(std::floor(x)),int(std::floor(y)))) {
            if (GetCapture()==hwnd) ReleaseCapture();
            command(Crop);
            return 0;
        }
        return SendMessageW(hwnd,WM_LBUTTONDOWN,w,l);
    }
    case WM_LBUTTONDOWN:
        SetFocus(hwnd);
        if (similarSelection_) {
            const double fx=(p.x-view_.x)/view_.scale,fy=(p.y-view_.y)/view_.scale;
            if (fx<0 || fy<0 || fx>=b.width || fy>=b.height) return 0;
            auto cursor=SetCursor(LoadCursorW(nullptr,IDC_WAIT));
            struct CursorGuard { HCURSOR previous; ~CursorGuard(){SetCursor(previous);} } guard{cursor};
            auto base=selectionMask();
            auto candidate=similarColorSelection(document_->image(),int(fx),int(fy),similarTolerance_,similarContiguous_);
            applySelection(std::move(candidate),base,selectionOperation(w));
            refresh(); return 0;
        }
        if (polygonMode_) {
            auto point=view_.imagePoint(p,b);
            if (polygonDraft_.empty() && selectionOperation(w)==SelectionOperation::Replace && selection_.width()>0 && selection_.height()>0 &&
                selectionMask().contains(int(std::floor((p.x-view_.x)/view_.scale)),int(std::floor((p.y-view_.y)/view_.scale)))) return 0;
            if (polygonDraft_.empty()) {
                selectionBase_=selectionMask(); gestureOperation_=selectionOperation(w); selectionGesture_=true;
                setSelection({});
            }
            if (polygonDraft_.empty() || polygonDraft_.back().x!=point.x || polygonDraft_.back().y!=point.y) {
                if (polygonDraft_.size()>=256) { SetWindowTextW(status_,L"多角形は最大256点です。Enterで確定するかEscで中止してください。"); return 0; }
                polygonDraft_.push_back({int(point.x),int(point.y)});
            }
            polygonHover_={int(point.x),int(point.y)};
            refresh();
            return 0;
        }
        anchor_ = view_.imagePoint(p,b);
        selectionBase_=selectionMask(); gestureOperation_=selectionOperation(w); selectionGesture_=true;
        selectionPress_=p;
        pendingSelection_=gestureOperation_==SelectionOperation::Replace && selection_.width()>0 && selection_.height()>0 &&
            (p.x-view_.x)/view_.scale>=selection_.left && (p.x-view_.x)/view_.scale<selection_.right &&
            (p.y-view_.y)/view_.scale>=selection_.top && (p.y-view_.y)/view_.scale<selection_.bottom &&
            selectionMask().contains(int(std::floor((p.x-view_.x)/view_.scale)),int(std::floor((p.y-view_.y)/view_.scale)));
        if (!pendingSelection_) { setSelection({}); currentEllipse_=ellipseSelection_; }
        selecting_ = true;
        SetCapture(hwnd);
        refresh();
        return 0;
    case WM_MBUTTONDOWN:
        panPoint_=p; panning_=true; SetCapture(hwnd); return 0;
    case WM_MOUSEMOVE: case WM_LBUTTONUP:
        if (!polygonDraft_.empty() && m==WM_MOUSEMOVE && !panning_) {
            auto point=view_.imagePoint(p,b); polygonHover_={int(point.x),int(point.y)};
            InvalidateRect(hwnd,nullptr,FALSE);
            return 0;
        }
        if (selecting_) {
            if (pendingSelection_) {
                if (std::abs(p.x-selectionPress_.x)<GetSystemMetrics(SM_CXDRAG) &&
                    std::abs(p.y-selectionPress_.y)<GetSystemMetrics(SM_CYDRAG)) {
                    if (m==WM_LBUTTONUP) ReleaseCapture();
                    return 0;
                }
                pendingSelection_=false;
                selectionPolygon_.clear(); selectionRaster_.reset(); currentEllipse_=ellipseSelection_;
            }
            auto q = view_.imagePoint(p,b);
            selection_ = {std::min(anchor_.x,q.x),std::min(anchor_.y,q.y),std::max(anchor_.x,q.x),std::max(anchor_.y,q.y)};
            if (m == WM_LBUTTONUP) {
                try { applySelection(selectionMask(),selectionBase_,gestureOperation_); }
                catch (...) { cancelSelectionGesture(); selecting_=false; ReleaseCapture(); refresh(); throw; }
                selecting_=false; ReleaseCapture();
            }
            refresh();
        } else if (panning_ && m == WM_MOUSEMOVE) {
            view_.x += p.x-panPoint_.x; view_.y += p.y-panPoint_.y; panPoint_=p; fitView_=false;
            syncPixelInfo();
            InvalidateRect(hwnd,nullptr,FALSE);
        }
        return 0;
    case WM_MBUTTONUP: if (panning_) ReleaseCapture(); return 0;
    case WM_CAPTURECHANGED:
        if(cropDragging_) { cancelCropDrag(); refresh(); }
        if(paintStroke_) { cancelPaint(); refresh(); }
        if (selecting_ && selectionGesture_) { cancelSelectionGesture(); refresh(); }
        pendingSelection_ = selecting_ = panning_ = false; return 0;
    case WM_MOUSEWHEEL: {
        ScreenToClient(hwnd,&p);
        float old = view_.scale;
        view_.scale = std::clamp(old*std::pow(1.25f,GET_WHEEL_DELTA_WPARAM(w)/float(WHEEL_DELTA)),0.001f,32.f);
        view_.x = p.x - (p.x - view_.x)*view_.scale/old;
        view_.y = p.y - (p.y - view_.y)*view_.scale/old;
        fitView_=false;
        refresh();
        return 0;
    }
    }
    return DefWindowProcW(hwnd,m,w,l);
}
}
