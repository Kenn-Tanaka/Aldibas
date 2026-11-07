#include "ui/DocumentTabStore.h"
#include <cstdio>
#include <stdexcept>
using namespace aldibas;
namespace {
int failStage=-1,reached=-1;
void require(bool v,const char* message){if(!v)throw std::runtime_error(message);}
ImageDocument make(int seed){auto doc=ImageDocument::create(8,6,8,false);doc.adjust({0,0,8,6},-seed,0);doc.adjust({0,0,8,6},-seed-1,0);require(doc.undo(),"redo fixture");return doc;}
}
namespace aldibas {void testDocumentTabAppend(int stage){if(stage==failStage){reached=stage;throw std::bad_alloc();}}}
int wmain(){try{
    DocumentTabStore store;require(!store.current() && store.size()==0 && !store.find(1),"initial state");
    auto a=make(10),b=make(20),c=make(30);
    store.append(std::move(a));store.state(0).view.x=17;store.state(0).selection.region={1,1,5,4};
    store.append(std::move(b));store.state(1).view.x=71;store.state(1).savedElsewhere=true;
    const auto* beforeAppend=store.document(0).image().buffer.pixels.data();
    const auto* firstDocument=&store.document(0);const auto* secondDocument=&store.document(1);
    store.append(std::move(c));require(store.size()==3 && store.activeIndex()==2 && store.state(0).id==1 && store.state(1).id==2 && store.state(2).id==3,"append order/id");
    const auto* thirdDocument=&store.document(2);
    require(beforeAppend==store.document(0).image().buffer.pixels.data() && firstDocument==&store.document(0) && secondDocument==&store.document(1),"append copied or relocated an existing document");
    auto* pa=store.document(0).image().buffer.pixels.data();auto* pb=store.document(1).image().buffer.pixels.data();auto* pc=store.document(2).image().buffer.pixels.data();
    for(size_t i=0;i<3;++i){require(store.find(i+1)==i && store.document(i).canUndo() && store.document(i).canRedo() && store.document(i).dirty(),"lookup/history");}
    for(size_t i:{size_t(0),size_t(2),size_t(1),size_t(0),size_t(2)}){
        store.select(i);require(store.activeIndex()==i && store.current()->image().buffer.pixels.data()==(i==0?pa:i==1?pb:pc) && &store.document(0)==firstDocument && &store.document(1)==secondDocument,"switch copied or relocated document");
        require(store.document(0).image().buffer.pixels.data()==pa && store.document(1).image().buffer.pixels.data()==pb && store.document(2).image().buffer.pixels.data()==pc,"inactive order changed");
        require(store.state(0).view.x==17 && store.state(0).selection.region.right==5 && store.state(1).view.x==71 && store.state(1).savedElsewhere,"per-tab state changed");
    }
    bool rejected{};try{store.select(99);}catch(const std::out_of_range&){rejected=true;}require(rejected && store.activeIndex()==2 && store.size()==3,"invalid select mutated state");
    for(int failure=0;failure<2;++failure){failStage=failure;reached=-1;bool threw{};try{store.append(make(5));}catch(const std::bad_alloc&){threw=true;}failStage=-1;
        require(threw && reached==failure && store.size()==3 && store.activeIndex()==2 && store.find(1)==0 && store.find(2)==1 && store.find(3)==2 && &store.document(0)==firstDocument && &store.document(1)==secondDocument && store.document(0).image().buffer.pixels.data()==pa && store.document(1).image().buffer.pixels.data()==pb && store.document(2).image().buffer.pixels.data()==pc && store.document(0).canUndo() && store.document(0).canRedo() && store.state(0).view.x==17 && store.state(0).selection.region.right==5 && store.state(1).savedElsewhere,"failed append damaged existing records");}
    store.select(1);store.closeCurrent();require(store.size()==2 && store.activeIndex()==1 && store.state(1).id==3 && store.current()==thirdDocument && store.current()->image().buffer.pixels.data()==pc && &store.document(0)==firstDocument && !store.find(2),"close did not preserve records or select right neighbor");
    store.closeCurrent();require(store.size()==1 && store.activeIndex()==0 && store.current()->image().buffer.pixels.data()==pa,"close did not select left neighbor");
    store.closeCurrent();require(!store.current() && store.size()==0 && store.activeIndex()==0,"last close not empty");
    rejected=false;try{store.closeCurrent();}catch(const std::logic_error&){rejected=true;}require(rejected,"empty close accepted");
    auto d=make(40);store.append(std::move(d));require(store.state(0).id==4 && store.find(4)==0,"id reused after close");
    store.setHistoryLimit(0);require(!store.current()->canUndo()&&!store.current()->canRedo(),"history limit not propagated");
    DocumentTabStore many;many.append(make(10));const auto* stable=&many.document(0);const auto* stablePixels=stable->image().buffer.pixels.data();
    for(int i=0;i<40;++i){many.append(make(10));require(&many.document(0)==stable && stable->image().buffer.pixels.data()==stablePixels && stable->canUndo() && stable->canRedo(),"growth relocated existing document");}
    many.select(0);require(many.current()==stable && many.size()==41,"growth changed order or active record");
    return 0;
}catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());return 1;}}
