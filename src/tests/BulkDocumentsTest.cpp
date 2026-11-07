#include "ui/MainFrame.h"
#include <cstdio>
#include <format>
#include <fstream>
#include <cstring>
namespace aldibas {struct BulkDocumentsTestAccess {
    static void add(MainFrame& a,ImageDocument doc){a.addDocument(std::move(doc));}
    static const ImageDocument& doc(const MainFrame& a){return *a.document_;}
    static size_t count(const MainFrame& a){return a.tabStore_.size();}
    static View view(const MainFrame& a){return a.view_;}
    static void select(MainFrame& a){a.setSelection({{1,1,4,3},true});}
    static SelectionMask selection(const MainFrame& a){return a.selectionMask();}
};}
using namespace aldibas;
namespace {
MainFrame* app{};HWND frame{};int stage{};bool passed{};HANDLE lock=INVALID_HANDLE_VALUE;
std::filesystem::path aPath,bPath,cPath;std::optional<PngImage> source,bImage,cImage;View before{};std::vector<char> bBytes;
void require(bool v,const char* m){if(!v)throw std::runtime_error(m);}
std::vector<char> bytes(const std::filesystem::path& path){std::ifstream f(path,std::ios::binary);return {std::istreambuf_iterator<char>(f),{}};}
BOOL CALLBACK find(HWND h,LPARAM){wchar_t c[80]{};GetClassNameW(h,c,80);if(wcscmp(c,L"Aldibas.Frame")==0)frame=h;return TRUE;}
BOOL CALLBACK textChild(HWND h,LPARAM l){wchar_t c[80]{},text[4096]{};GetClassNameW(h,c,80);if(wcscmp(c,L"Static")==0){GetWindowTextW(h,text,4096);*reinterpret_cast<std::wstring*>(l)+=text;}return TRUE;}
std::wstring dialogText(HWND h){std::wstring result;EnumChildWindows(h,textChild,reinterpret_cast<LPARAM>(&result));return result;}
void current(const PngImage& image,const std::filesystem::path& path,size_t count){const auto& d=BulkDocumentsTestAccess::doc(*app);require(BulkDocumentsTestAccess::count(*app)==count&&d.path()==path&&d.image().buffer.pixels==image.buffer.pixels&&d.image().icc==image.icc&&d.image().resolution==image.resolution,"documents changed");require(d.dirty()&&d.canUndo()&&d.canRedo(),"history changed");}
void seed(){
    ImageDocument a(*source,aPath),b(*source,bPath),c(*source,cPath);
    b.transform(Transform::FlipH);b.transform(Transform::FlipV);b.undo();bImage=b.image();
    c.transform(Transform::FlipV);c.transform(Transform::FlipH);c.undo();cImage=c.image();
    BulkDocumentsTestAccess::add(*app,std::move(a));BulkDocumentsTestAccess::add(*app,std::move(b));BulkDocumentsTestAccess::add(*app,std::move(c));
}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD){
    EnumThreadWindows(GetCurrentThreadId(),find,0);if(!frame)return;
    auto cmd=[&](int id){SendMessageW(frame,WM_COMMAND,id,0);};auto popup=GetLastActivePopup(frame);
    auto answer=[&](int id){require(popup!=frame&&GetDlgItem(popup,id),"expected modal button");SendMessageW(popup,WM_COMMAND,id,0);};
    try {switch(stage++){
    case 0:
        require(GetMenuState(GetMenu(frame),197,MF_BYCOMMAND)&MF_GRAYED,"close all enabled empty");
        seed();cmd(934);BulkDocumentsTestAccess::select(*app);before=BulkDocumentsTestAccess::view(*app);cmd(198);break;
    case 1:
        require(IsIconic(frame),"minimize all");current(*cImage,cPath,3);ShowWindow(frame,SW_RESTORE);break;
    case 2:{
        require(!IsIconic(frame),"restore");const auto v=BulkDocumentsTestAccess::view(*app);require(v.x==before.x&&v.y==before.y&&v.scale==before.scale&&sameSelection(BulkDocumentsTestAccess::selection(*app),SelectionMask{{1,1,4,3},true}),"minimize changed view/selection");cmd(197);break;}
    case 3:
        require(dialogText(popup).find(cPath.wstring())!=std::wstring::npos,"prompt missing document path");
        cmd(199);cmd(900);SendMessageW(frame,WM_CLOSE,0,0);current(*cImage,cPath,3);answer(IDCANCEL);break;
    case 4:current(*cImage,cPath,3);cmd(197);break;
    case 5:answer(IDNO);break;
    case 6:require(dialogText(popup).find(bPath.wstring())!=std::wstring::npos,"close order");answer(IDCANCEL);break;
    case 7:
        current(*bImage,bPath,2);bBytes=bytes(bPath);
        lock=CreateFileW(bPath.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);require(lock!=INVALID_HANDLE_VALUE,"lock destination");cmd(197);break;
    case 8:answer(IDYES);break;
    case 9:
        require(popup!=frame&&(dialogText(popup).find(L"置き換え")!=std::wstring::npos || dialogText(popup).find(L"確定")!=std::wstring::npos),"save failure dialog");CloseHandle(lock);lock=INVALID_HANDLE_VALUE;SendMessageW(popup,WM_CLOSE,0,0);break;
    case 10:current(*bImage,bPath,2);require(bytes(bPath)==bBytes,"failed save changed file");cmd(197);break;
    case 11:answer(IDYES);break;
    case 12:{
        require(IsWindow(frame)&&BulkDocumentsTestAccess::count(*app)==0,"close all did not leave empty application");WicImageIO io;auto saved=io.load(bPath);require(saved.buffer.pixels==bImage->buffer.pixels&&saved.icc==bImage->icc&&saved.resolution==bImage->resolution,"saved wrong document");
        BulkDocumentsTestAccess::add(*app,ImageDocument::create(4,3,source->buffer.depth,true));cmd(197);break;}
    case 13:require(dialogText(popup).find(L"未保存の画像")!=std::wstring::npos,"unnamed prompt");answer(IDYES);break;
    case 14:if(popup==frame){--stage;return;}SendMessageW(popup,WM_CLOSE,0,0);break;
    case 15:require(BulkDocumentsTestAccess::count(*app)==1&&BulkDocumentsTestAccess::doc(*app).path().empty(),"Save As cancel closed document");cmd(197);break;
    case 16:answer(IDNO);break;
    case 17:require(BulkDocumentsTestAccess::count(*app)==0,"discard unnamed");seed();SendMessageW(frame,WM_CLOSE,0,0);break;
    case 18:answer(IDCANCEL);break;
    case 19:require(IsWindow(frame),"exit cancel destroyed frame");current(*cImage,cPath,3);cmd(104);break;
    case 20:answer(IDNO);break;
    case 21:current(*bImage,bPath,2);cmd(197);break;
    case 22:answer(IDNO);break;
    case 23:require(BulkDocumentsTestAccess::count(*app)==0,"individual/all close mismatch");passed=true;KillTimer(nullptr,timer);SendMessageW(frame,WM_CLOSE,0,0);break;
    default:throw std::runtime_error("bulk timeout");
    }}catch(const std::exception& e){fprintf(stderr,"bulk stage %d: %s\n",stage,e.what());KillTimer(nullptr,timer);PostQuitMessage(1);}
}
}
int wmain(int argc,wchar_t** argv){
    if(argc!=3||FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;
    const auto folder=std::filesystem::temp_directory_path();aPath=folder/std::format(L"bulk-A-{}.png",GetCurrentProcessId());bPath=folder/std::format(L"bulk-B-{}.png",GetCurrentProcessId());cPath=folder/std::format(L"bulk-C-{}.png",GetCurrentProcessId());
    struct Cleanup{~Cleanup(){if(lock!=INVALID_HANDLE_VALUE)CloseHandle(lock);for(const auto& p:{aPath,bPath,cPath})DeleteFileW(p.c_str());}}cleanup;
    try{
        const int depth=_wtoi(argv[1]);const bool alpha=_wtoi(argv[2])!=0;
        source.emplace(PngImage{ImageBuffer(9,7,depth),alpha,{}});source->resolution=ImageResolution{300,150};
        for(size_t i=0;i<source->buffer.pixels.size();++i)source->buffer.pixels[i]=std::uint8_t(i*71+13);
        if(!alpha)for(int y=0;y<7;++y)for(int x=0;x<9;++x){unsigned maximum=depth==16?65535:255;std::memcpy(source->buffer.row(y)+x*source->buffer.pixelBytes()+3*depth/8,&maximum,depth/8);}
        wchar_t root[MAX_PATH]{};GetWindowsDirectoryW(root,MAX_PATH);std::ifstream f(std::filesystem::path(root)/L"System32/spool/drivers/color/sRGB Color Space Profile.icm",std::ios::binary);source->icc.assign(std::istreambuf_iterator<char>(f),{});require(source->icc.size()>128,"ICC fixture");
        WicImageIO io;for(const auto& path:{aPath,bPath,cPath})io.save(path,*source);*source=io.load(aPath);
        MainFrame main;app=&main;SetTimer(nullptr,0,80,drive);const auto result=main.run(GetModuleHandleW(nullptr),SW_SHOWNORMAL,nullptr);CoUninitialize();return passed?result:1;
    }catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());CoUninitialize();return 1;}
}
