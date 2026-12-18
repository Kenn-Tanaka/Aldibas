#include "SvgImport.h"
#include "ProcessMemory.h"
#include "core/BackgroundJob.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <memory>
#include <resvg.h>
#include <string_view>
#include <windows.h>

namespace aldibas {
namespace {
constexpr std::wstring_view WorkerArgument=L"--aldibas-svg-worker";
constexpr size_t WorkerMemoryLimit=size_t{768}*1024*1024;
constexpr ULONGLONG WorkerTimeoutMs=120000;
enum WorkerResult { Rendered=0, WorkerFailed=1, IncompleteInput=103, IncompleteRender=104 };
struct Transfer {
    uint32_t length{},width{},height{},complete{},diagnosticLength{},parseCode{};
    char diagnostics[32*1024]{};
};
struct Handle {
    HANDLE value{};
    ~Handle() { if(value) CloseHandle(value); }
};
struct View {
    void* data{};
    ~View() { if(data) UnmapViewOfFile(data); }
};

size_t pixelBytes(uint32_t width,uint32_t height) {
    if(!width || !height || width>SvgMaxEdge || height>SvgMaxEdge) return 0;
    return size_t(width)*height*4;
}

WorkerResult renderTransfer(HANDLE mapping,size_t size) {
    if(size<=sizeof(Transfer) || size>sizeof(Transfer)+SvgMaxBytes+pixelBytes(SvgMaxEdge,SvgMaxEdge))
        return WorkerFailed;
    const View view{MapViewOfFile(mapping,FILE_MAP_WRITE,0,0,size)};
    if(!view.data) return WorkerFailed;
    auto& header=*static_cast<Transfer*>(view.data);
    const auto imageBytes=pixelBytes(header.width,header.height);
    if(!header.length || header.length>SvgMaxBytes || !imageBytes || header.complete ||
        size!=sizeof(Transfer)+header.length+imageBytes) return WorkerFailed;

    auto* bytes=reinterpret_cast<uint8_t*>(&header+1);
    SvgSource source;
    source.bytes.assign(bytes,bytes+header.length);
    validateSvg(source);
    if(!source.extended || !resvg_init_strict_diagnostics()) return WorkerFailed;
    struct CopyDiagnostics {
        Transfer& header;
        ~CopyDiagnostics() {
            header.diagnosticLength=uint32_t(resvg_copy_diagnostics(header.diagnostics,sizeof(header.diagnostics)));
        }
    } diagnostics{header};
    const std::unique_ptr<resvg_options,decltype(&resvg_options_destroy)>
        options(resvg_options_create(),resvg_options_destroy);
    if(!options) return WorkerFailed;
    resvg_options_load_system_fonts(options.get());
    resvg_options_set_font_family(options.get(),"Meiryo");
    resvg_options_set_sans_serif_family(options.get(),"Meiryo");
    resvg_render_tree* raw{};
    const int parseCode=resvg_parse_tree_from_data(reinterpret_cast<const char*>(source.bytes.data()),source.bytes.size(),
        options.get(),&raw);
    if(parseCode) {
        header.parseCode=uint32_t(parseCode);
        return IncompleteInput;
    }
    const std::unique_ptr<resvg_render_tree,decltype(&resvg_tree_destroy)> tree(raw,resvg_tree_destroy);
    if(resvg_strict_diagnostics_failed()) return IncompleteInput;
    const auto original=resvg_get_image_size(tree.get());
    if(!std::isfinite(original.width) || !std::isfinite(original.height) ||
        original.width<=0 || original.height<=0) return IncompleteInput;
    auto transform=resvg_transform_identity();
    transform.a=header.width/original.width;
    transform.d=header.height/original.height;
    if(!std::isfinite(transform.a) || !std::isfinite(transform.d)) return IncompleteRender;
    auto* pixels=bytes+header.length;
    resvg_render(tree.get(),transform,header.width,header.height,reinterpret_cast<char*>(pixels));
    if(resvg_strict_diagnostics_failed()) return IncompleteRender;
    header.complete=1;
    return Rendered;
}

DWORD runProcess(HANDLE mapping,size_t size,std::stop_token stop) {
    const Handle job{CreateJobObjectW(nullptr,nullptr)};
    if(!job.value) throw std::runtime_error("SVGの描画ジョブを作成できません。");
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE|JOB_OBJECT_LIMIT_PROCESS_MEMORY;
    limits.ProcessMemoryLimit=WorkerMemoryLimit;
    if(!SetInformationJobObject(job.value,JobObjectExtendedLimitInformation,&limits,sizeof(limits)))
        throw std::runtime_error("SVG描画のメモリ上限を設定できません。");

    SIZE_T storageSize{};
    InitializeProcThreadAttributeList(nullptr,2,0,&storageSize);
    std::vector<std::byte> storage(storageSize);
    const auto attributes=reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
    if(!InitializeProcThreadAttributeList(attributes,2,0,&storageSize))
        throw std::runtime_error("SVG描画プロセスを初期化できません。");
    struct AttributeScope {
        LPPROC_THREAD_ATTRIBUTE_LIST value;
        ~AttributeScope() { DeleteProcThreadAttributeList(value); }
    } guard{attributes};
    auto jobHandle=job.value;
    if(!UpdateProcThreadAttribute(attributes,0,PROC_THREAD_ATTRIBUTE_JOB_LIST,&jobHandle,sizeof(jobHandle),nullptr,nullptr) ||
        !UpdateProcThreadAttribute(attributes,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,&mapping,sizeof(mapping),nullptr,nullptr))
        throw std::runtime_error("SVG描画用のプロセス属性を設定できません。");

    wchar_t path[32768]{};
    const auto length=GetModuleFileNameW(nullptr,path,32768);
    if(!length || length>=32768) throw std::runtime_error("SVG描画用の実行ファイルを特定できません。");
    std::wstring cmd=L"\""+std::wstring(path,length)+L"\" "+std::wstring(WorkerArgument)+L" "+
        std::to_wstring(reinterpret_cast<uintptr_t>(mapping))+L" "+std::to_wstring(size);
    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb=sizeof(startup);
    startup.lpAttributeList=attributes;
    PROCESS_INFORMATION process{};
    checkCancellation(stop);
    if(!CreateProcessW(path,cmd.data(),nullptr,nullptr,TRUE,EXTENDED_STARTUPINFO_PRESENT|CREATE_NO_WINDOW,
        nullptr,nullptr,&startup.StartupInfo,&process))
        throw std::runtime_error("SVG描画プロセスを起動できません。");
    const Handle child{process.hProcess},thread{process.hThread};
    const auto started=GetTickCount64();
    for(;;) {
        if(stop.stop_requested()) {
            if(TerminateJobObject(job.value,ERROR_CANCELLED))
                WaitForSingleObject(child.value,250);
            throw OperationCancelled{};
        }
        if(GetTickCount64()-started>=WorkerTimeoutMs) {
            if(TerminateJobObject(job.value,WAIT_TIMEOUT))
                WaitForSingleObject(child.value,250);
            throw std::runtime_error("SVGの描画が制限時間を超えました。寸法を小さくして再試行してください。");
        }
        const auto wait=WaitForSingleObject(child.value,25);
        if(wait==WAIT_OBJECT_0) break;
        if(wait!=WAIT_TIMEOUT) throw std::runtime_error("SVG描画プロセスの状態を取得できません。");
    }
    checkCancellation(stop);
    DWORD code{};
    if(!GetExitCodeProcess(child.value,&code))
        throw std::runtime_error("SVG描画プロセスの終了状態を取得できません。");
    return code;
}
}

std::optional<int> runSvgWorker(int argc,wchar_t** argv) noexcept {
    if(!argv || argc<2 || argv[1]!=WorkerArgument) return {};
    if(argc!=4) return 2;
    try {
        const auto mapping=reinterpret_cast<HANDLE>(std::stoull(argv[2]));
        return renderTransfer(mapping,std::stoull(argv[3]));
    } catch(...) {
        return WorkerFailed;
    }
}

PngImage renderExtendedSvg(const SvgSource& source,int width,int height,std::stop_token stop,std::string* warnings) {
    const auto imageBytes=pixelBytes(width,height);
    if(!imageBytes || source.bytes.empty() || source.bytes.size()>SvgMaxBytes)
        throw std::invalid_argument("SVGの描画寸法または入力サイズが不正です。");
    checkCancellation(stop);
    const auto size=sizeof(Transfer)+source.bytes.size()+imageBytes;
    checkProcessInputMemory(size+imageBytes);
    SECURITY_ATTRIBUTES inheritable{sizeof(inheritable),nullptr,TRUE};
    const Handle mapping{CreateFileMappingW(INVALID_HANDLE_VALUE,&inheritable,PAGE_READWRITE,0,
        static_cast<DWORD>(size),nullptr)};
    if(!mapping.value) throw std::runtime_error("SVG描画の共有メモリを確保できません。");
    const View view{MapViewOfFile(mapping.value,FILE_MAP_WRITE,0,0,size)};
    if(!view.data) throw std::runtime_error("SVG描画の共有メモリを開けません。");
    auto& header=*static_cast<Transfer*>(view.data);
    header={uint32_t(source.bytes.size()),uint32_t(width),uint32_t(height),0};
    auto* data=reinterpret_cast<uint8_t*>(&header+1);
    std::memcpy(data,source.bytes.data(),source.bytes.size());
    const auto code=runProcess(mapping.value,size,stop);
    std::string details(header.diagnostics,std::min<size_t>(header.diagnosticLength,sizeof(header.diagnostics)));
    if(header.parseCode) details+="\nresvg の解析エラーコード: "+std::to_string(header.parseCode);
    if(code==IncompleteInput)
        throw SvgDiagnosticError("SVGの一部を解釈できないため、取り込めません。",std::move(details));
    if(code==IncompleteRender)
        throw SvgDiagnosticError("SVGの一部を描画できません。寸法やフィルター範囲を確認してください。",std::move(details));
    if(code!=Rendered)
        throw SvgDiagnosticError("SVGの描画を完了できません。寸法を小さくして再試行してください。",std::move(details));
    if(header.complete!=1) throw std::runtime_error("SVG描画の結果を取得できません。");
    PngImage output{ImageBuffer(width,height,8),true,{}};
    const auto* pixels=data+source.bytes.size();
    for(int y=0;y<height;++y) {
        checkCancellation(stop);
        auto* dest=output.buffer.row(y);
        for(int x=0;x<width;++x,pixels+=4,dest+=4) {
            const unsigned alpha=pixels[3];
            dest[3]=source.whiteBackground?255:pixels[3];
            for(int channel=0;channel<3;++channel) {
                const unsigned value=pixels[2-channel];
                const unsigned straight=alpha?std::min(255u,(value*255+alpha/2)/alpha):0;
                dest[channel]=uint8_t(source.whiteBackground?std::min(255u,value+255-alpha):straight);
            }
        }
    }
    if(warnings) *warnings=std::move(details);
    return output;
}
}
