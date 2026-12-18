#include "VideoDialog.h"
#include "UiFont.h"
#include "core/BackgroundJob.h"
#include "io/AnimatedGifExport.h"
#include "io/VideoReader.h"
#include "io/WicImageIO.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <commctrl.h>
#include <commdlg.h>
#include <condition_variable>
#include <format>
#include <mutex>
#include <utility>

namespace aldibas {
namespace {
enum Control { Play=101, Step=102, Position=103, Clock=104, SetStart=105, SetEnd=106, Range=107,
    Width=108, Fps=109, Colors=110, Dither=111, Loop=112, Export=113, Status=114, ExportFormat=115 };
constexpr int SliderMax=10000;
constexpr UINT_PTR Tick=1;
enum class Work { Idle, Seek, Play, Export };

struct Apartment {
    Apartment() { check(CoInitializeEx(nullptr,COINIT_MULTITHREADED),"動画の作業スレッドを初期化できません。"); }
    ~Apartment() { CoUninitialize(); }
};
struct Packet {
    std::shared_ptr<VideoFrame> frame;
    int64_t length{};
};
struct State {
    HWND canvas;
    const std::filesystem::path& path;
    const std::function<void(const PngImage*)>& preview;
    const std::function<void(const std::filesystem::path&)>& exported;
    std::shared_ptr<VideoFrame> visible;
    int64_t length{}, start{}, end{};
    std::mutex mutex;
    uint64_t generation{};
    Packet pending;
    std::atomic<int> progress{}, total{};
    std::stop_source exportStop;
    std::filesystem::path lastExportPath;
    std::optional<PngImage> result;
    Work work{Work::Idle};
    BackgroundJob<bool> job;

