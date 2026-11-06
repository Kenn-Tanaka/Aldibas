#include "ui/AppSettings.h"
#include <windows.h>
#include <cstdio>
#include <format>
#include <fstream>

using namespace aldibas;
namespace {
void require(bool value,const char* text){if(!value)throw std::runtime_error(text);}
void write(const std::filesystem::path& p,const std::string& text){std::ofstream f(p,std::ios::binary);f<<text;}
std::string bytes(const std::filesystem::path& p){std::ifstream f(p,std::ios::binary);return {std::istreambuf_iterator<char>(f),{}};}
}
int wmain(){
    if(FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;
    try{
        RecentFiles r;r.limit=2;
        const auto a=normalizedRecentPath(L"日本語😀/../画像&=1.png"),b=normalizedRecentPath(L"別/画像&=1.png");
        rememberRecentFile(r,a);rememberRecentFile(r,b);rememberRecentFile(r,a);
        require(r.paths==std::vector<std::filesystem::path>{a,b},"MRU ordering/dedup");
        auto upper=a.wstring();for(auto& c:upper)if(c>=L'a'&&c<=L'z')c-=L'a'-L'A';rememberRecentFile(r,upper);require(r.paths.size()==2,"case-insensitive dedup");
        require(decodeRecentPath(encodeRecentPath(a))==a,"Unicode path encoding");
        require(recentMenuLabel(0,a).find(L"&&=")!=std::wstring::npos,"menu ampersand escaping");
        auto longPath=std::filesystem::path(L"C:\\"+std::wstring(500,L'x')+L"😀.png");require(recentMenuLabel(0,longPath).size()<180,"long menu label");
        resizeRecentFiles(r,1);require(r.paths.size()==1,"trim limit");resizeRecentFiles(r,0);rememberRecentFile(r,a);require(r.paths.empty(),"disabled recording");
        const auto folder=std::filesystem::temp_directory_path()/std::format(L"recent-files-{}",GetCurrentProcessId());std::filesystem::create_directories(folder);
        struct Cleanup{std::filesystem::path p;~Cleanup(){std::error_code e;std::filesystem::remove_all(p,e);}} cleanup{folder};const auto path=folder/L"設定.ini";
        const std::string legacy="version=1\njpeg.quality=61\nbrush.width=9\n";write(path,legacy);auto s=loadAppSettings(path);
        require(s.save.jpeg.quality==61&&s.brush.width==9&&s.recent.limit==10&&s.recent.paths.empty()&&bytes(path)==legacy,"v1 migration load");
        s.recent.limit=2;rememberRecentFile(s.recent,b);rememberRecentFile(s.recent,a);saveAppSettings(path,s);
        auto loaded=loadAppSettings(path);require(bytes(path).starts_with("version=4\n")&&loaded.recent.paths==s.recent.paths&&loaded.save.jpeg.quality==61&&loaded.brush.width==9,"v2 roundtrip/migration");
        resizeRecentFiles(s.recent,0);saveAppSettings(path,s);require(loadAppSettings(path).recent.limit==0&&loadAppSettings(path).recent.paths.empty(),"persist disabled");
        for(const auto& text:{std::string("version=2\nrecent.limit=21\n"),std::string("version=2\nrecent.count=1\n"),std::string("version=2\nrecent.limit=0\nrecent.count=1\n"),std::string("version=2\nrecent.count=1\nrecent.0=ff\n"),std::string("version=2\nrecent.count=1\nrecent.0=GG\n"),std::string("version=2\nrecent.count=1\nrecent.0=6162\n"),std::string("version=2\nrecent.count=2\nrecent.0=")+encodeRecentPath(a)+"\nrecent.1="+encodeRecentPath(a)+"\n",std::string("version=5\n")}){
            write(path,text);bool rejected{};try{loadAppSettings(path);}catch(const std::exception&){rejected=true;}require(rejected&&bytes(path)==text,"malformed recent config accepted");
        }
        for(const auto& p:{std::filesystem::path(L"C:\\bad\n.png"),std::filesystem::path(L"C:\\"+std::wstring(5000,L'x'))}){bool rejected{};try{normalizedRecentPath(p);}catch(const std::exception&){rejected=true;}require(rejected,"unsafe/oversized path");}
        puts("MRU normalization, Unicode, limits, menu escaping, v1 migration and malformed v2 checks passed.");CoUninitialize();return 0;
    }catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());CoUninitialize();return 1;}
}
