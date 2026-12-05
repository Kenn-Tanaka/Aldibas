#pragma once
#include "core/ImageDocument.h"
#include <filesystem>
#include <stop_token>
#include <stdexcept>
#include <string>
#include <utility>

namespace aldibas {
inline constexpr int SvgMaxEdge=8192;
inline constexpr size_t SvgMaxBytes=4*1024*1024;
class SvgDiagnosticError : public std::runtime_error {
public:
    SvgDiagnosticError(const char* summary,std::string details)
        :std::runtime_error(summary),details_(std::move(details)) {}
    const std::string& details() const noexcept { return details_; }
private:
    std::string details_;
};
struct SvgSource {
    std::vector<uint8_t> bytes;
    double width{},height{};
#ifdef ALDIBAS_RESVG_TRIAL
    bool extended{},whiteBackground{};
#endif
};
#ifdef ALDIBAS_RESVG_TRIAL
void validateSvg(SvgSource&);
PngImage renderExtendedSvg(const SvgSource&,int width,int height,std::stop_token,std::string* warnings);
std::optional<int> runSvgWorker(int argc,wchar_t** argv) noexcept;
#endif
SvgSource readSvg(const std::filesystem::path& path);
PngImage renderSvg(const SvgSource&,int width,int height,std::stop_token stop={},std::string* warnings=nullptr);
PngImage removeSvgBackground(const PngImage&,int x,int y,int tolerance,std::stop_token stop={});
}
