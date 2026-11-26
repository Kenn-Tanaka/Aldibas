#pragma once
#include "gfx/Canvas.h"
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace aldibas {
struct DocumentTabState {uint64_t id{};View view;SelectionMask selection;bool fit{true};bool savedElsewhere{};std::string lastSaveOutputKey;};
// Each record owns one document and its state at a stable address. References
// survive append and selection; closing that record ends its lifetime.
class DocumentTabStore {
public:
    ImageDocument* current(){return records_.empty()?nullptr:&records_[active_]->document;}
    const ImageDocument* current()const{return records_.empty()?nullptr:&records_[active_]->document;}
    size_t size()const{return records_.size();}
    size_t activeIndex()const{return active_;}
    DocumentTabState& state(size_t index){return records_.at(index)->state;}
    const DocumentTabState& state(size_t index)const{return records_.at(index)->state;}
    const ImageDocument& document(size_t index)const{return records_.at(index)->document;}
    std::optional<size_t> find(uint64_t id)const;
    std::vector<const ImageDocument*> inactive()const;
    void setHistoryLimit(size_t bytes);
    void reserveAppend();
    void append(ImageDocument next);
    void select(size_t index);
    void closeCurrent();
private:
    struct Record {
        DocumentTabState state;
        ImageDocument document;
        Record(uint64_t id,ImageDocument&& image):state{id,{}, {},true},document(std::move(image)){}
    };
    std::vector<std::unique_ptr<Record>> records_;
    size_t active_{};
    uint64_t nextId_{1};
};
}
