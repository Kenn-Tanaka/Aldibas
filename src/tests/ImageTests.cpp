#include "io/WicImageIO.h"
#include "core/Histogram.h"
#include <algorithm>
#include <cstdio>
#include <stdexcept>

using namespace aldibas;
void require(bool pass) { if (!pass) throw std::runtime_error("test assertion failed"); }
void historyTest() {
    for (int depth:{8,16}) for (bool transparent:{false,true}) {
        auto blank=ImageDocument::create(3,2,depth,transparent,96);
        require(blank.path().empty() && !blank.canUndo() && !blank.canRedo());
        require(blank.image().buffer.depth==depth && blank.image().hasAlpha==transparent);
        require(std::all_of(blank.image().buffer.pixels.begin(),blank.image().buffer.pixels.end(),
            [transparent](auto value){ return value==(transparent?0:255); }));
    }
    for (int depth:{8,16}) {
        PngImage image{ImageBuffer(3,2,depth),true,{1,2,3},true};
        for (size_t i=0;i<image.buffer.pixels.size();++i) image.buffer.pixels[i]=uint8_t(i*23);
        ImageDocument source(image,L"source.tif",512);
        source.jpegOptions.quality=73;
        source.webpOptions.lossless=true;
        source.indexedOptions.png8=true;
        source.tiffCompression=2;
        source.transform(Transform::Right90);
        auto copy=source.duplicate();
        const auto copied=copy.image().buffer.pixels;
        require(copy.path().empty() && !copy.canUndo() && !copy.canRedo() && !copy.image().multiplePages);
        require(copy.image().buffer.width==2 && copy.image().buffer.height==3);
        require(copy.image().icc==image.icc && copy.image().hasAlpha);
        require(copy.jpegOptions.quality==73 && copy.webpOptions.lossless && copy.indexedOptions.png8 && copy.tiffCompression==2);
        require(source.path()==L"source.tif" && source.dirty() && source.canUndo());
        require(source.undo() && source.image().buffer.pixels==image.buffer.pixels && copy.image().buffer.pixels==copied);
        copy.transform(Transform::Left90);
        copy.transform(Transform::Right90);
        copy.transform(Transform::HalfTurn);
        require(copy.undo()); // Undo and Redo records both exist before release.
        require(copy.canUndo() && copy.canRedo());
        const bool dirty=copy.dirty();
        copy.clearHistory();
        require(!copy.canUndo() && !copy.canRedo() && copy.dirty()==dirty && copy.image().buffer.pixels==copied);
        copy.transform(Transform::HalfTurn);
        require(copy.undo() && copy.image().buffer.pixels==copied);
        source.markSaved(L"saved.png");
        source.clearHistory();
        require(!source.dirty() && source.path()==L"saved.png");
        require(!source.canUndo() && !source.canRedo());
    }
    try { ImageDocument::create(0,2,8,false); require(false); } catch (const std::invalid_argument&) {}
    try { ImageDocument::create(INT_MAX,2,16,false); require(false); } catch (const std::length_error&) {}
    {
        ImageBuffer one(1,1,8);
        one.pixels[3]=255;
        ImageDocument doc({std::move(one),true,{}},L"limit.png");
        Rect pixel{0,0,1,1};
        require(doc.adjust(pixel,10,0));
        auto first=doc.image().buffer.pixels;
        require(doc.adjust(pixel,10,0));
        auto second=doc.image().buffer.pixels;
        require(doc.adjust(pixel,10,0));
        require(doc.undo() && doc.undo());
        doc.setHistoryLimit(4);
        require(doc.image().buffer.pixels==first && !doc.canUndo());
        require(doc.redo() && !doc.canRedo() && doc.image().buffer.pixels==second);
        doc.setHistoryLimit(3);
        try { doc.adjust(pixel,10,0); require(false); } catch (const std::length_error&) {}
        require(!doc.canUndo() && doc.image().buffer.pixels==second);
    }
    for (int depth : {8,16}) {
        PngImage source{ImageBuffer(5,3,depth),true,{}};
        for (size_t i=0; i<source.buffer.pixels.size(); ++i)
            source.buffer.pixels[i]=static_cast<uint8_t>((i*47+19)%256);
        for (Rect region : {Rect{0,0,5,3}, Rect{1,1,4,3}}) {
            ImageDocument curvesDoc(source,L"curves.png");
            auto neutral=toneCurve(depth,0,0);
            auto inverted=neutral;
            std::reverse(inverted.begin(),inverted.end());
            require(curvesDoc.applyCurves(region,{inverted,neutral,neutral}));
            auto expected=source.buffer.pixels;
            for (int y=region.top;y<region.bottom;++y)
                for (int x=region.left;x<region.right;++x)
                    for (int byte=0;byte<depth/8;++byte)
                        expected[y*source.buffer.stride()+x*source.buffer.pixelBytes()+2*(depth/8)+byte]^=255;
            require(curvesDoc.image().buffer.pixels==expected);
            require(curvesDoc.undo() && curvesDoc.image().buffer.pixels==source.buffer.pixels);
            require(curvesDoc.redo() && curvesDoc.image().buffer.pixels==expected);
            ImageDocument combined(source,L"combined.png");
            Histogram prediction(source.buffer,region);
            prediction.updateColor(source.buffer,region,toneCurve(depth,12,-15,140),67,40);
            require(combined.adjust(region,12,-15,140,67,40));
            Histogram committed(combined.image().buffer,region);
            for (int c=0;c<4;++c) require(prediction.channel(c)==committed.channel(c));
            ImageDocument sequential(source,L"sequential.png");
            sequential.adjust(region,12,-15,140);
            sequential.adjustColor(region,67,40);
            require(combined.image().buffer.pixels==sequential.image().buffer.pixels);
            require(combined.undo() && !combined.canUndo() && combined.image().buffer.pixels==source.buffer.pixels);
            require(combined.redo() && combined.image().buffer.pixels==sequential.image().buffer.pixels);
            for (auto [brightness,contrast] : {std::pair{0,0},std::pair{65,55},std::pair{-80,90},std::pair{0,-100}}) {
                Histogram preview(source.buffer,region);
                preview.update(brightness,contrast);
                ImageDocument doc(source,L"histogram.png");
                doc.adjust(region,brightness,contrast);
                Histogram actual(doc.image().buffer,region);
                for (int c=0;c<4;++c) require(preview.channel(c)==actual.channel(c));
                auto stats=statistics(preview.channel(0));
                require(stats.total==uint64_t(region.width())*region.height()*3);
            }
        }
        // Hidden RGB of alpha == 0 pixels must be preserved by tone/curves and excluded from PngImage Histogram.
        PngImage hidden{ImageBuffer(2,1,depth),true,{}};
        const uint16_t maxVal=uint16_t((1u<<depth)-1);
        const int unit=depth/8;
        const uint16_t p0[4]{17,91,203,0}, p1[4]{40,80,120,maxVal};
        for (int c=0;c<4;++c) {
            std::memcpy(hidden.buffer.row(0)+c*unit,&p0[c],unit);
            std::memcpy(hidden.buffer.row(0)+hidden.buffer.pixelBytes()+c*unit,&p1[c],unit);
        }
        const auto originalHidden=hidden.buffer.pixels;
        ImageDocument hiddenDoc(hidden,L"hidden.png");
        require(!hiddenDoc.adjust({0,0,1,1},50,20,120,30,40) && !hiddenDoc.dirty() && !hiddenDoc.canUndo());
        require(hiddenDoc.image().buffer.pixels==originalHidden);
        require(statistics(Histogram(hidden,{0,0,2,1}).channel(0)).total==3);
        require(hiddenDoc.adjust({0,0,2,1},40,-10,110,25,15));
        require(std::memcmp(hiddenDoc.image().buffer.row(0),originalHidden.data(),4*unit)==0);
        require(std::memcmp(hiddenDoc.image().buffer.row(0)+4*unit,originalHidden.data()+4*unit,4*unit)!=0);
    }
    {
        Counts counts{1,0,2,1};
        auto stats=statistics(counts);
        require(stats.total==4 && stats.mean==1.75 && stats.median==2 && stats.mode==2);
    }
    for (int depth : {8,16}) {
        PngImage source{ImageBuffer(4,3,depth),true,{1,2,3}};
        auto& b=source.buffer;
        for (size_t i=0;i<b.pixels.size();++i) b.pixels[i]=static_cast<uint8_t>(i);
        Rect r{1,1,3,3};
        ImageDocument doc(source,L"tone.png",4*b.pixelBytes());
        require(doc.adjust(r,100,0)); // Only four pixels fit in the history budget.
        auto expected=b.pixels;
        for (int y=1;y<3;++y) for (int x=1;x<3;++x)
            memset(expected.data()+y*b.stride()+x*b.pixelBytes(),255,3*depth/8);
        require(doc.image().buffer.pixels==expected && doc.image().icc==source.icc);
        require(doc.undo() && doc.image().buffer.pixels==b.pixels && !doc.dirty());
        require(!doc.adjust(r,0,0) && doc.canRedo());
        try { doc.adjust({0,0,4,3},0,-100); require(false); } catch (const std::length_error&) {}
        require(doc.redo() && doc.image().buffer.pixels==expected);
        ImageDocument mixed(source,L"mixed.png");
        require(mixed.adjust(r,100,0) && mixed.crop(r));
        require(mixed.undo() && mixed.image().buffer.pixels==expected);
        require(mixed.undo() && mixed.image().buffer.pixels==b.pixels);
        require(mixed.adjust(r,0,-100) && !mixed.canRedo());
        require(mixed.image().buffer.row(1)[b.pixelBytes()+depth/8-1]==128);
    }
    for (int bits : {8,16}) {
        PngImage source{ImageBuffer(2,1,bits),true,{}};
        int unit=bits/8;
        // Transparent blue and opaque red must yield translucent red.
        memset(source.buffer.row(0),255,unit);
        memset(source.buffer.row(0)+6*unit,255,2*unit);
        ImageDocument doc(source,L"alpha.png");
        require(doc.resize(1,1,true));
        auto p=doc.image().buffer.row(0);
        require(p[0]==0 && p[2*unit]==255 && p[4*unit-1]==128);
        require(doc.undo() && doc.image().buffer.pixels==source.buffer.pixels && doc.redo());
    }
    for (int depth : {8,16}) {
        PngImage input{ImageBuffer(3,2,depth), true, {1,2,3}};
        for (size_t i=0;i<input.buffer.pixels.size();++i) input.buffer.pixels[i]=static_cast<uint8_t>(i);
        ImageDocument edit(input,L"test.png",input.buffer.pixels.size()*2);
        edit.transform(Transform::Right90);
        require(edit.image().buffer.width==2 && edit.image().buffer.height==3);
        require(!memcmp(edit.image().buffer.row(0),input.buffer.row(1),input.buffer.pixelBytes()));
        edit.transform(Transform::Left90);
        require(edit.image().buffer.pixels==input.buffer.pixels);
        require(edit.resize(1,2));
        for (int y=0;y<2;++y)
            require(!memcmp(edit.image().buffer.row(y),input.buffer.row(y)+input.buffer.pixelBytes(),input.buffer.pixelBytes()));
        require(edit.undo() && edit.image().buffer.pixels==input.buffer.pixels);
        try { edit.resize(100,100); require(false); } catch (const std::length_error&) {}
        require(edit.redo() && edit.image().icc==input.icc);
    }
    PngImage image{ImageBuffer(4,3,8), true, {}};
    for (std::size_t i=0; i<image.buffer.pixels.size(); ++i) image.buffer.pixels[i] = static_cast<std::uint8_t>(i);
    const auto original = image.buffer.pixels;
    ImageDocument doc(std::move(image), L"image.png", 48);
    require(doc.crop({1,1,4,3}) && doc.dirty());
    const auto cropped = doc.image().buffer.pixels;
    require(cropped.size()==24 && cropped.front()==20 && cropped[12]==36);
    require(doc.undo() && !doc.dirty() && doc.image().buffer.pixels==original);
    require(doc.redo() && doc.image().buffer.pixels==cropped);
    doc.markSaved(L"saved.png");
    require(!doc.dirty() && doc.undo() && doc.dirty());
    require(doc.crop({0,0,1,1}) && !doc.canRedo() && doc.dirty());
    PngImage tooLarge{ImageBuffer(3,3,16),true,{}};
    ImageDocument limited(std::move(tooLarge),L"limit.png",71);
    try { limited.crop({0,0,1,1}); require(false); } catch (const std::length_error&) {}
    require(!limited.dirty() && !limited.canUndo() && limited.image().buffer.width==3);
}

