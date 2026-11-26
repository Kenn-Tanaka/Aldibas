if(png){
    size_t opaqueCount=0,semiCount=0;
    for(auto p:pixels){opaqueCount+=p.a==255;semiCount+=p.a>0&&p.a<255;}
    if(opaqueCount){
        constexpr size_t limit=512;
        std::vector<V> opaqueSamples,semiSamples;
        const size_t opaqueStride=std::max<size_t>(1,(opaqueCount+limit-1)/limit),semiStride=std::max<size_t>(1,(semiCount+limit-1)/limit);
        size_t oi=0,si=0;
        for(auto p:pixels){if(p.a==255){if(oi++%opaqueStride==0&&opaqueSamples.size()<limit)opaqueSamples.push_back(toLab(p,true));}
            else if(p.a>0){if(si++%semiStride==0&&semiSamples.size()<limit)semiSamples.push_back(toLab(p,true));}}
        const size_t begin=size_t(hasTransparent),n=result.palette.size();
        std::vector<V> paletteLabs;paletteLabs.reserve(n);for(auto p:result.palette)paletteLabs.push_back(toLab(p,true));
        std::vector<double> penalty(n);std::vector<float> best(opaqueSamples.size(),std::numeric_limits<float>::infinity());
        for(size_t j=begin;j<n;++j)if(result.palette[j].a==255)for(size_t i=0;i<best.size();++i)best[i]=std::min(best[i],distance(opaqueSamples[i],paletteLabs[j],false));
        for(auto q:semiSamples){size_t idx=begin;float d=distance(q,paletteLabs[idx],true);for(size_t j=begin+1;j<n;++j){float next=distance(q,paletteLabs[j],true);if(next<d){d=next;idx=j;}}auto promoted=paletteLabs[idx];promoted[3]=alphaWeight;penalty[idx]+=std::max(0.f,distance(q,promoted,true)-d);}
        const double weightOpaque=double(opaqueCount)/opaqueSamples.size(),weightSemi=semiSamples.empty()?0.0:double(semiCount)/semiSamples.size();
        size_t promotedCount=0,cap=std::max<size_t>(1,(n-begin)/4);bool hasOpaque=std::any_of(result.palette.begin()+begin,result.palette.end(),[](Rgba8 p){return p.a==255;});
        while(promotedCount<cap){size_t selected=n;double bestScore=hasOpaque?0.0:-std::numeric_limits<double>::infinity();
            for(size_t j=begin;j<n;++j){if(result.palette[j].a==255)continue;double gain=0;for(size_t i=0;i<opaqueSamples.size();++i){float d=distance(opaqueSamples[i],paletteLabs[j],false);gain+=hasOpaque?std::max(0.f,best[i]-d):-d;}
                double score=weightOpaque*gain-weightSemi*penalty[j];if(score>bestScore){bestScore=score;selected=j;}}
            if(selected==n)break;result.palette[selected].a=255;paletteLabs[selected][3]=alphaWeight;++promotedCount;hasOpaque=true;
            for(size_t i=0;i<best.size();++i)best[i]=std::min(best[i],distance(opaqueSamples[i],paletteLabs[selected],false));
        }
        if(!hasOpaque){auto it=std::max_element(result.palette.begin()+begin,result.palette.end(),[](Rgba8 a,Rgba8 b){return a.a<b.a;});it->a=255;}
    }
}
