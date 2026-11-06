#include "MonitorProfileChanges.h"
#include <utility>

namespace aldibas {
MonitorProfileChanges::MonitorProfileChanges():MonitorProfileChanges({{
    {HKEY_CURRENT_USER,L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\ICM\\ProfileAssociations\\Display\\{4d36e96e-e325-11ce-bfc1-08002be10318}"},
    {HKEY_LOCAL_MACHINE,L"SYSTEM\\CurrentControlSet\\Control\\Class\\{4d36e96e-e325-11ce-bfc1-08002be10318}"}
}}){}
MonitorProfileChanges::MonitorProfileChanges(std::array<ProfileRegistryLocation,2> locations) {
    // Finish potentially throwing string moves before acquiring kernel handles.
    for(size_t i=0;i<watches_.size();++i) watches_[i].location=std::move(locations[i]);
    try { for(auto& watch:watches_) watch.arm(); }
    catch(...) { for(auto& watch:watches_) watch.close();throw; }
}
MonitorProfileChanges::~MonitorProfileChanges(){for(auto& watch:watches_)watch.close();}
void MonitorProfileChanges::Watch::close() {
    if(key){RegCloseKey(key);key=nullptr;}
    if(event){CloseHandle(event);event=nullptr;}
    status.active=false;
}
void MonitorProfileChanges::Watch::arm() {
    // Called only after the previous notification completed, or after failure.
    if(key){RegCloseKey(key);key=nullptr;}
    status={};retryAt=GetTickCount64()+5000;
    if(!event)event=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    if(!event){status.error=LSTATUS(GetLastError());return;}
    ResetEvent(event);
    auto path=location.path;
    for(;;) {
        status.error=RegOpenKeyExW(location.root,path.c_str(),0,KEY_NOTIFY,&key);
        if(status.error==ERROR_SUCCESS)break;
        // An absent association tree can be created later. Watch its nearest
        // existing ancestor, never create it and never request write access.
        if((status.error!=ERROR_FILE_NOT_FOUND && status.error!=ERROR_PATH_NOT_FOUND) || path.empty())return;
        const auto slash=path.find_last_of(L'\\');
        path=slash==std::wstring::npos?L"":path.substr(0,slash);
    }
    status.ancestor=path!=location.path;
    status.error=RegNotifyChangeKeyValue(key,TRUE,REG_NOTIFY_CHANGE_NAME|REG_NOTIFY_CHANGE_LAST_SET|REG_NOTIFY_THREAD_AGNOSTIC,event,TRUE);
    if(status.error!=ERROR_SUCCESS){RegCloseKey(key);key=nullptr;return;}
    status.active=true;
}
bool MonitorProfileChanges::Watch::poll() {
    if(key && WaitForSingleObject(event,0)==WAIT_OBJECT_0){arm();return true;}
    if(GetTickCount64()>=retryAt && (!key || status.ancestor)) {
        // Retry unavailable watches and narrow ancestor watches after creation.
        // Close the old registration before establishing a new one.
        const bool wasActive=status.active;arm();
        return wasActive || status.active;
    }
    return false;
}
std::uint64_t MonitorProfileChanges::poll() {
    bool changed=false;
    for(auto& watch:watches_) changed=watch.poll() || changed;
    if(changed)++generation_;
    return generation_;
}
std::array<ProfileWatchStatus,2> MonitorProfileChanges::status() const {return {watches_[0].status,watches_[1].status};}
}