int wmain(int argc, wchar_t** argv) {
    try {
        if (argc == 1) { historyTest(); return 0; }
        if (argc != 4) return 2;
        check(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED),"COM");
        {
            WicImageIO io;
            ImageDocument doc(io.load(argv[2]), argv[2]);
            require(!doc.dirty() && !doc.canUndo() && !doc.canRedo());
            if (std::wstring_view(argv[1]) == L"crop") {
                const auto& b = doc.image().buffer;
                doc.crop({1,1,b.width,b.height});
                require(doc.undo() && doc.redo());
            }
            auto& b = doc.image().buffer;
            auto tile = io.exportTileSrgb(doc.image(),{0,0,b.width,b.height});
            std::vector<BYTE> preview(std::size_t(b.width)*b.height*4);
            check(tile->CopyPixels(nullptr,b.width*4,static_cast<UINT>(preview.size()),preview.data()),"preview");
            JpegOptions jpeg;
            const std::wstring_view mode=argv[1];
            if (mode.starts_with(L"jpeg-") && mode.size()==8) {
                jpeg.sampling=mode[5]-L'0';
                jpeg.progressive=mode[6]==L'p';
                jpeg.quality=mode[7]==L'h' ? 100 : 10;
                jpeg.background={23,75,131};
            }
            io.save(argv[3],doc.image(),mode==L"adam7",jpeg,mode.starts_with(L"tiff") ? int(mode.back()-L'0') : 1);
        }
        CoUninitialize();
        return 0;
    } catch (const std::exception& ex) {
        std::fprintf(stderr,"%s\n",ex.what());
        return 1;
    }
}
