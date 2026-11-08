#include "io/WicImageIO.h"
#include <fstream>
#include <cstdio>
#include <stdexcept>
using namespace aldibas;
void require(bool value,const char* message){if(!value)throw std::runtime_error(message);}
int wmain(int argc,wchar_t** argv) {
    try {
        if(argc!=3&&argc!=4)return 2;const bool mono=argc==4;check(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED),"COM");WicImageIO io;
        auto source=io.load(argv[1]);ImageDocument doc(source,argv[1]);doc.adjust({0,0,source.buffer.width,source.buffer.height},10,0);doc.undo();
        const auto revision=doc.revision();
        for(int dither=0;dither<3;++dither)for(bool keep:{false,true})for(bool gif:{false,true}) {
            IndexedOptions options;options.png8=true;options.dither=dither;options.transparency=keep;options.monochrome=mono;options.threshold=160;
            auto path=std::filesystem::path(argv[2])/(std::to_wstring(dither)+L"-"+std::to_wstring(keep)+(gif?L".gif":L".png"));
            io.save(path,doc.image(),false,{},1,{},options);
            require(doc.image().buffer.pixels==source.buffer.pixels && doc.image().icc==source.icc && doc.image().hasAlpha==source.hasAlpha && doc.revision()==revision && !doc.dirty() && !doc.canUndo() && doc.canRedo() && doc.path()==argv[1],"export changed original/history");
        }
        require(doc.redo() && doc.undo() && doc.image().buffer.pixels==source.buffer.pixels,"history damaged");
        auto broken=source;broken.icc={1,2,3};auto path=std::filesystem::path(argv[2])/L"broken.gif";
        {std::ofstream sentinel(path,std::ios::binary);sentinel<<"original";}
        bool rejected=false;try{IndexedOptions o;o.png8=true;o.monochrome=mono;io.save(path,broken,false,{},1,{},o);}catch(const std::runtime_error&){rejected=true;}
        require(rejected,"invalid ICC silently ignored");
        {std::ifstream file(path,std::ios::binary);std::string data{std::istreambuf_iterator<char>(file),{}};require(data=="original","failed export replaced original");}
        if(mono){path=std::filesystem::path(argv[2])/L"broken.png";{std::ofstream sentinel(path,std::ios::binary);sentinel<<"original";}bool failed=false;try{IndexedOptions o;o.png8=true;o.monochrome=true;io.save(path,broken,false,{},1,{},o);}catch(const std::runtime_error&){failed=true;}std::ifstream file(path,std::ios::binary);std::string data{std::istreambuf_iterator<char>(file),{}};require(failed&&data=="original","invalid PNG ICC changed output");}
        for(auto& item:std::filesystem::directory_iterator(argv[2]))require(item.path().extension()!=L".tmp","temporary file leaked");
        CoUninitialize();return 0;
    }catch(const std::exception& ex){std::fprintf(stderr,"%s\n",ex.what());return 1;}
}
