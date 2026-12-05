#include "SvgImport.h"
#include "ProcessMemory.h"
#include "WicImageIO.h"
#include "core/BackgroundJob.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <d2d1_3.h>
#include <d3d11.h>
#include <fstream>
#include <locale>
#include <sstream>
#include <string_view>
#ifdef ALDIBAS_RESVG_TRIAL
#include <unordered_map>
#endif
#include <xmllite.h>

namespace aldibas {
namespace {
using namespace std::literals;
constexpr auto Namespace=L"http://www.w3.org/2000/svg"sv;

bool listed(std::wstring_view words,std::wstring_view word) {
    if(word.empty() || word.find(L' ')!=word.npos) return false;
    for(size_t pos=0;(pos=words.find(word,pos))!=words.npos;++pos)
        if((pos==0 || words[pos-1]==L' ') &&
            (pos+word.size()==words.size() || words[pos+word.size()]==L' ')) return true;
    return false;
}

double sizeInPixels(std::wstring_view input) {
    std::wistringstream stream{std::wstring(input)};
    stream.imbue(std::locale::classic());
    double value{};
    std::wstring unit,extra;
    if(!(stream>>value) || !std::isfinite(value) || value<=0) return 0;
    stream>>unit>>extra;
    if(!extra.empty()) return 0;
    if(unit.empty() || unit==L"px") return value;
    if(unit==L"in") return value*96;
    if(unit==L"cm") return value*96/2.54;
    if(unit==L"mm") return value*96/25.4;
    if(unit==L"pt") return value*96/72;
    if(unit==L"pc") return value*16;
    return 0;
}

ComPtr<IStream> svgStream(const SvgSource& source) {
    ComPtr<IStream> stream;
    check(CreateStreamOnHGlobal(nullptr,TRUE,&stream),"SVGの入力ストリームを作成できません。");
    ULONG written{};
    check(stream->Write(source.bytes.data(),ULONG(source.bytes.size()),&written),"SVGを転送できません。");
    if(written!=source.bytes.size()) throw std::runtime_error("SVGを最後まで転送できません。");
    check(stream->Seek({},STREAM_SEEK_SET,nullptr),"SVG入力の先頭へ移動できません。");
    return stream;
}

std::string diagnosticText(std::wstring_view value) {
    if(value.size()>120) value=value.substr(0,120);
    const int size=WideCharToMultiByte(CP_UTF8,0,value.data(),int(value.size()),nullptr,0,nullptr,nullptr);
    std::string text(size,'\0');
    if(size) WideCharToMultiByte(CP_UTF8,0,value.data(),int(value.size()),text.data(),size,nullptr,nullptr);
    for(auto& character:text) if(character=='\n' || character=='\r' || character=='\t') character=' ';
    return text;
}

struct SvgLocation {
    UINT line{},column{};
    std::string element,id;
};

SvgLocation svgLocation(IXmlReader& xml,std::wstring_view element={}) {
    SvgLocation location;
    xml.GetLineNumber(&location.line);
    xml.GetLinePosition(&location.column);
    location.element=diagnosticText(element);
    if(!element.empty() && xml.MoveToAttributeByName(L"id",nullptr)==S_OK) {
        const wchar_t* value{};
        if(xml.GetValue(&value,nullptr)==S_OK) location.id=diagnosticText(value);
        xml.MoveToElement();
    }
    return location;
}

class SvgInputReport {
public:
    void add(const char* message,const SvgLocation& location,std::wstring_view field={}) {
        if(!summary_) summary_=message;
        if(count_++>=100) return;
        text_+=location.line?"行 "+std::to_string(location.line)+"、列 "+std::to_string(location.column):
            "位置不明";
        if(!location.element.empty()) text_+="  <"+location.element+">";
        if(!location.id.empty()) text_+="  ID="+location.id;
        if(!field.empty()) text_+="  属性・参照="+diagnosticText(field);
        text_+="\r\n  ";
        text_+=message;
        text_+="\r\n";
    }
    void finish() {
        if(count_>100) text_+="\r\nほか "+std::to_string(count_-100)+" 件の診断を省略しました。";
    }
    void raise(SvgInputReport* additional=nullptr) {
        if(additional && additional->summary_) {
            if(!summary_) summary_=additional->summary_;
            additional->finish();
        }
        if(!summary_) return;
        finish();
        if(additional && additional->summary_) text_+="\r\n"+additional->text_;
        throw SvgDiagnosticError(summary_,std::move(text_));
    }
private:
    const char* summary_{};
    size_t count_{};
    std::string text_;
};

#ifdef ALDIBAS_RESVG_TRIAL
std::wstring_view trim(std::wstring_view value) {
    const auto start=value.find_first_not_of(L" \t\r\n");
    if(start==value.npos) return {};
    return value.substr(start,value.find_last_not_of(L" \t\r\n")-start+1);
}

bool supportedRootStyle(std::wstring_view style,bool& whiteBackground) {
    while(!style.empty()) {
        const auto semicolon=style.find(L';');
        const auto declaration=trim(style.substr(0,semicolon));
        if(!declaration.empty()) {
            const auto colon=declaration.find(L':');
            if(colon==declaration.npos) return false;
            const auto property=trim(declaration.substr(0,colon));
            const auto value=trim(declaration.substr(colon+1));
            if(value.empty() || value.find_first_of(L"@\\{}:/")!=value.npos) return false;
            if(property==L"background-color") {
                if(value!=L"#ffffff" && value!=L"white") return false;
                whiteBackground=true;
            } else if(property==L"font-family") {
                if(value.find_first_of(L"()")!=value.npos) return false;
            } else if(property==L"color") {
                if(value.find_first_not_of(L"rgb0123456789abcdef#.,% ()+-")!=value.npos) return false;
            } else return false;
        }
        if(semicolon==style.npos) break;
        style.remove_prefix(semicolon+1);
    }
    return true;
}

std::wstring_view referenceTargets(std::wstring_view field) {
    if(field==L"fill" || field==L"stroke") return L"linearGradient radialGradient";
    if(field==L"clip-path") return L"clipPath";
    if(field==L"filter") return L"filter";
    if(field==L"marker-start" || field==L"marker-end") return L"marker";
    return {};
}

bool supportedChild(std::wstring_view parent,std::wstring_view child) {
    if(parent==L"title" || parent==L"desc") return false;
    if(child==L"title" || child==L"desc") return true;
    if(child==L"tspan") return parent==L"text" || parent==L"tspan";
    if(child==L"stop") return parent==L"linearGradient" || parent==L"radialGradient";
    if(child==L"feDropShadow") return parent==L"filter";
    if(listed(L"svg g defs",parent)) return true;
    if(parent==L"marker") return listed(L"g path rect circle ellipse line polygon polyline text",child);
    if(parent==L"clipPath") return listed(L"path rect circle ellipse polygon polyline text",child);
    return false;
}
#endif
}

void validateSvg(SvgSource& source) {
    auto stream=svgStream(source);
    ComPtr<IXmlReader> xml;
    check(CreateXmlReader(__uuidof(IXmlReader),reinterpret_cast<void**>(xml.GetAddressOf()),nullptr),
        "SVG用XMLリーダーを作成できません。");
    check(xml->SetProperty(XmlReaderProperty_DtdProcessing,DtdProcessing_Prohibit),"SVGのDTDを無効にできません。");
    check(xml->SetProperty(XmlReaderProperty_MaxElementDepth,64),"SVGの構造上限を設定できません。");
    check(xml->SetInput(stream.Get()),"SVGのXMLを開けません。");
    bool root=false;
    unsigned elements=0;
    bool insideClip=false;
    double viewWidth{},viewHeight{};
    SvgInputReport report;
#ifdef ALDIBAS_RESVG_TRIAL
    struct Reference { std::wstring id; std::wstring_view targets; SvgLocation position; };
    std::unordered_map<std::wstring,std::wstring> ids;
    std::vector<Reference> references;
    std::vector<std::wstring> parents;
    SvgInputReport extendedReport;
#endif
    while(true) {
        XmlNodeType node{};
        const auto result=xml->Read(&node);
        if(result==S_FALSE) break;
        if(FAILED(result)) {
            report.add("SVGのXMLが不正、またはDTD・構造上限により読み込めません。",svgLocation(*xml.Get()));
            break;
        }
        if(node==XmlNodeType_EndElement && insideClip) {
            const wchar_t* name{};
            check(xml->GetLocalName(&name,nullptr),"SVGのクリップ要素を確認できません。");
            if(std::wstring_view(name)==L"clipPath") insideClip=false;
        }
        if(node==XmlNodeType_ProcessingInstruction)
            report.add("SVGの処理命令には対応していません。",svgLocation(*xml.Get()));
#ifdef ALDIBAS_RESVG_TRIAL
        if(node==XmlNodeType_Text || node==XmlNodeType_CDATA) {
            UINT textDepth{};
            const wchar_t* value{};
            check(xml->GetDepth(&textDepth),"SVGの文字の階層を取得できません。");
            check(xml->GetValue(&value,nullptr),"SVGの文字を取得できません。");
            if(!trim(value).empty() && (!textDepth || textDepth>parents.size() ||
                !listed(L"title desc text tspan",parents[textDepth-1])))
                extendedReport.add("SVGに対応外の要素や文字の配置があります。",svgLocation(*xml.Get()));
        }
#endif
        if(node!=XmlNodeType_Element) continue;
        if(++elements>20000) {
            report.add("SVGの要素数が上限を超えています。",svgLocation(*xml.Get()));
            break;
        }
        const wchar_t *name{},*uri{};
        xml->GetLocalName(&name,nullptr);
        xml->GetNamespaceUri(&uri,nullptr);
        const std::wstring element(name);
        const bool svgNamespace=std::wstring_view(uri)==Namespace;
        const auto location=svgLocation(*xml.Get(),element);
        const bool first=!root;
        if(!svgNamespace || (first && element!=L"svg"))
            report.add("SVGに未対応の要素があります。文字はパスへ変換してください。",location);
        if(!first && !listed(L"g defs path rect circle ellipse line polygon polyline linearGradient radialGradient stop clipPath title desc",element)) {
#ifdef ALDIBAS_RESVG_TRIAL
            if(listed(L"text tspan marker filter feDropShadow",element)) source.extended=true;
            else
#endif
            report.add("SVGに未対応の要素があります。文字はパスへ変換してください。",location);
        }
        root=true;
#ifdef ALDIBAS_RESVG_TRIAL
        UINT depth{};
        check(xml->GetDepth(&depth),"SVGの要素階層を取得できません。");
        parents.resize(depth);
        if(depth && !supportedChild(parents.back(),element))
            extendedReport.add("SVGに対応外の要素や文字の配置があります。",location);
        parents.push_back(element);
#endif
        if(element==L"clipPath") {
            if(insideClip) report.add("入れ子のクリップには対応していません。",location);
            insideClip=!xml->IsEmptyElement();
        }
        for(auto attr=xml->MoveToFirstAttribute();attr==S_OK;attr=xml->MoveToNextAttribute()) {
            const wchar_t *key{},*value{},*attributeUri{};
            xml->GetLocalName(&key,nullptr);
            xml->GetNamespaceUri(&attributeUri,nullptr);
            xml->GetValue(&value,nullptr);
            if(std::wstring_view(attributeUri)==L"http://www.w3.org/2000/xmlns/") continue;
            const std::wstring_view field(key),contents(value);
#ifdef ALDIBAS_RESVG_TRIAL
            if(field==L"id" && !contents.empty() && !ids.try_emplace(std::wstring(contents),element).second)
                extendedReport.add("SVGに重複したIDがあります。",location,field);
#endif
            if(*attributeUri) {
                report.add("SVGに未対応の属性があります。",location,field);
                continue;
            }
            if(!listed(
                L"id width height viewBox preserveAspectRatio x y x1 y1 x2 y2 cx cy r rx ry fx fy d points "
                L"transform gradientUnits gradientTransform spreadMethod offset clipPathUnits clip-path clip-rule "
                L"fill fill-rule fill-opacity stroke stroke-width stroke-opacity stroke-dasharray stroke-dashoffset "
                L"stroke-linecap stroke-linejoin stroke-miterlimit color opacity stop-color stop-opacity display visibility overflow",field)) {
#ifdef ALDIBAS_RESVG_TRIAL
                if(listed(L"font-family font-size font-weight text-anchor letter-spacing dy dx marker-end marker-start markerHeight markerWidth markerUnits orient refX refY filter filterUnits stdDeviation flood-color flood-opacity class",field) ||
                    field.starts_with(L"data-") || (field==L"style" && first && supportedRootStyle(contents,source.whiteBackground)))
                    source.extended=true;
                else
#endif
                report.add("SVGに未対応の属性があります。",location,field);
            }
            const bool paint=field==L"fill" || field==L"stroke" || field==L"clip-path" || field==L"filter" ||
                field==L"marker-start" || field==L"marker-end" || field==L"color" || field==L"flood-color";
            if(contents.find(L'(')!=contents.npos && paint) {
                const auto id=contents.starts_with(L"url(#") && contents.ends_with(L')')
                    ? contents.substr(5,contents.size()-6) : std::wstring_view{};
                const bool local=!id.empty() && id.find_first_not_of(
                    L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-.")==id.npos;
                const bool color=listed(L"fill stroke color flood-color",field) && (contents.starts_with(L"rgb(") || contents.starts_with(L"rgba("))
                    && contents.find_first_not_of(L"rgba0123456789.,% ()+-") == contents.npos;
                if((!local && !color) || (local && insideClip))
                    report.add("SVGの外部参照または入れ子の参照には対応していません。",location,field);
#ifdef ALDIBAS_RESVG_TRIAL
                if(local) {
                    references.push_back({std::wstring(id),referenceTargets(field),location});
                    if((field==L"marker-start" || field==L"marker-end") &&
                        std::find(parents.begin(),parents.end(),L"marker")!=parents.end())
                        extendedReport.add("SVGのマーカー内でマーカーを参照できません。",location,field);
                }
#endif
            }
            if(!first) continue;
            if(field==L"width") source.width=sizeInPixels(contents);
            if(field==L"height") source.height=sizeInPixels(contents);
            if(field==L"viewBox") {
                std::wstring numbers(contents);
                std::replace(numbers.begin(),numbers.end(),L',',L' ');
                std::wistringstream values(numbers);
                values.imbue(std::locale::classic());
                double x{},y{};
                std::wstring extra;
                if(!(values>>x>>y>>viewWidth>>viewHeight) || values>>extra ||
                    !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(viewWidth) ||
                    !std::isfinite(viewHeight) || viewWidth<=0 || viewHeight<=0)
                    report.add("SVGのviewBoxが不正です。",location,field);
            }
        }
        xml->MoveToElement();
    }
    if(!root) report.add("SVGのルート要素がありません。",{});
#ifdef ALDIBAS_RESVG_TRIAL
    if(source.extended) {
        for(const auto& [id,targets,position]:references) {
            const auto found=ids.find(id);
            if(found==ids.end() || !listed(targets,found->second))
                extendedReport.add("SVGに見つからない、または種類が違う参照先があります。",position,id);
        }
        report.raise(&extendedReport);
    }
#endif
    report.raise();
    if(viewWidth>0) {
        if(!source.width) source.width=source.height?source.height*viewWidth/viewHeight:viewWidth;
        if(!source.height) source.height=source.width*viewHeight/viewWidth;
    }
}

SvgSource readSvg(const std::filesystem::path& path) {
    std::ifstream file(path,std::ios::binary|std::ios::ate);
    const auto size=file.tellg();
    if(size<=0 || size>std::streamoff(SvgMaxBytes)) throw std::runtime_error("4 MiB以内のSVGを読み込んでください。");
    SvgSource source;
    source.bytes.resize(size_t(size));
    file.seekg(0);
    if(!file.read(reinterpret_cast<char*>(source.bytes.data()),std::streamsize(size)))
        throw std::runtime_error("SVGを読み込めません。");
    validateSvg(source);
    return source;
}

PngImage renderSvg(const SvgSource& source,int width,int height,std::stop_token stop,std::string* warnings) {
    if(warnings) warnings->clear();
    if(width<1 || height<1 || width>SvgMaxEdge || height>SvgMaxEdge)
        throw std::invalid_argument("SVGの出力寸法は各辺1～8192 pxです。");
#ifdef ALDIBAS_RESVG_TRIAL
    if(source.extended) return renderExtendedSvg(source,width,height,stop,warnings);
#endif
    checkProcessInputMemory(size_t(width)*height*12);
    checkCancellation(stop);
    ComPtr<ID3D11Device> d3d;
    check(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_WARP,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,
        nullptr,0,D3D11_SDK_VERSION,&d3d,nullptr,nullptr),"SVG用の描画デバイスを作成できません。");
    ComPtr<IDXGIDevice> dxgi;
    check(d3d.As(&dxgi),"SVG用のDXGIデバイスを取得できません。");
    ComPtr<ID2D1Device> device;
    check(D2D1CreateDevice(dxgi.Get(),nullptr,&device),"SVG用のDirect2Dデバイスを作成できません。");
    checkCancellation(stop);
    ComPtr<ID2D1DeviceContext> context;
    check(device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE,&context),"SVG描画を初期化できません。");
    ComPtr<ID2D1DeviceContext5> svgContext;
    check(context.As(&svgContext),"このWindowsではDirect2DのSVG描画を利用できません。");
    const float logicalWidth=float(source.width>0 && source.width<1e9?source.width:width);
    const float logicalHeight=float(source.height>0 && source.height<1e9?source.height:height);
    auto stream=svgStream(source);
    ComPtr<ID2D1SvgDocument> document;
    check(svgContext->CreateSvgDocument(stream.Get(),D2D1::SizeF(logicalWidth,logicalHeight),&document),
        "このSVGをDirect2Dで読み込めません。");
    checkCancellation(stop);
    const auto format=D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED);
    const auto size=D2D1::SizeU(width,height);
    ComPtr<ID2D1Bitmap1> target,readback;
    const auto drawable=D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET,format,96,96);
    check(context->CreateBitmap(size,nullptr,0,&drawable,&target),"SVGの描画面を確保できません。");
    context->SetTarget(target.Get());
    context->SetUnitMode(D2D1_UNIT_MODE_PIXELS);
    context->SetTransform(D2D1::Matrix3x2F::Scale(width/logicalWidth,height/logicalHeight));
    context->BeginDraw();
    context->Clear(D2D1::ColorF(0,0,0,0));
    svgContext->DrawSvgDocument(document.Get());
    check(context->EndDraw(),"SVGの描画を完了できません。");
    context->SetTarget(nullptr);
    checkCancellation(stop);
    const auto readable=D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_CPU_READ|D2D1_BITMAP_OPTIONS_CANNOT_DRAW,format,96,96);
    check(context->CreateBitmap(size,nullptr,0,&readable,&readback),"SVGの画素取得面を確保できません。");
    check(readback->CopyFromBitmap(nullptr,target.Get(),nullptr),"SVGの画素を取得できません。");
    D2D1_MAPPED_RECT mapped{};
    check(readback->Map(D2D1_MAP_OPTIONS_READ,&mapped),"SVGの画素を読み込めません。");
    struct Unmap { ID2D1Bitmap1* bitmap; ~Unmap(){bitmap->Unmap();} } unmap{readback.Get()};
    PngImage image{ImageBuffer(width,height,8),true,{}};
    for(int y=0;y<height;++y) {
        checkCancellation(stop);
        const auto* input=mapped.bits+size_t(y)*mapped.pitch;
        auto* output=image.buffer.row(y);
        for(int x=0;x<width;++x,input+=4,output+=4) {
            const unsigned alpha=input[3];
            output[3]=input[3];
            for(int c=0;c<3;++c) output[c]=alpha?uint8_t(std::min(255u,(input[c]*255u+alpha/2)/alpha)):0;
        }
    }
    return image;
}

