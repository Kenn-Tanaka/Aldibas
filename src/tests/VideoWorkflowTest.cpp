#include "io/AnimatedGifExport.h"
#include "io/VideoReader.h"
#include "io/WicImageIO.h"
#include "core/BackgroundJob.h"
#include "ui/MainFrame.h"
#include "ui/VideoDialog.h"
#include <windows.h>
#include <objbase.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <array>
#include <cstdio>
#include <cstring>
#include <fstream>

using namespace aldibas;
namespace aldibas {
struct TabTestAccess {
    static const ImageDocument* document(const MainFrame& frame) { return frame.document_; }
    static void seed(MainFrame& frame) {
        auto document=ImageDocument::create(8,8,8,false,1<<20);
        auto edited=document.image().buffer;
        edited.pixels[0]=19;
        document.commitAdjustment({0,0,8,8},std::move(edited));
        frame.addDocument(std::move(document));
        frame.setSelection({{1,1,5,5}});
    }
    static bool originalPreserved(MainFrame& frame) {
        const auto& document=frame.tabDocument(0);
        const auto& selection=frame.tabStore_.state(0).selection;
        return document.canUndo() && document.image().buffer.pixels[0]==19 &&
            selection.contains(1,1) && !selection.contains(0,0);
    }
    static size_t count(const MainFrame& frame) { return frame.tabStore_.size(); }
    static const std::filesystem::path& path(MainFrame& frame,size_t index) { return frame.tabDocument(index).path(); }
};
}
namespace {
void require(bool condition,const char* message) {
    if(!condition) throw std::runtime_error(message);
}
void makeMp4(const std::filesystem::path& path) {
    check(MFStartup(MF_VERSION),"Media Foundation fixture startup");
    struct MediaFoundation { ~MediaFoundation(){MFShutdown();} } platform;
    constexpr DWORD width=64,height=48,fps=10;
    ComPtr<IMFSinkWriter> writer;
    check(MFCreateSinkWriterFromURL(path.c_str(),nullptr,nullptr,&writer),"MP4 fixture sink");
    auto mediaType=[&](const GUID& subtype) {
        ComPtr<IMFMediaType> type;
        check(MFCreateMediaType(&type),"MP4 fixture media type");
        check(type->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Video),"MP4 fixture major type");
        check(type->SetGUID(MF_MT_SUBTYPE,subtype),"MP4 fixture subtype");
        check(type->SetUINT32(MF_MT_INTERLACE_MODE,MFVideoInterlace_Progressive),"MP4 fixture interlace");
        check(MFSetAttributeSize(type.Get(),MF_MT_FRAME_SIZE,width,height),"MP4 fixture dimensions");
        check(MFSetAttributeRatio(type.Get(),MF_MT_FRAME_RATE,fps,1),"MP4 fixture rate");
        check(MFSetAttributeRatio(type.Get(),MF_MT_PIXEL_ASPECT_RATIO,1,1),"MP4 fixture aspect");
        return type;
    };
    auto output=mediaType(MFVideoFormat_H264);
    check(output->SetUINT32(MF_MT_AVG_BITRATE,200000),"MP4 fixture bitrate");
    DWORD stream{};
    check(writer->AddStream(output.Get(),&stream),"MP4 fixture output");
    auto input=mediaType(MFVideoFormat_NV12);
    check(writer->SetInputMediaType(stream,input.Get(),nullptr),"MP4 fixture NV12 input");
    check(writer->BeginWriting(),"MP4 fixture begin");
    constexpr DWORD lumaBytes=width*height,bytes=lumaBytes*3/2;
    for(int frame=0;frame<8;++frame) {
        ComPtr<IMFMediaBuffer> buffer;
        check(MFCreateMemoryBuffer(bytes,&buffer),"MP4 fixture buffer");
        BYTE* data{};
        check(buffer->Lock(&data,nullptr,nullptr),"MP4 fixture lock");
        std::memset(data,32+frame*22,lumaBytes);
        std::memset(data+lumaBytes,128,bytes-lumaBytes);
        check(buffer->Unlock(),"MP4 fixture unlock");
        check(buffer->SetCurrentLength(bytes),"MP4 fixture buffer length");
        ComPtr<IMFSample> sample;
        check(MFCreateSample(&sample),"MP4 fixture sample");
        check(sample->AddBuffer(buffer.Get()),"MP4 fixture sample buffer");
        check(sample->SetSampleTime(frame*VideoSecond/fps),"MP4 fixture timestamp");
        check(sample->SetSampleDuration(VideoSecond/fps),"MP4 fixture duration");
        check(writer->WriteSample(stream,sample.Get()),"MP4 fixture write");
    }
    check(writer->Finalize(),"MP4 fixture finalize");
}
void makeGif(const std::filesystem::path& path) {
    // Transparent 2x1 canvas, then a red and a green one-pixel patch, with restore to previous.
    constexpr unsigned char gif[]{
        'G','I','F','8','9','a',2,0,1,0,0x81,0,0, 0,0,0,255,0,0,0,255,0,0,0,0,
        0x21,0xf9,4,0x0d,5,0,0,0, 0x2c,0,0,0,0,1,0,1,0,0, 2,2,0x4c,0x01,0,
        0x21,0xf9,4,0x05,10,0,0,0, 0x2c,1,0,0,0,1,0,1,0,0, 2,2,0x54,0x01,0, 0x3b
    };
    std::ofstream out(path,std::ios::binary);
    out.write(reinterpret_cast<const char*>(gif),sizeof(gif));
    require(bool(out),"GIF fixture could not be written");
}
struct DialogTest {
    HWND owner{};
    const PngImage* displayed{};
    bool stepped{},timedOut{};
    int ticks{};
};
DialogTest* dialogTest{};
void CALLBACK driveDialog(HWND,UINT,UINT_PTR,DWORD) {
    auto& test=*dialogTest;
    const auto dlg=GetLastActivePopup(test.owner);
    if(dlg==test.owner || !GetDlgItem(dlg,102)) return;
    if(++test.ticks>150) {
        test.timedOut=true;
        SendMessageW(dlg,WM_COMMAND,IDCANCEL,0);
        return;
    }
    if(!test.displayed || !IsWindowEnabled(GetDlgItem(dlg,IDOK))) return;
    if(!test.stepped) {
        test.stepped=true;
        SendMessageW(dlg,WM_COMMAND,102,0);
    } else SendMessageW(dlg,WM_COMMAND,IDOK,0);
}
void checkDialog(const std::filesystem::path& input,const PngImage& expected) {
    INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_BAR_CLASSES};
    require(InitCommonControlsEx(&controls)!=FALSE,"video controls could not be initialized");
    DialogTest test;
    test.owner=CreateWindowExW(0,L"STATIC",L"",WS_POPUP,50,50,400,300,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    require(test.owner!=nullptr,"video test window");
    dialogTest=&test;
    const auto timer=SetTimer(nullptr,0,20,driveDialog);
    require(timer!=0,"video test timer");
    const auto captured=editVideo(test.owner,test.owner,input,[&](const PngImage* image){test.displayed=image;});
    KillTimer(nullptr,timer);
    DestroyWindow(test.owner);
    dialogTest=nullptr;
    require(!test.timedOut && test.stepped && captured && captured->buffer.pixels==expected.buffer.pixels,
        "video dialog did not capture the displayed next frame");
}
struct MenuTest {
    HWND frame{},picker{},video{},apngPicker{};
    bool invoked{},opened{};
    int ticks{};
};
MenuTest* menuTest{};
BOOL CALLBACK findVideoWindows(HWND hwnd,LPARAM data) {
    auto& test=*reinterpret_cast<MenuTest*>(data);
    wchar_t name[80]{};
    GetClassNameW(hwnd,name,_countof(name));
    if(std::wstring_view(name)==L"Aldibas.Frame") test.frame=hwnd;
    else if(std::wstring_view(name)==L"#32770" && IsWindowVisible(hwnd)) {
        GetWindowTextW(hwnd,name,_countof(name));
        if(std::wstring_view(name)==L"動画ファイルを開く") test.picker=hwnd;
        if(std::wstring_view(name)==L"アニメーションPNGの保存先") test.apngPicker=hwnd;
        if(GetDlgItem(hwnd,102) && GetDlgItem(hwnd,115)) test.video=hwnd;
    }
    return TRUE;
}
void CALLBACK driveMenu(HWND,UINT,UINT_PTR timer,DWORD) {
    auto& test=*menuTest;
    test.picker=nullptr;
    EnumThreadWindows(GetCurrentThreadId(),findVideoWindows,reinterpret_cast<LPARAM>(&test));
    if(test.opened && !test.picker && IsWindowEnabled(test.frame)) {
        KillTimer(nullptr,timer);
        DestroyWindow(test.frame);
        return;
    }
    if(++test.ticks>150) {
        KillTimer(nullptr,timer);
        test.opened=false;
        if(test.picker) SendMessageW(test.picker,WM_COMMAND,IDCANCEL,0);
        if(test.frame) DestroyWindow(test.frame);
        else PostQuitMessage(1);
        return;
    }
    if(test.picker) {
        test.opened=true;
        PostMessageW(test.picker,WM_COMMAND,IDCANCEL,0);
        return;
    }
    if(!test.frame || test.invoked) return;
    const auto fileMenu=GetSubMenu(GetMenu(test.frame),0);
    for(int index=0;index<GetMenuItemCount(fileMenu);++index) {
        wchar_t label[80]{};
        GetMenuStringW(fileMenu,index,label,_countof(label),MF_BYPOSITION);
        if(std::wstring_view(label)!=L"動画から画像を取り込む…") continue;
        const auto id=GetMenuItemID(fileMenu,index);
        if(GetMenuState(fileMenu,index,MF_BYPOSITION)&MF_GRAYED) break;
        test.invoked=true;
        PostMessageW(test.frame,WM_COMMAND,id,0);
        return;
    }
}
void checkMenu() {
    MenuTest test;
    menuTest=&test;
    require(SetTimer(nullptr,0,25,driveMenu)!=0,"video menu test timer");
    MainFrame frame;
    const int exitCode=frame.run(GetModuleHandleW(nullptr),SW_HIDE,nullptr);
    menuTest=nullptr;
    require(exitCode==0 && test.invoked && test.opened,"File menu did not open the video file picker");
}
struct DropTest {
    std::vector<std::filesystem::path> inputs;
    MainFrame* app{};
    HWND frame{};
    bool sent{}, opened{}, exporting{}, openedSave{}, gifFieldsDisabled{}, captured{}, corruptRejected{};
    int ticks{};
};
DropTest* dropTest{};
void CALLBACK driveDrop(HWND,UINT,UINT_PTR timer,DWORD) {
    auto& test=*dropTest;
    MenuTest windows;
    EnumThreadWindows(GetCurrentThreadId(),findVideoWindows,reinterpret_cast<LPARAM>(&windows));
    if(windows.frame) test.frame=windows.frame;
    if(test.frame && test.sent) {
        const auto popup=windows.video?windows.video:GetLastActivePopup(test.frame);
        if(popup!=test.frame && GetDlgItem(popup,102)) {
            wchar_t title[512]{},status[256]{};
            GetWindowTextW(popup,title,_countof(title));
            GetDlgItemTextW(popup,114,status,_countof(status));
            if(std::wstring_view(title).ends_with(L"corrupt.mp4")) {
                if(*status && std::wstring_view(status)!=L"コマを読み込んでいます…" && !test.corruptRejected) {
                    test.corruptRejected=true;
                    PostMessageW(popup,WM_COMMAND,IDCANCEL,0);
                }
            } else {
                test.opened=true;
                const auto picker=windows.apngPicker;
                const bool canCapture=IsWindowEnabled(popup) && IsWindowEnabled(GetDlgItem(popup,IDOK));
                if(test.exporting && picker && !test.openedSave) {
                    test.openedSave=true;
                    PostMessageW(picker,WM_COMMAND,IDCANCEL,0);
                } else if(canCapture && !test.exporting) {
                    SetDlgItemTextW(popup,110,L"");
                    SendDlgItemMessageW(popup,115,CB_SETCURSEL,1,0);
                    SendMessageW(popup,WM_COMMAND,MAKEWPARAM(115,CBN_SELCHANGE),0);
                    test.gifFieldsDisabled=!IsWindowEnabled(GetDlgItem(popup,110));
                    test.exporting=true;
                    PostMessageW(popup,WM_COMMAND,113,0);
                } else if(!test.captured && test.openedSave && canCapture) {
                    test.captured=true;
                    PostMessageW(popup,WM_COMMAND,IDOK,0);
                }
            }
        } else if(test.opened && IsWindowEnabled(test.frame)) {
            KillTimer(nullptr,timer);
            DestroyWindow(test.frame);
            return;
        }
    }
    if(++test.ticks>150) {
        std::fprintf(stderr,"video drop timed out: sent=%d opened=%d exporting=%d picker=%d captured=%d\n",
            test.sent,test.opened,test.exporting,test.openedSave,test.captured);
        if(windows.video) {
            wchar_t status[256]{};
            GetDlgItemTextW(windows.video,114,status,_countof(status));
            char translated[768]{};
            WideCharToMultiByte(CP_UTF8,0,status,-1,translated,_countof(translated),nullptr,nullptr);
            std::fprintf(stderr,"video status: %s, picker still open: %d, video enabled: %d\n",translated,
                bool(windows.apngPicker),bool(IsWindowEnabled(windows.video)));
        }
        KillTimer(nullptr,timer);
        if(test.frame && test.opened) {
            if(windows.apngPicker) SendMessageW(windows.apngPicker,WM_COMMAND,IDCANCEL,0);
            if(windows.video) SendMessageW(windows.video,WM_COMMAND,IDCANCEL,0);
        }
        if(test.frame) DestroyWindow(test.frame);
        else PostQuitMessage(1);
        return;
    }
    if(!test.frame || test.sent) return;
    std::wstring paths;
    for(const auto& path:test.inputs) {
        paths+=path.wstring();
        paths.push_back(L'\0');
    }
    const auto memory=GlobalAlloc(GMEM_MOVEABLE|GMEM_ZEROINIT,sizeof(DROPFILES)+(paths.size()+1)*sizeof(wchar_t));
    if(!memory) return;
    auto* drop=static_cast<DROPFILES*>(GlobalLock(memory));
    drop->pFiles=sizeof(DROPFILES);
    drop->fWide=TRUE;
    std::memcpy(reinterpret_cast<char*>(drop)+sizeof(DROPFILES),paths.c_str(),(paths.size()+1)*sizeof(wchar_t));
    GlobalUnlock(memory);
    if(test.inputs.size()>1) TabTestAccess::seed(*test.app);
    test.sent=true;
    PostMessageW(test.frame,WM_DROPFILES,reinterpret_cast<WPARAM>(memory),0);
}
void checkDrop(const std::filesystem::path& input,bool mixed) {
    const auto expected=openVideo(input)->next({});
    require(bool(expected),"could not decode first MP4 frame");
    MainFrame frame;
    DropTest test{{input},&frame};
    const auto still=input.parent_path()/L"next.png";
    if(mixed) {
        WicImageIO{}.save(still,{ImageBuffer(4,4,8),false,{}});
        const auto corrupt=input.parent_path()/L"corrupt.mp4";
        std::ofstream(corrupt,std::ios::binary)<<"broken MP4";
        test.inputs={still,corrupt,input};
    }
    dropTest=&test;
    require(SetTimer(nullptr,0,25,driveDrop)!=0,"video drop test timer");
    const int exitCode=frame.run(GetModuleHandleW(nullptr),SW_HIDE,nullptr);
    dropTest=nullptr;
    const auto* document=TabTestAccess::document(frame);
    require(exitCode==0 && test.sent && test.opened && test.captured && document,
        "MP4 drop did not capture a frame");
    require(document->path().empty() && document->image().buffer.pixels==expected->image.buffer.pixels,
        "MP4 drop captured different pixels or retained the input as a save path");
    require(test.openedSave && test.gifFieldsDisabled,"MP4 drop APNG format did not open the save picker");
    if(mixed) {
        require(test.corruptRejected && TabTestAccess::count(frame)==3 &&
            TabTestAccess::path(frame,1)==still && TabTestAccess::originalPreserved(frame),
            "mixed drop did not continue in order or changed the original tab");
    }
}
void checkGif(const std::filesystem::path& folder) {
    const auto input=folder/L"input.gif",output=folder/L"output.gif";
    makeGif(input);
    auto reader=openVideo(input);
    require(reader->duration()==1500000,"GIF duration");
    const auto first=reader->next({}), second=reader->next({});
    require(first && second && first->duration==500000 && second->time==500000,"GIF frame times");
    require(first->image.buffer.pixels==std::vector<uint8_t>({0,0,255,255,0,0,0,0}),"GIF first partial frame");
    require(second->image.buffer.pixels==std::vector<uint8_t>({0,0,0,0,0,255,0,255}),"GIF restore to previous");
    checkDialog(input,second->image);
    const auto seek=readVideoAt(*reader,200000);
    require(seek && seek->time==0,"GIF backward seek");
    const AnimatedGifOptions options{0,1500000,2,20,4,0,true};
    exportAnimatedGif(input,output,options);
    auto converted=openVideo(output);
    require(converted->duration()==reader->duration(),"GIF output duration");
    require(!converted->repeats(),"GIF infinite loop metadata");
    const auto red=converted->next({}), green=converted->next({}), greenAgain=converted->next({});
    require(red && green && greenAgain && !converted->next({}),"GIF output frame count");
    require(red->image.buffer.pixels==first->image.buffer.pixels &&
        green->image.buffer.pixels==second->image.buffer.pixels &&
        greenAgain->image.buffer.pixels==second->image.buffer.pixels,"GIF output colors or transparency");
    converted.reset();
    std::ifstream stream(output,std::ios::binary);
    const std::string encoded{std::istreambuf_iterator<char>(stream),{}};
    require(encoded.find("NETSCAPE2.0")!=std::string::npos,"GIF loop block missing");
    stream.close();
    bool sameFile=false;
    try { exportAnimatedGif(input,input,options); } catch(const std::invalid_argument&) { sameFile=true; }
    require(sameFile,"GIF input could be overwritten");
    std::stop_source stop;
    bool cancelled=false;
    try {
        exportAnimatedGif(input,output,options,[&](int done,int total){if(done>total/2) stop.request_stop();},stop.get_token());
    } catch(const OperationCancelled&) { cancelled=true; }
    std::ifstream after(output,std::ios::binary);
    require(cancelled && std::string(std::istreambuf_iterator<char>(after),{})==encoded,"cancellation changed existing GIF");
}
void checkMp4(const std::filesystem::path& input,const std::filesystem::path& folder) {
    auto reader=openVideo(input);
    const auto first=reader->next({}), second=reader->next({});
    require(first && second && second->time>first->time,"MP4 ordered decoding");
    require(first->image.buffer.pixels!=second->image.buffer.pixels,"MP4 identical first frames");
    const auto seek=readVideoAt(*reader,reader->duration()/2);
    require(seek && seek->time>second->time,"MP4 seek");
    const auto output=folder/L"mp4-preview.gif";
    const int64_t length=std::min<int64_t>(reader->duration(),VideoSecond);
    exportAnimatedGif(input,output,{0,length,160,10,32,50,true});
    auto gif=openVideo(output);
    const auto frame=gif->next({});
    require(frame && frame->image.buffer.width==160 && gif->duration()==length,"MP4 to GIF dimensions or duration");
    const auto pngOutput=folder/L"mp4-preview.png";
    exportAnimatedPng(input,pngOutput,{0,length,first->image.buffer.width,10,false});
    ComPtr<IWICImagingFactory> factory;
    check(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory)),
        "MP4/APNG verification WIC factory");
    ComPtr<IWICBitmapDecoder> png;
    check(factory->CreateDecoderFromFilename(pngOutput.c_str(),nullptr,GENERIC_READ,WICDecodeMetadataCacheOnLoad,&png),
        "APNG default image could not be decoded");
    ComPtr<IWICBitmapFrameDecode> image;
    check(png->GetFrame(0,&image),"APNG default image missing");
    ComPtr<IWICFormatConverter> converter;
    check(factory->CreateFormatConverter(&converter),"APNG verification converter");
    check(converter->Initialize(image.Get(),GUID_WICPixelFormat32bppBGRA,WICBitmapDitherTypeNone,
        nullptr,0,WICBitmapPaletteTypeCustom),"APNG default image pixel format");
    auto pixels=first->image.buffer;
    check(converter->CopyPixels(nullptr,UINT(pixels.stride()),UINT(pixels.pixels.size()),pixels.pixels.data()),
        "APNG default image pixels");
    require(pixels.pixels==first->image.buffer.pixels,"MP4 to APNG default image does not match decoded MP4");
    std::printf("MP4 %dx%d; test GIF %dx%d, %.2f s\n",first->image.buffer.width,first->image.buffer.height,
        frame->image.buffer.width,frame->image.buffer.height,double(gif->duration())/VideoSecond);
}
void checkApng(const std::filesystem::path& folder,const std::filesystem::path& output) {
    const auto input=folder/L"apng-input.gif";
    makeGif(input);
    const AnimatedPngOptions options{0,1500000,2,30,false};
    exportAnimatedPng(input,output,options);
    const auto readOutput=[&] {
        std::ifstream stream(output,std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(stream),{});
    };
    const auto original=readOutput();
    require(original.size()>100 && original.find("acTL")!=std::string::npos &&
        original.find("fdAT")!=std::string::npos,"APNG output is missing animation chunks");
    std::stop_source stop;
    bool cancelled=false;
    try {
        exportAnimatedPng(input,output,options,[&](int done,int){if(done==1) stop.request_stop();},stop.get_token());
    } catch(const OperationCancelled&) { cancelled=true; }
    require(cancelled && readOutput()==original,"APNG cancellation changed the destination");
    const auto countTemporary=[&] {
        size_t count=0;
        const auto parent=std::filesystem::absolute(output).parent_path();
        for(const auto& entry:std::filesystem::directory_iterator(parent))
            if(entry.path().extension()==L".tmp") ++count;
        return count;
    };
    const auto before=countTemporary();
    auto bounded=options;
    bounded.maximumBytes=original.find("fdAT");
    require(bounded.maximumBytes!=std::string::npos,"APNG fixture is missing second-frame data");
    bool exceeded=false;
    int framesWritten=0;
    try {
        exportAnimatedPng(input,output,bounded,[&](int done,int){framesWritten=done;});
    } catch(const std::length_error&) { exceeded=true; }
    require(exceeded && framesWritten==1 && readOutput()==original && countTemporary()==before,
        "APNG byte limit failed to protect the destination or release the temporary file");
    const auto lock=CreateFileW(output.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
    require(lock!=INVALID_HANDLE_VALUE,"could not lock APNG destination");
    bool rejected=false;
    try { exportAnimatedPng(input,output,options); }
    catch(const std::exception&) { rejected=true; }
    CloseHandle(lock);
    require(rejected && readOutput()==original,"APNG replace failure changed the destination");
    require(countTemporary()==before,"APNG failure left a temporary file");
}
void makeMp4ApngFixture(const std::filesystem::path& folder,const std::filesystem::path& destination) {
    const auto input=folder/L"reference.mp4";
    makeMp4(input);
    const auto reader=openVideo(input);
    require(reader->duration()==8*VideoSecond/10,"unexpected H.264 fixture duration");
    std::ofstream raw(destination/L"expected.bgra",std::ios::binary);
    for(int index=0;index<8;++index) {
        const auto frame=reader->next({});
        require(frame && frame->time==index*VideoSecond/10,"unexpected H.264 reference timestamp");
        const auto& pixels=frame->image.buffer.pixels;
        raw.write(reinterpret_cast<const char*>(pixels.data()),std::streamsize(pixels.size()));
    }
    raw.close();
    require(bool(raw),"could not write decoded H.264 reference pixels");
    exportAnimatedPng(input,destination/L"actual.png",{0,reader->duration(),64,10,true});
}
void checkProductionApngLimit(const std::filesystem::path& input,const std::filesystem::path& folder) {
    const auto output=folder/L"existing.png";
    std::ofstream(output,std::ios::binary)<<"original output";
    uintmax_t largest=0;
    bool exceeded=false;
    try {
        exportAnimatedPng(input,output,{0,10*VideoSecond,4096,30,true},[&](int frame,int) {
            for(const auto& entry:std::filesystem::directory_iterator(folder)) {
                if(entry.path().extension()!=L".tmp") continue;
                const auto handle=CreateFileW(entry.path().c_str(),FILE_READ_ATTRIBUTES,
                    FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,0,nullptr);
                require(handle!=INVALID_HANDLE_VALUE,"could not inspect APNG temporary file");
                LARGE_INTEGER size{};
                const auto measured=GetFileSizeEx(handle,&size);
                CloseHandle(handle);
                require(measured!=FALSE,"could not measure APNG temporary file");
                largest=uintmax_t(size.QuadPart);
            }
            if(frame%16==0) {
                std::printf("%d frames, %llu MiB\n",frame,static_cast<unsigned long long>(largest/(1024*1024)));
                std::fflush(stdout);
            }
        });
    } catch(const std::length_error&) { exceeded=true; }
    std::ifstream saved(output,std::ios::binary);
    require(exceeded && largest>=AnimatedPngOptions::MaxOutputBytes-64ull*1024*1024 &&
        largest<=AnimatedPngOptions::MaxOutputBytes,"APNG did not reach the production limit");
    require(std::string(std::istreambuf_iterator<char>(saved),{})=="original output",
        "APNG production limit changed the existing output");
    for(const auto& entry:std::filesystem::directory_iterator(folder))
        require(entry.path().extension()!=L".tmp","APNG production limit left a temporary file");
    std::printf("Production limit protected the output after %llu bytes of completed frames\n",
        static_cast<unsigned long long>(largest));
}
}
int wmain(int argc,wchar_t** argv) {
    if(FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED))) return 2;
    const auto folder=std::filesystem::temp_directory_path()/(L"aldibas-video-"+std::to_wstring(GetCurrentProcessId()));
    int result=1;
    bool ownsFolder=false;
    try {
        ownsFolder=std::filesystem::create_directory(folder);
        require(ownsFolder,"test folder already exists");
        if(argc==2 && (std::wstring_view(argv[1])==L"--drop" || std::wstring_view(argv[1])==L"--mixed-drop")) {
            const auto lower=folder/L"input.mp4";
            const auto input=folder/L"drop.MP4";
            makeMp4(lower);
            std::filesystem::rename(lower,input);
            const bool mixed=std::wstring_view(argv[1])==L"--mixed-drop";
            if(!mixed) checkMp4(input,folder);
            checkDrop(input,mixed);
        }
        else if(argc==3 && std::wstring_view(argv[1])==L"--apng") checkApng(folder,argv[2]);
        else if(argc==3 && std::wstring_view(argv[1])==L"--mp4-apng") makeMp4ApngFixture(folder,argv[2]);
        else if(argc==3 && std::wstring_view(argv[1])==L"--apng-real-limit") checkProductionApngLimit(argv[2],folder);
        else {
            checkGif(folder);
            checkApng(folder,folder/L"animation.png");
            checkMenu();
            for(int i=1;i<argc;++i) checkMp4(argv[i],folder);
        }
        result=0;
    } catch(const std::exception& error) { std::fprintf(stderr,"%s\n",error.what()); }
    std::error_code ec;
    if(ownsFolder) std::filesystem::remove_all(folder,ec);
    CoUninitialize();
    return result;
}
