#pragma once
#include <windows.h>
#include <filesystem>
#include <span>
#include <stop_token>
#include <vector>
#include <cstdint>
#include <array>
#include <memory>
#include <thread>
#include "core/ImageDocument.h"
#include "OwnedTemporaryFile.h"
namespace aldibas {
struct BatchExportSource {uint64_t id{};std::filesystem::path input;bool selected{true};};
struct BatchExportItem {uint64_t id{};std::filesystem::path output;};
struct BatchExportPlan {
    std::filesystem::path directory;
    std::vector<BatchExportItem> items;
    std::vector<std::filesystem::path> protectedInputs; // Includes excluded tabs.
};
BatchExportPlan planBatchJpegExport(const std::filesystem::path& directory,std::span<const BatchExportSource> sources,std::stop_token stop = {});
// Owns an exclusively writable temporary file. No image/document state is owned.
// The borrowed handle must not be closed. Commit is a no-replace rename of this handle.
class BatchExportFile {
public:
    BatchExportFile(const BatchExportPlan& plan,size_t index);
    ~BatchExportFile();
    BatchExportFile(const BatchExportFile&)=delete;
    BatchExportFile& operator=(const BatchExportFile&)=delete;
    HANDLE handle() const {return file_->handle();}
    const std::filesystem::path& temporaryPath() const {return file_->path();}
    void commit(std::stop_token stop = {});
private:
    std::unique_ptr<OwnedTemporaryFile> file_;
    std::filesystem::path output_;
    std::vector<std::filesystem::path> inputs_;
};
enum class BatchExportStatus {Pending,Running,Success,Failure,Cancelled,NotProcessed};
struct BatchExportResult {uint64_t id{};std::filesystem::path output;BatchExportStatus status{BatchExportStatus::Pending};std::array<char,512> error{};};
struct BatchExportSnapshot {std::vector<BatchExportResult> results;bool finished{};};
struct BatchExportImage {uint64_t id{};const PngImage* image{};};
// Images are borrowed and must stay immutable until the job is destroyed (which joins).
// Construct, optionally cancel, then start once; all owner-side methods except requestStop
// and snapshot/finished are called on the owning UI thread.
class BatchExportJob {
public:
    BatchExportJob(BatchExportPlan plan,std::span<const BatchExportImage> images,const JpegOptions& options);
    ~BatchExportJob();
    BatchExportJob(const BatchExportJob&)=delete;
    BatchExportJob& operator=(const BatchExportJob&)=delete;
    void start();
    void requestStop() noexcept;
    bool finished() const noexcept;
    BatchExportSnapshot snapshot() const;
private:
    struct State;
    std::shared_ptr<State> state_;
    BatchExportPlan plan_;
    std::vector<const PngImage*> images_;
    JpegOptions options_;
    std::stop_source stop_;
    std::jthread worker_;
    bool started_{};
};
}