PngImage removeSvgBackground(const PngImage& source,int x,int y,int tolerance,std::stop_token stop) {
    const auto& image=source.buffer;
    if(image.depth!=8 || x<0 || x>=image.width || y<0 || y>=image.height || tolerance<0 || tolerance>100)
        throw std::invalid_argument("背景のクリック位置または許容差が不正です。");
    const auto* sample=image.row(y)+4*x;
    if(!sample[3]) throw std::invalid_argument("色が塗られている背景を選んでください。");
    checkCancellation(stop);
    checkProcessInputMemory(image.pixels.size()*2);
    PngImage result=source;
    std::vector<uint32_t> pending;
    const int threshold=(tolerance*255+50)/100;
    const auto push=[&](int px,int py) {
        auto* pixel=result.buffer.row(py)+4*px;
        if(!pixel[3]) return;
        for(int c=0;c<4;++c) if(std::abs(int(pixel[c])-int(sample[c]))>threshold) return;
        if(pending.size()>=8u*1024*1024) throw std::length_error("背景選択の作業メモリ上限を超えました。");
        pixel[3]=0;
        pending.push_back(uint32_t(py*image.width+px));
    };
    push(x,y);
    while(!pending.empty()) {
        checkCancellation(stop);
        const auto index=pending.back();
        pending.pop_back();
        const auto px=int(index%image.width),py=int(index/image.width);
        if(px>0) push(px-1,py);
        if(px+1<image.width) push(px+1,py);
        if(py>0) push(px,py-1);
        if(py+1<image.height) push(px,py+1);
    }
    return result;
}
}
