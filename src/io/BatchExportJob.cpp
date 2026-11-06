#include "BatchExport.h"
#include "WicImageIO.h"
#include "core/BackgroundJob.h"
#include <atomic>
#include <algorithm>
#include <mutex>
#include <set>
#include <cstring>
namespace aldibas {
struct BatchExportJob::State {
    mutable std::mutex mutex;
    std::vector<BatchExportResult> results;
    std::atomic_bool done{};
    void update(size_t index,BatchExportStatus status,const char* error=""){
        std::lock_guard lock(mutex);auto& item=results[index];item.status=status;
        const auto length=std::min(std::strlen(error),item.error.size()-1);std::memcpy(item.error.data(),error,length);item.error[length]=0;
    }
};
BatchExportJob::BatchExportJob(BatchExportPlan plan,std::span<const BatchExportImage> images,const JpegOptions& options):state_(std::make_shared<State>()),plan_(std::move(plan)),options_(options){
    if(plan_.items.empty()||options.quality<1||options.quality>100||options.sampling<0||options.sampling>2)throw std::invalid_argument("一括JPEGの対象と設定が不正です。");
    std::set<uint64_t> ids;for(const auto& image:images)if(!image.id||!image.image||!ids.insert(image.id).second)throw std::invalid_argument("書き出し元の文書IDが不正です。");
    ids.clear();images_.reserve(plan_.items.size());state_->results.reserve(plan_.items.size());
    for(const auto& item:plan_.items){if(!item.id||!ids.insert(item.id).second)throw std::invalid_argument("出力計画の文書IDが不正です。");auto found=std::find_if(images.begin(),images.end(),[&](const auto& image){return image.id==item.id;});if(found==images.end())throw std::invalid_argument("出力計画に対応する画像がありません。");images_.push_back(found->image);state_->results.push_back({item.id,item.output});}
}
BatchExportJob::~BatchExportJob(){requestStop();if(worker_.joinable())worker_.join();}
void BatchExportJob::requestStop() noexcept {stop_.request_stop();}
bool BatchExportJob::finished() const noexcept {return state_->done.load();}
BatchExportSnapshot BatchExportJob::snapshot() const {std::lock_guard lock(state_->mutex);return {state_->results,state_->done.load()};}
void BatchExportJob::start(){
    if(started_)throw std::logic_error("一括書き出しはすでに開始しています。");started_=true;
    worker_=std::jthread([state=state_,plan=std::move(plan_),images=std::move(images_),options=options_,stop=stop_.get_token()]{
        for(size_t i=0;i<plan.items.size();++i){
            if(stop.stop_requested())break;
            state->update(i,BatchExportStatus::Running);
            try{BatchExportFile file(plan,i);encodeJpegHandle(file.handle(),*images[i],options);file.commit(stop);state->update(i,BatchExportStatus::Success);}
            catch(const OperationCancelled&){state->update(i,BatchExportStatus::Cancelled,"中止しました。未確定の出力は削除しました。");}
            catch(const std::bad_alloc&){state->update(i,BatchExportStatus::Failure,"JPEG処理用のメモリを確保できません。");}
            catch(const std::exception& e){state->update(i,BatchExportStatus::Failure,e.what());}
            catch(...){state->update(i,BatchExportStatus::Failure,"JPEG書き出しを完了できません。");}
        }
        {std::lock_guard lock(state->mutex);for(auto& result:state->results)if(result.status==BatchExportStatus::Pending)result.status=BatchExportStatus::NotProcessed;}
        state->done.store(true);
    });
}
}
