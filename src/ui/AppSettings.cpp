#include "AppSettings.h"
#include "io/WicImageIO.h"
#include "io/OwnedTemporaryFile.h"
#include <shlobj.h>
#include <algorithm>
#include <charconv>
#include <fstream>
#include <map>
#include <sstream>
#include <set>
#include <type_traits>

namespace aldibas {
#ifdef ALDIBAS_TEST_SETTINGS_IO
std::filesystem::path testSettingsTemporaryPath(const std::filesystem::path& generated);
BOOL testSettingsOutput(int stage,BOOL result);
#endif
namespace {
template<class F>void fields(AppSettings& s,F f,bool display=true,bool font=true) {
    if(font){f("font.family",s.font.family,0,3);f("font.points",s.font.points,8,16);}
    if(display){f("display.enabled",s.display.enabled,0,1);f("display.red",s.display.gamma[0],10,400);f("display.green",s.display.gamma[1],10,400);f("display.blue",s.display.gamma[2],10,400);}
    auto& p=s.save;
    f("jpeg.quality",p.jpeg.quality,1,100);f("jpeg.sampling",p.jpeg.sampling,0,2);f("jpeg.progressive",p.jpeg.progressive,0,1);
    f("jpeg.red",p.jpeg.background[0],0,255);f("jpeg.green",p.jpeg.background[1],0,255);f("jpeg.blue",p.jpeg.background[2],0,255);
    f("webp.quality",p.webp.quality,0,100);f("webp.method",p.webp.method,0,6);f("webp.lossless",p.webp.lossless,0,1);
    f("tiff.compression",p.tiffCompression,0,2);f("png.interlaced",p.indexed.interlaced,0,1);
    f("indexed.transparency",p.indexed.transparency,0,1);f("indexed.dither",p.indexed.dither,0,2);
    f("history.mib",s.historyMiB,1,65536);f("view.toolbar",s.toolbar,0,1);f("view.status",s.status,0,1);
    f("grid.enabled",s.grid.enabled,0,1);f("grid.x",s.grid.spacingX,1,1000000);f("grid.y",s.grid.spacingY,1,1000000);
    f("grid.red",s.grid.color[0],0,255);f("grid.green",s.grid.color[1],0,255);f("grid.blue",s.grid.color[2],0,255);f("grid.opacity",s.grid.opacity,0,100);
    f("overlay.boundary",s.overlays.selectionBoundary,0,1);f("overlay.pixels",s.overlays.pixelGrid,0,1);
    int mask=int(s.overlays.mask);f("overlay.mask",mask,0,2);s.overlays.mask=MaskView(mask);
    f("paint.red",s.colors.foreground.rgb[0],0,65535);f("paint.green",s.colors.foreground.rgb[1],0,65535);f("paint.blue",s.colors.foreground.rgb[2],0,65535);
    f("background.red",s.colors.background.rgb[0],0,65535);f("background.green",s.colors.background.rgb[1],0,65535);f("background.blue",s.colors.background.rgb[2],0,65535);
    f("brush.width",s.brush.width,1,256);f("brush.opacity",s.brush.opacity,0,100);f("brush.square",s.brush.square,0,1);
    f("brush.accumulate",s.brush.accumulate,0,1);f("brush.density",s.brush.density,1,100);f("fill.tolerance",s.fillTolerance,0,100);
}
[[noreturn]]void invalid(){throw std::runtime_error("設定ファイルの形式・バージョン・値が不正です。");}
std::string encodeFontName(const std::wstring& name) {
    if(name.empty() || name.size()>512 || std::any_of(name.begin(),name.end(),[](wchar_t c){return c<32;})) invalid();
    const int bytes=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,name.data(),int(name.size()),nullptr,0,nullptr,nullptr);
    if(!bytes) invalid();
    std::string encoded(bytes,'\0');
    if(!WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,name.data(),int(name.size()),encoded.data(),bytes,nullptr,nullptr)) invalid();
    return encoded;
}
std::wstring decodeFontName(const std::string& encoded) {
    if(encoded.empty() || encoded.size()>2048) invalid();
    const int chars=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,encoded.data(),int(encoded.size()),nullptr,0);
    if(!chars || chars>512) invalid();
    std::wstring name(chars,L'\0');
    if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,encoded.data(),int(encoded.size()),name.data(),chars) ||
       std::any_of(name.begin(),name.end(),[](wchar_t c){return c<32;})) invalid();
    return name;
}
}
std::filesystem::path appSettingsPath() {
    wchar_t folder[MAX_PATH]{};
    check(SHGetFolderPathW(nullptr,CSIDL_LOCAL_APPDATA,nullptr,SHGFP_TYPE_CURRENT,folder),"設定の保存場所を取得できません。");
    return std::filesystem::path(folder)/L"Aldibas"/L"settings.ini";
}
AppSettings loadAppSettings(const std::filesystem::path& path) {
    AppSettings result;
    const auto native=nativeFilePath(path);
    HANDLE handle=INVALID_HANDLE_VALUE;
    for(int attempt=0;attempt<5;++attempt) {
        handle=CreateFileW(native.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
            nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(handle!=INVALID_HANDLE_VALUE) break;
        const auto error=GetLastError();
        if(error==ERROR_FILE_NOT_FOUND || error==ERROR_PATH_NOT_FOUND) return result;
        if(error!=ERROR_SHARING_VIOLATION && error!=ERROR_ACCESS_DENIED) break;
        Sleep(10);
    }
    if(handle==INVALID_HANDLE_VALUE) throw std::runtime_error("設定ファイルを開けません。");
    struct HandleGuard { HANDLE h; ~HandleGuard(){ CloseHandle(h); } } guard{handle};
    LARGE_INTEGER fileSize{};
    if(!GetFileSizeEx(handle,&fileSize)) throw std::runtime_error("設定ファイルを読み取れません。");
    const auto length=fileSize.QuadPart;
    if(length<0 || length>262144) invalid();
    std::string data(static_cast<size_t>(length),'\0');
    DWORD readBytes{};
    if(length>0 && (!ReadFile(handle,data.data(),static_cast<DWORD>(data.size()),&readBytes,nullptr) || readBytes!=data.size()))
        throw std::runtime_error("設定ファイルを読み取れません。");
    if(data.starts_with("\xEF\xBB\xBF"))data.erase(0,3);
    std::istringstream input(data);std::map<std::string,std::string> values;
    for(std::string line;std::getline(input,line);) {
        if(!line.empty()&&line.back()=='\r')line.pop_back();
        if(line.empty()||line[0]=='#')continue;
        auto pos=line.find('=');if(pos==std::string::npos||!pos)invalid();
        if(!values.emplace(line.substr(0,pos),line.substr(pos+1)).second)invalid();
    }
    auto integer=[](const std::string& text){int value{};auto parsed=std::from_chars(text.data(),text.data()+text.size(),value);if(parsed.ec!=std::errc{}||parsed.ptr!=text.data()+text.size())invalid();return value;};
    auto version=values.find("version");if(version==values.end())invalid();const int format=integer(version->second);
    if(format<1||format>5||(format==1&&length>65536))invalid();values.erase(version);
    fields(result,[&](const char* name,auto& value,int low,int high){
        auto it=values.find(name);if(it==values.end())return;
        const auto number=integer(it->second);if(number<low||number>high)invalid();
        value=static_cast<std::remove_reference_t<decltype(value)>>(number);values.erase(it);
    },format>=3,format>=4);
    if(format>=2) {
        auto number=[&](const char* key,int low,int high,int fallback){auto it=values.find(key);if(it==values.end())return fallback;const int v=integer(it->second);if(v<low||v>high)invalid();values.erase(it);return v;};
        result.recent.limit=unsigned(number("recent.limit",0,int(MaxRecentFiles),10));
        const auto count=number("recent.count",0,int(result.recent.limit),0);
        std::vector<std::filesystem::path> paths;
        for(int i=0;i<count;++i){auto it=values.find("recent."+std::to_string(i));if(it==values.end())invalid();paths.push_back(decodeRecentPath(it->second));values.erase(it);}
        for(auto it=paths.rbegin();it!=paths.rend();++it)rememberRecentFile(result.recent,*it);
        if(result.recent.paths.size()!=size_t(count))invalid();
    }
    if(format==5) {
        auto count=values.find("text.fonts");
        if(count==values.end()) invalid();
        const int total=integer(count->second);
        if(total<0 || total>int(MaxFavoriteTextFonts)) invalid();
        values.erase(count);
        for(int i=0;i<total;++i) {
            auto entry=values.find("text.font."+std::to_string(i));
            if(entry==values.end()) invalid();
            auto name=decodeFontName(entry->second);
            if(std::find(result.textFonts.begin(),result.textFonts.end(),name)!=result.textFonts.end()) invalid();
            result.textFonts.push_back(std::move(name));
            values.erase(entry);
        }
    }
    if(!values.empty())invalid();
    return result;
}
void saveAppSettings(const std::filesystem::path& destination,const AppSettings& settings) {
    auto copy=settings;
    std::string data=copy.textFonts.empty()?"version=4\n":"version=5\n";
    fields(copy,[&](const char* name,auto& value,int low,int high){
        const auto number=static_cast<long long>(value);if(number<low||number>high)invalid();
        data+=name;data+='=';data+=std::to_string(number);data+='\n';
    });
    if(copy.recent.limit>MaxRecentFiles||copy.recent.paths.size()>copy.recent.limit)invalid();
    data+="recent.limit="+std::to_string(copy.recent.limit)+"\nrecent.count="+std::to_string(copy.recent.paths.size())+"\n";
    RecentFiles normalized;normalized.limit=copy.recent.limit;
    for(auto it=copy.recent.paths.rbegin();it!=copy.recent.paths.rend();++it){if(!it->is_absolute())invalid();rememberRecentFile(normalized,*it);}
    if(normalized.paths.size()!=copy.recent.paths.size())invalid();
    for(size_t i=0;i<normalized.paths.size();++i)data+="recent."+std::to_string(i)+"="+encodeRecentPath(normalized.paths[i])+"\n";
    if(!copy.textFonts.empty()) {
        if(copy.textFonts.size()>MaxFavoriteTextFonts ||
           std::set<std::wstring>(copy.textFonts.begin(),copy.textFonts.end()).size()!=copy.textFonts.size()) invalid();
        data+="text.fonts="+std::to_string(copy.textFonts.size())+"\n";
        for(size_t i=0;i<copy.textFonts.size();++i)
            data+="text.font."+std::to_string(i)+"="+encodeFontName(copy.textFonts[i])+"\n";
    }
    if(data.size()>262144)invalid();
    const auto path=std::filesystem::absolute(destination);
    std::filesystem::create_directories(path.parent_path());
    GUID id{};check(CoCreateGuid(&id),"設定の一時名を作成できません。");wchar_t name[40]{};StringFromGUID2(id,name,40);
    auto temporary=path.parent_path()/(std::wstring(name)+L".tmp");
#ifdef ALDIBAS_TEST_SETTINGS_IO
    temporary=testSettingsTemporaryPath(temporary);
#endif
    OwnedTemporaryFile temp(std::move(temporary));
    HANDLE duplicate{};
    if(!DuplicateHandle(GetCurrentProcess(),temp.handle(),GetCurrentProcess(),&duplicate,0,FALSE,DUPLICATE_SAME_ACCESS))
        check(HRESULT_FROM_WIN32(GetLastError()),"設定の書込みハンドルを作成できません。");
    struct Writer {
        HANDLE handle;
        ~Writer(){if(handle!=INVALID_HANDLE_VALUE)CloseHandle(handle);}
    } writer{duplicate};
#ifdef ALDIBAS_TEST_SETTINGS_IO
    if(!testSettingsOutput(5,TRUE))throw std::runtime_error("設定の書込みハンドルを準備できません。");
#endif
    DWORD written{};
    auto completed=WriteFile(writer.handle,data.data(),DWORD(data.size()),&written,nullptr);
#ifdef ALDIBAS_TEST_SETTINGS_IO
    completed=testSettingsOutput(1,completed);
#endif
    if(!completed || written!=data.size())throw std::runtime_error("設定を書き込めません。");
    auto flushed=FlushFileBuffers(writer.handle);
#ifdef ALDIBAS_TEST_SETTINGS_IO
    flushed=testSettingsOutput(2,flushed);
#endif
    if(!flushed)throw std::runtime_error("設定の書き込みを完了できません。");
    auto closed=CloseHandle(writer.handle);writer.handle=INVALID_HANDLE_VALUE;
#ifdef ALDIBAS_TEST_SETTINGS_IO
    closed=testSettingsOutput(3,closed);
#endif
    if(!closed)throw std::runtime_error("設定ファイルを閉じられません。");
#ifdef ALDIBAS_TEST_SETTINGS_IO
    if(!testSettingsOutput(4,TRUE))throw std::runtime_error("設定ファイルを置き換えられません。");
#endif
    temp.publish(path,FilePublishPolicy::ReplaceExisting);
}

SettingsTransactionResult updateAppSettings(const std::filesystem::path& destination,const AppSettings& baseline,
                                             const AppSettings& desired,const RecentChange& recent,
                                             std::span<const std::string> explicitFields) {
    auto values=[](AppSettings copy){
        std::map<std::string,long long> result;
        fields(copy,[&](const char* name,auto& value,int low,int high){
            const auto n=static_cast<long long>(value);if(n<low || n>high)invalid();result.emplace(name,n);
        });
        if(copy.recent.limit>MaxRecentFiles || copy.recent.paths.size()>copy.recent.limit)invalid();
        return result;
    };
    const auto before=values(baseline),after=values(desired);
    std::set<std::string> changed;
    for(const auto& [name,value]:after)if(before.at(name)!=value)changed.insert(name);
    for(const auto& name:explicitFields){if(!after.contains(name))invalid();changed.insert(name);}
    if(recent.kind!=RecentChangeKind::None && recent.kind!=RecentChangeKind::Remember && recent.kind!=RecentChangeKind::Configure)invalid();
    if(recent.kind==RecentChangeKind::Remember)(void)normalizedRecentPath(recent.path);
    if(recent.kind==RecentChangeKind::Configure && desired.recent.limit>MaxRecentFiles)invalid();
    const bool historyAction=recent.kind==RecentChangeKind::Remember ||
        (recent.kind==RecentChangeKind::Configure && (recent.changeLimit || recent.clear));
    const bool fontsChanged=baseline.textFonts!=desired.textFonts;
    if(changed.empty() && !historyAction && !fontsChanged)return {baseline,false};

    const auto path=std::filesystem::absolute(destination).lexically_normal();
    if(path.filename().empty())throw std::invalid_argument("設定の保存先が不正です。");
    std::filesystem::create_directories(path.parent_path());
    const auto lockPath=std::filesystem::path(path.wstring()+L".lock");
    HANDLE lock=CreateFileW(nativeFilePath(lockPath).c_str(),GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,
        nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_HIDDEN,nullptr);
    if(lock==INVALID_HANDLE_VALUE)check(HRESULT_FROM_WIN32(GetLastError()),"設定のロックを開けません。");
    struct LockGuard {
        HANDLE handle;OVERLAPPED overlap{};bool locked{};
        ~LockGuard(){if(locked)UnlockFileEx(handle,0,1,0,&overlap);CloseHandle(handle);}
    } guard{lock};
    const auto start=GetTickCount64();
    while(!LockFileEx(lock,LOCKFILE_EXCLUSIVE_LOCK|LOCKFILE_FAIL_IMMEDIATELY,0,1,0,&guard.overlap)){
        const auto error=GetLastError();
        if(error!=ERROR_LOCK_VIOLATION && error!=ERROR_IO_PENDING)check(HRESULT_FROM_WIN32(error),"設定をロックできません。");
        if(GetTickCount64()-start>=2000)throw std::runtime_error("別のプロセスが設定を使用中です。もう一度お試しください。");
        Sleep(10);
    }
    guard.locked=true;
    auto merged=loadAppSettings(path);
    fields(merged,[&](const char* name,auto& value,int,int){
        if(changed.contains(name))value=static_cast<std::remove_reference_t<decltype(value)>>(after.at(name));
    });
    if(fontsChanged) {
        std::set<std::wstring> baseSet(baseline.textFonts.begin(),baseline.textFonts.end());
        std::set<std::wstring> desiredSet(desired.textFonts.begin(),desired.textFonts.end());
        std::vector<std::wstring> nextFonts;
        for(const auto& f:merged.textFonts)
            if(!baseSet.contains(f) || desiredSet.contains(f)) nextFonts.push_back(f);
        for(const auto& f:desired.textFonts)
            if(std::find(nextFonts.begin(),nextFonts.end(),f)==nextFonts.end()) nextFonts.push_back(f);
        if(nextFonts.size()>MaxFavoriteTextFonts) nextFonts.resize(MaxFavoriteTextFonts);
        merged.textFonts=std::move(nextFonts);
    }
    if(recent.kind==RecentChangeKind::Remember){
        if(merged.recent.limit)rememberRecentFile(merged.recent,recent.path);
        else if(changed.empty() && !fontsChanged)return {std::move(merged),false};
    } else if(recent.kind==RecentChangeKind::Configure){
        if(recent.changeLimit)resizeRecentFiles(merged.recent,desired.recent.limit);
        if(recent.clear)merged.recent.paths.clear();
    }
    saveAppSettings(path,merged);
    return {std::move(merged),true};
}
void applySaveDefaults(ImageDocument& document,const SaveDefaults& settings) {
    const bool png8=document.indexedOptions.png8;
    document.jpegOptions=settings.jpeg;document.webpOptions=settings.webp;document.tiffCompression=settings.tiffCompression;
    document.indexedOptions=settings.indexed;document.indexedOptions.png8=png8;
}
}
