#pragma once
#include "io/MonitorProfileChanges.h"
#include <format>
#include <stdexcept>

namespace aldibas::test {
// Only this newly created HKCU key is writable; real ICM keys are never changed.
struct ProfileRegistryFixture {
    HKEY base{};
    std::wstring path;
    DWORD sequence{};
    explicit ProfileRegistryFixture(bool createScopes=true) {
        GUID id{};if(FAILED(CoCreateGuid(&id)))throw std::runtime_error("test registry GUID");
        wchar_t text[40]{};StringFromGUID2(id,text,40);
        path=L"Software\\Aldibas.ProfileTest."+std::wstring(text);
        DWORD disposition{};
        const auto error=RegCreateKeyExW(HKEY_CURRENT_USER,path.c_str(),0,nullptr,0,KEY_READ|KEY_WRITE|DELETE,nullptr,&base,&disposition);
        if(error!=ERROR_SUCCESS || disposition!=REG_CREATED_NEW_KEY){
            if(base){RegCloseKey(base);base=nullptr;}
            throw std::runtime_error(std::format("create isolated test registry key: error={}, disposition={}",error,disposition));
        }
        try {if(createScopes){create(0);create(1);}}
        catch(...){cleanup();throw;}
    }
    ~ProfileRegistryFixture(){cleanup();}
    ProfileRegistryFixture(const ProfileRegistryFixture&)=delete;
    ProfileRegistryFixture& operator=(const ProfileRegistryFixture&)=delete;
    void cleanup(){if(base){RegCloseKey(base);base=nullptr;RegDeleteTreeW(HKEY_CURRENT_USER,path.c_str());RegDeleteKeyW(HKEY_CURRENT_USER,path.c_str());}}
    const wchar_t* name(int scope) const {return scope==0?L"User":L"System";}
    void create(int scope) {
        HKEY key{};
        if(RegCreateKeyExW(base,name(scope),0,nullptr,0,KEY_READ|KEY_WRITE|DELETE,nullptr,&key,nullptr)!=ERROR_SUCCESS)throw std::runtime_error("create test scope");
        RegCloseKey(key);
    }
    void write(int scope) {
        HKEY key{};if(RegOpenKeyExW(base,name(scope),0,KEY_SET_VALUE,&key)!=ERROR_SUCCESS)throw std::runtime_error("open test scope");
        ++sequence;const auto error=RegSetValueExW(key,L"TestAssignment",0,REG_DWORD,reinterpret_cast<const BYTE*>(&sequence),sizeof(sequence));RegCloseKey(key);
        if(error!=ERROR_SUCCESS)throw std::runtime_error("signal test profile assignment");
    }
    void erase(int scope){if(RegDeleteTreeW(base,name(scope))!=ERROR_SUCCESS)throw std::runtime_error("delete isolated test scope");}
    std::array<ProfileRegistryLocation,2> locations()const{return {{{HKEY_CURRENT_USER,path+L"\\User"},{HKEY_CURRENT_USER,path+L"\\System"}}};}
};
}
