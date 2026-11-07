#include "DocumentTabStore.h"
#include <algorithm>
#include <stdexcept>
namespace aldibas {
#ifdef ALDIBAS_TEST_TAB_STORE_FAILURE
void testDocumentTabAppend(int stage);
#endif
std::optional<size_t> DocumentTabStore::find(uint64_t id)const{
    for(size_t i=0;i<records_.size();++i)if(records_[i]->state.id==id)return i;return {};
}
std::vector<const ImageDocument*> DocumentTabStore::inactive()const{
    std::vector<const ImageDocument*> docs;docs.reserve(records_.empty()?0:records_.size()-1);
    for(size_t i=0;i<records_.size();++i)if(i!=active_)docs.push_back(&records_[i]->document);
    return docs;
}
void DocumentTabStore::setHistoryLimit(size_t bytes){for(auto& record:records_)record->document.setHistoryLimit(bytes);}
void DocumentTabStore::reserveAppend(){
    if(records_.size()<records_.capacity())return;
    const auto size=records_.size(),limit=records_.max_size();
    if(size==limit)throw std::length_error("タブ数が上限を超えています。");
    records_.reserve(size>limit/2?limit:std::max(size_t(1),size*2));
}
void DocumentTabStore::append(ImageDocument next){
#ifdef ALDIBAS_TEST_TAB_STORE_FAILURE
    testDocumentTabAppend(0);
#endif
    auto record=std::make_unique<Record>(nextId_,std::move(next));
#ifdef ALDIBAS_TEST_TAB_STORE_FAILURE
    testDocumentTabAppend(1);
#endif
    records_.push_back(std::move(record));++nextId_;active_=records_.size()-1;
}
void DocumentTabStore::select(size_t index){(void)records_.at(index);active_=index;}
void DocumentTabStore::closeCurrent(){
    if(records_.empty())throw std::logic_error("閉じる文書がありません。");
    const auto old=active_;records_.erase(records_.begin()+old);
    active_=records_.empty()?0:std::min(old,records_.size()-1);
}
}