    void publish(uint64_t serial,VideoFrame frame,int64_t duration) {
        std::lock_guard lock(mutex);
        if(generation==serial) pending={std::make_shared<VideoFrame>(std::move(frame)),duration};
    }
    Packet pull() {
        std::lock_guard lock(mutex);
        return std::exchange(pending,{});
    }
    uint64_t cancel() {
        job.cancel();
        std::lock_guard lock(mutex);
        pending={};
        return ++generation;
    }
};

std::wstring timeLabel(int64_t ticks) {
    const auto ms=std::max<int64_t>(0,ticks/10000);
    return std::format(L"{:02}:{:02}:{:02}.{:03}",ms/3600000,(ms/60000)%60,(ms/1000)%60,ms%1000);
}
void showRange(HWND dlg,const State& s) {
    SetDlgItemTextW(dlg,Range,std::format(L"{} ～ {}",timeLabel(s.start),timeLabel(s.end)).c_str());
}
void controls(HWND dlg,const State& s) {
    const bool ready=bool(s.visible)&&s.work==Work::Idle;
    const bool configurable=bool(s.visible)&&s.work!=Work::Export;
    EnableWindow(GetDlgItem(dlg,Play),s.work==Work::Play || ready);
    for(int id:std::array<int,5>{Step,IDOK,SetStart,SetEnd,Export}) EnableWindow(GetDlgItem(dlg,id),ready);
    for(int id:{Position,Width,Fps,Loop,ExportFormat}) EnableWindow(GetDlgItem(dlg,id),configurable);
    const bool gif=SendDlgItemMessageW(dlg,ExportFormat,CB_GETCURSEL,0,0)==0;
    for(int id:{Colors,Dither}) EnableWindow(GetDlgItem(dlg,id),configurable && gif);
    SetDlgItemTextW(dlg,Play,s.work==Work::Play?L"一時停止":L"再生");
    SetDlgItemTextW(dlg,IDCANCEL,s.work==Work::Export?L"書き出し中止":L"閉じる");
}
std::filesystem::path choose(HWND owner,bool save,bool apng=false) {
    std::array<wchar_t,32768> name{};
    OPENFILENAMEW options{sizeof(options)};
    options.hwndOwner=owner;
    options.lpstrFile=name.data();
    options.nMaxFile=DWORD(name.size());
    options.lpstrFilter=apng?L"アニメーションPNG (*.png)\0*.png\0":save?L"アニメーションGIF (*.gif)\0*.gif\0":
        L"動画・アニメーションGIF (*.mp4;*.gif)\0*.mp4;*.gif\0";
    options.nFilterIndex=1;
    options.lpstrTitle=apng?L"アニメーションPNGの保存先":save?L"アニメーションGIFの保存先":L"動画ファイルを開く";
    options.lpstrDefExt=apng?L"png":save?L"gif":nullptr;
    options.Flags=OFN_EXPLORER|OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST|(save?OFN_OVERWRITEPROMPT:OFN_FILEMUSTEXIST);
    if(save?GetSaveFileNameW(&options):GetOpenFileNameW(&options)) return name.data();
    if(CommDlgExtendedError()) throw std::runtime_error("動画のファイル選択ダイアログを開けません。");
    return {};
}
int readNumber(HWND dlg,int id,int low,int high,const char* message) {
    BOOL valid{};
    const UINT value=GetDlgItemInt(dlg,id,&valid,FALSE);
    if(!valid || value<UINT(low) || value>UINT(high)) throw std::invalid_argument(message);
    return int(value);
}
void readAt(HWND dlg,State& s,int64_t time,bool step=false) {
    const auto serial=s.cancel();
    s.work=Work::Seek;
    controls(dlg,s);
    SetDlgItemTextW(dlg,Status,L"コマを読み込んでいます…");
    s.job.request([&s,serial,time,step](std::stop_token stop) {
        Apartment apartment;
        auto reader=openVideo(s.path);
        auto frame=readVideoAt(*reader,time,stop);
        if(step) {
            while(frame && frame->time<=time) frame=reader->next(stop);
        }
        if(frame) s.publish(serial,std::move(*frame),reader->duration());
        else if(!step) throw std::runtime_error("表示できるコマがありません。");
        return true;
    });
}
void play(HWND dlg,State& s) {
    const auto serial=s.cancel();
    const auto current=s.visible->time;
    const auto frameLength=std::max<int64_t>(1,s.visible->duration);
    const auto start=current+frameLength>=s.length?0:current;
    s.work=Work::Play;
    controls(dlg,s);
    SetDlgItemTextW(dlg,Status,L"再生中");
    s.job.request([&s,serial,start](std::stop_token stop) {
        Apartment apartment;
        auto reader=openVideo(s.path);
        auto frame=readVideoAt(*reader,start,stop);
        if(!frame) return true;
        auto first=frame->time;
        auto clock=std::chrono::steady_clock::now();
        auto remaining=reader->repeats();
        std::mutex waitMutex;
        std::condition_variable_any wait;
        while(frame) {
            const auto due=clock+std::chrono::duration<int64_t,std::ratio<1,VideoSecond>>(std::max<int64_t>(0,frame->time-first));
            std::unique_lock lock(waitMutex);
            wait.wait_until(lock,stop,due,[]{return false;});
            checkCancellation(stop);
            s.publish(serial,std::move(*frame),reader->duration());
            frame=reader->next(stop);
            if(!frame && (!remaining || *remaining>0)) {
                if(remaining) --*remaining;
                clock+=std::chrono::duration<int64_t,std::ratio<1,VideoSecond>>(reader->duration()-first);
                reader->seek(0);
                frame=reader->next(stop);
                if(frame) first=frame->time;
            }
        }
        return true;
    });
}
void exportAnimation(HWND dlg,State& s) {
    if(s.end<=s.start) throw std::invalid_argument("終了位置を開始位置より後に設定してください。");
    const bool apng=SendDlgItemMessageW(dlg,ExportFormat,CB_GETCURSEL,0,0)==1;
    const AnimatedGifOptions options{s.start,s.end,
        readNumber(dlg,Width,1,4096,"幅は1～4096 pxで指定してください。"),
        readNumber(dlg,Fps,1,30,"フレームレートは1～30 fpsで指定してください。"),
        apng?0:readNumber(dlg,Colors,2,256,"色数は2～256で指定してください。"),
        apng?0:readNumber(dlg,Dither,0,100,"ディザリングは0～100%で指定してください。"),
        IsDlgButtonChecked(dlg,Loop)==BST_CHECKED};
    auto path=choose(dlg,true,apng);
    if(path.empty()) return;
    s.cancel();
    s.progress=0;
    s.total=0;
    s.exportStop=std::stop_source{};
    s.lastExportPath=path;
    s.work=Work::Export;
    controls(dlg,s);
    SetDlgItemTextW(dlg,Status,L"書き出しています…");
    s.job.request([&s,options,apng,path=std::move(path),stop=s.exportStop.get_token()](std::stop_token) {
        Apartment apartment;
        const auto progress=[&](int done,int total) {
            s.total=total;
            s.progress=done;
        };
        if(apng)
            exportAnimatedPng(s.path,path,{options.start,options.end,options.width,options.fps,options.loop},progress,stop);
        else exportAnimatedGif(s.path,path,options,progress,stop);
        return true;
    });
}
void showError(HWND dlg,const std::exception& error) noexcept {
    wchar_t buffer[512];
    SetDlgItemTextW(dlg,Status,formatExceptionText(error,buffer,L"動画処理用のメモリを確保できません。"));
}
LRESULT CALLBACK ignoreEnterProc(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR id,DWORD_PTR) noexcept {
    if(msg==WM_NCDESTROY) { RemoveWindowSubclass(hwnd,ignoreEnterProc,id); return DefSubclassProc(hwnd,msg,w,l); }
    if(msg==WM_GETDLGCODE && l && reinterpret_cast<MSG*>(l)->message==WM_KEYDOWN && reinterpret_cast<MSG*>(l)->wParam==VK_RETURN) return DLGC_WANTALLKEYS;
    if((msg==WM_KEYDOWN || msg==WM_CHAR) && w==VK_RETURN) return 0;
    return DefSubclassProc(hwnd,msg,w,l);
}

INT_PTR CALLBACK procedure(HWND dlg,UINT message,WPARAM w,LPARAM l) {
    auto* s=reinterpret_cast<State*>(GetWindowLongPtrW(dlg,DWLP_USER));
    if(message==WM_INITDIALOG) {
        s=reinterpret_cast<State*>(l);
        SetWindowLongPtrW(dlg,DWLP_USER,l);
    }
    if(!s) return FALSE;
    try {
        if(message==WM_INITDIALOG) {
            SetWindowTextW(dlg,(L"動画から画像を取り込む — "+s->path.filename().wstring()).c_str());
            placeImageDialog(dlg,s->canvas);
            SendDlgItemMessageW(dlg,Position,TBM_SETRANGE,TRUE,MAKELPARAM(0,SliderMax));
            SetDlgItemInt(dlg,Fps,12,FALSE);
            SetDlgItemInt(dlg,Colors,128,FALSE);
            SetDlgItemInt(dlg,Dither,60,FALSE);
            SendDlgItemMessageW(dlg,ExportFormat,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(L"アニメーションGIF"));
            SendDlgItemMessageW(dlg,ExportFormat,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(L"アニメーションPNG"));
            SendDlgItemMessageW(dlg,ExportFormat,CB_SETCURSEL,0,0);
            for(const int id:{Width,Fps,Colors,Dither}) SetWindowSubclass(GetDlgItem(dlg,id),ignoreEnterProc,1,0);
            CheckDlgButton(dlg,Loop,BST_CHECKED);
            if(!SetTimer(dlg,Tick,15,nullptr)) throw std::runtime_error("動画の画面更新を開始できません。");
            readAt(dlg,*s,0);
            return TRUE;
        }
        if(message==WM_TIMER && w==Tick) {
            const auto completed=s->job.poll();
            if(auto packet=s->pull();packet.frame) {
                if(!s->length) {
                    s->length=s->end=packet.length;
                    SetDlgItemInt(dlg,Width,std::min(640,packet.frame->image.buffer.width),FALSE);
                    showRange(dlg,*s);
                }
                s->visible=std::move(packet.frame);
                s->preview(&s->visible->image);
                SetDlgItemTextW(dlg,Clock,std::format(L"{} / {}",timeLabel(s->visible->time),timeLabel(s->length)).c_str());
                const auto sliderPos=s->length>0 ? LPARAM(std::clamp(double(s->visible->time)/double(s->length)*SliderMax,0.0,double(SliderMax))) : 0;
                SendDlgItemMessageW(dlg,Position,TBM_SETPOS,TRUE,sliderPos);
                controls(dlg,*s);
            }
            if(completed) {
                if(s->work==Work::Export && s->exported && !s->lastExportPath.empty()) s->exported(s->lastExportPath);
                SetDlgItemTextW(dlg,Status,s->work==Work::Export?L"書き出しました。":L"一時停止");
                s->work=Work::Idle;
                controls(dlg,*s);
            } else if(s->work==Work::Export && s->total>0 && !s->exportStop.stop_requested()) {
                SetDlgItemTextW(dlg,Status,std::format(L"書き出しています… {}%",100*s->progress.load()/s->total.load()).c_str());
            }
            return TRUE;
        }
        if(message==WM_HSCROLL && HWND(l)==GetDlgItem(dlg,Position) && LOWORD(w)!=TB_THUMBTRACK &&
            s->length>0 && s->work!=Work::Export) {
            const auto position=SendDlgItemMessageW(dlg,Position,TBM_GETPOS,0,0);
            const auto time=int64_t(double(s->length-1)*position/SliderMax);
            readAt(dlg,*s,time);
            return TRUE;
        }
        if(message==WM_CLOSE || (message==WM_COMMAND && LOWORD(w)==IDCANCEL)) {
            if(s->work==Work::Export) {
                s->exportStop.request_stop();
                SetDlgItemTextW(dlg,Status,L"書き出しを中止しています…");
            } else EndDialog(dlg,IDCANCEL);
            return TRUE;
        }
        if(message==WM_COMMAND && LOWORD(w)==Play && s->work==Work::Play) {
            s->cancel();
            s->work=Work::Idle;
            controls(dlg,*s);
            SetDlgItemTextW(dlg,Status,L"一時停止");
            return TRUE;
        }
        if(message==WM_COMMAND && LOWORD(w)==ExportFormat && HIWORD(w)==CBN_SELCHANGE) {
            controls(dlg,*s);
            return TRUE;
        }
        if(message==WM_COMMAND && s->visible && s->work==Work::Idle) {
            switch(LOWORD(w)) {
            case Play: play(dlg,*s); return TRUE;
            case Step: readAt(dlg,*s,s->visible->time,true); return TRUE;
            case SetStart: s->start=s->visible->time; showRange(dlg,*s); return TRUE;
            case SetEnd:
                s->end=std::min(s->length,s->visible->time+std::max<int64_t>(1,s->visible->duration));
                showRange(dlg,*s);
                return TRUE;
            case Export: exportAnimation(dlg,*s); return TRUE;
            case IDOK: s->result=s->visible->image; EndDialog(dlg,IDOK); return TRUE;
            }
        }
    } catch(const OperationCancelled&) {
        s->work=Work::Idle;
        controls(dlg,*s);
        SetDlgItemTextW(dlg,Status,L"書き出しを中止しました。");
    } catch(const std::exception& error) {
        s->cancel();
        s->work=Work::Idle;
        controls(dlg,*s);
        showError(dlg,error);
    }
    return FALSE;
}
}

std::filesystem::path chooseVideoFile(HWND owner) { return choose(owner,false); }
std::optional<PngImage> editVideo(HWND owner,HWND canvas,const std::filesystem::path& path,
    const std::function<void(const PngImage*)>& preview,
    const std::function<void(const std::filesystem::path&)>& exported) {
    State state{canvas,path,preview,exported};
    const auto result=appDialogBox(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(235),owner,procedure,reinterpret_cast<LPARAM>(&state));
    preview(nullptr);
    state.job.shutdown();
    if(result==-1) throw std::runtime_error("動画の操作画面を開けません。");
    return std::move(state.result);
}
}
