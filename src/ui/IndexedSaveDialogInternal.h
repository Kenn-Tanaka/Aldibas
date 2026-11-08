#pragma once
#include "IndexedSaveDialog.h"
#include <future>
#include <optional>

namespace aldibas {
struct IndexedPreviewResult {PngImage image;unsigned generation;};
struct IndexedDialogState {
    IndexedOptions& options;bool gif;const PngImage* image;WicImageIO* io;DisplayCorrection correction;
    bool editing{};std::stop_source stop;std::future<IndexedPreviewResult> job;std::optional<PngImage> decoded;unsigned generation{},ready{};
    bool pending{},closing{},initializing{true},zoom{};POINT pan{},drag{};
    ~IndexedDialogState(){if(job.valid())try{job.get();}catch(...) {}}
};
}
