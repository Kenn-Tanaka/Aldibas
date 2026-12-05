#include "ui/LicenseDocuments.h"
#include "ui/LicenseClipboard.h"
#include "TextClipboardFixture.h"
#include <filesystem>
#include <fstream>
#include <cstdio>
#include <algorithm>
#include <set>
#include <regex>

using namespace aldibas;
void require(bool value,const char* text){if(!value)throw std::runtime_error(text);}
void catalog(const std::filesystem::path& root){
    auto docs=loadLicenseDocuments();
    const std::pair<int,const wchar_t*> files[]{
        {309,L"LICENSE"},{310,L"NOTICE"},{311,L"ACKNOWLEDGEMENTS.md"},{312,L"LICENSING.md"},{313,L"THIRD_PARTY_NOTICES.md"},
        {314,L"src/vendor/IJG-README.txt"},{301,L"src/vendor/LIBWEBP-COPYING.txt"},{302,L"src/vendor/LIBWEBP-PATENTS.txt"},
        {303,L"src/vendor/LIBAVIF-LICENSE.txt"},{304,L"src/vendor/DAV1D-COPYING.txt"},{305,L"src/vendor/DAV1D-X86INC-LICENSE.txt"},
        {315,L"src/vendor/DAV1D-PATENTS.txt"},{306,L"src/vendor/LIBYUV-LICENSE.txt"},{307,L"src/vendor/LIBYUV-PATENTS.txt"},
        {308,L"src/vendor/LIBYUV-AUTHORS.txt"},{316,L"src/vendor/SOURCE-COPYRIGHTS.txt"},
#ifdef ALDIBAS_RESVG_TRIAL
        {317,L"src/vendor/RESVG-NOTICES.txt"},{318,L"src/vendor/RUST-STD-NOTICES.txt"},
#endif
    };
    require(docs.size()==std::size(files),"license document count");std::set<int> ids;
    for(size_t i=0;i<docs.size();++i){
        const auto& doc=docs[i];require(doc.resource==files[i].first && ids.insert(doc.resource).second && !doc.title.empty(),"license order/id/title");
        std::ifstream f(root/files[i].second,std::ios::binary);std::string bytes{std::istreambuf_iterator<char>(f),{}};
        auto r=FindResourceW(nullptr,MAKEINTRESOURCEW(doc.resource),RT_RCDATA);auto data=LoadResource(nullptr,r);
        require(r && SizeofResource(nullptr,r)==bytes.size() && !memcmp(LockResource(data),bytes.data(),bytes.size()),"resource changed original document bytes");
        if(bytes.starts_with("\xef\xbb\xbf"))bytes.erase(0,3);
        auto n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,bytes.data(),int(bytes.size()),nullptr,0);require(n>0,"reference UTF8");
        std::wstring reference(n,L'\0');MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,bytes.data(),int(bytes.size()),reference.data(),n);
        reference=std::regex_replace(reference,std::wregex(L"\r\n|\r|\n"),L"\r\n");
        require(reference==doc.text && doc.text.find(L'\0')==doc.text.npos,"display changed Unicode/line endings");
        auto one=licenseText(std::span(&doc,1));require(one==L"===== "+doc.title+L" =====\r\n\r\n"+doc.text,"current document copy scope");
    }
    const auto all=licenseText(docs);size_t end{};
    for(const auto& doc:docs){const auto start=all.find(L"===== "+doc.title+L" =====\r\n\r\n",end);require(start!=all.npos,"combined license order");end=start+doc.title.size();require(all.find(doc.text,start)!=all.npos,"combined license truncated");}
    require(docs[1].text.find(L"ねたろ")!=docs[1].text.npos,"Dibas Unicode attribution");
    require(docs[5].text.find(L"this software is based in part on the work of")!=docs[5].text.npos,"IJG acknowledgement source");
    require(docs[11].text.find(L"Alliance for Open Media Patent License 1.0")!=docs[11].text.npos,"AV1 patent license");
    for(const auto* owner:{L"Two Orioles",L"Niklas Haas",L"Brad Hards"})require(docs[15].text.find(owner)!=docs[15].text.npos,"individual copyright omitted");
    require(docs[15].text.size()>65536,"long license fixture");
    bool failed=false;try{loadLicenseDocuments(GetModuleHandleW(L"kernel32.dll"));}catch(...){failed=true;}require(failed,"missing resources hidden");
    printf("All %zu source resources, Unicode, long texts, attribution and copy composition passed.\n",docs.size());
}
void clipboard(){
    using Fixture=test::TextClipboardFixture;const auto owner=reinterpret_cast<HWND>(123);
    const std::wstring text=L"ねたろ・Kenichiro Tanaka\r\n"+std::wstring(170000,L'著')+L"\r\n末尾";
    {
        Fixture f;copyLicenseText(owner,text,f.api());
        require(f.format==CF_UNICODETEXT && f.owner==owner && f.copied==text && f.received && f.freed==0 && f.closed==1,"Unicode copy/ownership");
        const auto size=GlobalSize(f.received);auto* data=static_cast<const BYTE*>(GlobalLock(f.received));
        require(size>=(text.size()+1)*2 && data[text.size()*2]==0 && data[text.size()*2+1]==0,"clipboard terminator");GlobalUnlock(f.received);
    }
    for(auto failure:{Fixture::Failure::Allocate,Fixture::Failure::Lock,Fixture::Failure::Unlock,Fixture::Failure::Open,Fixture::Failure::Empty,Fixture::Failure::Set}){
        Fixture f;f.failure=failure;f.copied=L"existing contents";bool failed=false;
        try{copyLicenseText(owner,text,f.api());}catch(...){failed=true;}
        require(failed && !f.received && f.freed==(failure==Fixture::Failure::Allocate?0:1),"copy failure leaked/transferred ownership");
        const bool opened=failure==Fixture::Failure::Empty || failure==Fixture::Failure::Set;
        require(f.closed==int(opened),"clipboard failure close balance");
        if(failure!=Fixture::Failure::Empty && failure!=Fixture::Failure::Set)require(!f.emptied && f.copied==L"existing contents","preparation/open failure erased contents");
    }
    for(auto invalid:{std::wstring{},std::wstring(L"before\0after",12)}){Fixture f;bool failed=false;try{copyLicenseText(owner,invalid,f.api());}catch(...){failed=true;}require(failed && !f.opened && !f.emptied,"invalid clipboard text mutated clipboard");}
    puts("Unicode payload, NUL, 6 failure stages, clipboard preservation and ownership passed (isolated API fixture).");
}
int nativeClipboard(){
    // Never open/empty the user's clipboard. Switch this test process/thread to
    // a private station and desktop before making any clipboard call.
    struct Station {
        HWINSTA previous=GetProcessWindowStation(),station{};HDESK oldDesktop=GetThreadDesktop(GetCurrentThreadId()),desktop{};HWND owner{};bool changedStation{},changedDesktop{};
        ~Station(){if(owner)DestroyWindow(owner);if(changedDesktop)SetThreadDesktop(oldDesktop);if(desktop)CloseDesktop(desktop);if(changedStation)SetProcessWindowStation(previous);if(station)CloseWindowStation(station);}
    } scope;
    auto skip=[](){fprintf(stderr,"Isolated native clipboard unavailable (Windows error %lu); no user clipboard was accessed.\n",GetLastError());return 77;};
    scope.station=CreateWindowStationW(nullptr,0,WINSTA_ALL_ACCESS,nullptr);if(!scope.station)return skip();
    if(!SetProcessWindowStation(scope.station))return skip();scope.changedStation=true;
    scope.desktop=CreateDesktopW(L"AldibasLicenseClipboard",nullptr,nullptr,0,GENERIC_ALL,nullptr);if(!scope.desktop || !SetThreadDesktop(scope.desktop))return skip();scope.changedDesktop=true;
    scope.owner=CreateWindowW(L"STATIC",L"",0,0,0,1,1,HWND_MESSAGE,nullptr,nullptr,nullptr);if(!scope.owner)return skip();
    const std::wstring expected=L"ねたろ・Apache License\r\n"+std::wstring(70000,L'著')+L"\r\n末尾";copyLicenseText(scope.owner,expected);
    require(OpenClipboard(scope.owner)!=FALSE,"native clipboard reopen");
    struct Close {~Close(){CloseClipboard();}} close;
    auto block=GetClipboardData(CF_UNICODETEXT);require(block && GlobalSize(block)>=(expected.size()+1)*2,"native clipboard format/size");
    auto* data=static_cast<const wchar_t*>(GlobalLock(block));require(data!=nullptr,"native clipboard read lock");
    const bool matches=std::wstring_view(data,expected.size())==expected && data[expected.size()]==L'\0';GlobalUnlock(block);require(matches,"native clipboard Unicode/terminator");
    puts("Private window-station native CF_UNICODETEXT readback passed.");return 0;
}
int wmain(int argc,wchar_t** argv){try{if(argc==2 && std::wstring_view(argv[1])==L"--clipboard")clipboard();else if(argc==2 && std::wstring_view(argv[1])==L"--native")return nativeClipboard();else if(argc==2)catalog(argv[1]);else return 2;return 0;}catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());return 1;}}
