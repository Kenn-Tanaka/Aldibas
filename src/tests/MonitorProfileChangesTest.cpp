#include "io/WicImageIO.h"
#include "ProfileRegistryFixture.h"
#include <cstdio>

using namespace aldibas;
namespace {
void require(bool value,const char* text){if(!value)throw std::runtime_error(text);}
std::uint64_t wait(MonitorProfileChanges& changes,std::uint64_t before) {
    const auto end=GetTickCount64()+2000;
    do {const auto value=changes.poll();if(value>before)return value;Sleep(1);}while(GetTickCount64()<end);
    throw std::runtime_error("registry notification timeout");
}
}
int main() {
    if(FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;
    try {
        test::ProfileRegistryFixture registry(false);
        auto changes=std::make_shared<MonitorProfileChanges>(registry.locations());
        auto status=changes->status();require(status[0].active && status[0].ancestor && status[1].active && status[1].ancestor,"missing scopes were not watched via parent");
        auto generation=changes->poll();require(generation==0,"spurious initial change");
        registry.create(0);registry.create(1);generation=wait(*changes,generation);
        status=changes->status();require(status[0].active && !status[0].ancestor && status[1].active && !status[1].ancestor,"scope creation did not narrow watches");
        for(int i=0;i<20;++i){registry.write(i%2);generation=wait(*changes,generation);require(changes->poll()==generation,"notification was not consumed/rearmed");}
        registry.erase(0);generation=wait(*changes,generation);require(changes->status()[0].ancestor,"scope deletion did not use parent");
        registry.create(0);generation=wait(*changes,generation);require(!changes->status()[0].ancestor,"recreated scope not watched");
        registry.write(1);generation=wait(*changes,generation);
        int loads{};MonitorProfile selected{{1,2,3},{},MonitorProfileStatus::Ready};bool fail{};
        WicImageIO io([&](HMONITOR){++loads;if(fail)throw std::runtime_error("injected profile reload failure");return selected;},changes);
        const auto original=io.screenProfile(GetDesktopWindow());
        // Synchronize notifications created before this IO's first snapshot.
        require(!io.pollScreenProfileChanges(),"unchanged initial profile was reported changed");
        const int quietLoads=loads;
        for(int i=0;i<1000;++i)require(!io.pollScreenProfileChanges(),"quiet watcher reported a change");
        require(loads==quietLoads,"quiet polling reloaded profiles");
        registry.write(0);generation=wait(*changes,generation);require(!io.pollScreenProfileChanges(),"unrelated registry change redrew identical ICC");
        selected.icc={4,5,6};registry.write(1);generation=wait(*changes,generation);require(io.pollScreenProfileChanges(),"system-scope ICC change was lost");
        require(io.screenProfile(GetDesktopWindow())->icc==selected.icc && original->icc==std::vector<BYTE>({1,2,3}),"snapshot replacement/lifetime");
        fail=true;selected.icc={7,8,9};registry.write(0);generation=wait(*changes,generation);
        bool rejected{};try{io.pollScreenProfileChanges();}catch(const std::exception&){rejected=true;}
        require(rejected && io.screenProfile(GetDesktopWindow())->icc==std::vector<BYTE>({4,5,6}),"reload failure partially changed cache");
        fail=false;require(io.pollScreenProfileChanges() && io.screenProfile(GetDesktopWindow())->icc==selected.icc,"reload failure was not retried");
        selected={};registry.write(0);generation=wait(*changes,generation);require(io.pollScreenProfileChanges() && io.screenProfile(GetDesktopWindow())->icc.empty(),"no-profile fallback change lost");
        auto invalid=registry.locations();invalid[0].root=reinterpret_cast<HKEY>(UINT_PTR(1));
        MonitorProfileChanges partial(invalid);require(!partial.status()[0].active && partial.status()[0].error!=ERROR_SUCCESS && partial.status()[1].active,"unavailable watch disabled good scope");
        auto partialGeneration=partial.poll();registry.write(1);wait(partial,partialGeneration);
        DWORD before{},after{};GetProcessHandleCount(GetCurrentProcess(),&before);
        for(int i=0;i<100;++i){MonitorProfileChanges repeated(registry.locations());require(repeated.status()[0].active && repeated.status()[1].active,"repeated watch failed");}
        GetProcessHandleCount(GetCurrentProcess(),&after);require(after<=before+2,"registry/event handles leaked");
        MonitorProfileChanges real;const auto actual=real.status();
        printf("Read-only production watches: user active=%d ancestor=%d error=%ld; system active=%d ancestor=%d error=%ld\n",actual[0].active,actual[0].ancestor,actual[0].error,actual[1].active,actual[1].ancestor,actual[1].error);
        puts("Both scopes, repeated/quiet changes, missing/deleted/recreated keys, partial failure, cache rollback and handle cleanup passed.");
        CoUninitialize();return 0;
    }catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());CoUninitialize();return 1;}
}
