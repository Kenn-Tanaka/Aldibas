#include "Grid.h"
#include <cmath>
#include <stdexcept>

namespace aldibas {
GridLayout gridLayout(const GridSettings& settings,Rect image,float x,float y,float scale,UINT width,UINT height) {
    GridLayout result;
    if(!settings.enabled || !settings.opacity) return result;
    if(settings.spacingX<1 || settings.spacingX>1000000 || settings.spacingY<1 || settings.spacingY>1000000 || settings.opacity<0 || settings.opacity>100)
        throw std::invalid_argument("グリッド間隔は1～1000000px、不透明度は0～100%で指定してください。");
    if(!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(scale) || scale<=0 || image.width()<=0 || image.height()<=0) return result;
    auto edge=[&](double origin,int p,UINT limit){return float(std::clamp(std::round(origin+double(p)*scale),0.0,double(limit)));};
    result.clip={edge(x,image.left,width),edge(y,image.top,height),edge(x,image.right,width),edge(y,image.bottom,height)};
    if(result.clip.left>=result.clip.right || result.clip.top>=result.clip.bottom) return result;
    auto axis=[&](int spacing,double origin,int low,int high,double clipLow,double clipHigh,std::vector<float>& lines) {
        double step=spacing;
        // Retain every 2^n-th original line; pan does not change the anchor.
        while(step*scale<8) step*=2;
        const double first=std::ceil(std::max(double(low),(clipLow-origin)/scale)/step);
        const double last=std::floor(std::min(double(high),(clipHigh-origin)/scale)/step);
        for(double k=first;k<=last;++k) {
            const double p=k*step;
            if(p<=low || p>=high) continue;
            const float screen=float(std::floor(origin+p*scale)+0.5);
            if(screen>=clipLow && screen<clipHigh) lines.push_back(screen);
        }
    };
    axis(settings.spacingX,x,image.left,image.right,result.clip.left,result.clip.right,result.vertical);
    axis(settings.spacingY,y,image.top,image.bottom,result.clip.top,result.clip.bottom,result.horizontal);
    return result;
}
void drawGrid(ID2D1DeviceContext& context,ID2D1SolidColorBrush& brush,const GridSettings& settings,const GridLayout& layout) {
    if(layout.vertical.empty() && layout.horizontal.empty()) return;
    const auto oldMode=context.GetAntialiasMode();
    const auto oldColor=brush.GetColor();
    context.SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
    context.PushAxisAlignedClip(layout.clip,D2D1_ANTIALIAS_MODE_ALIASED);
    brush.SetColor(D2D1::ColorF(settings.color[0]/255.f,settings.color[1]/255.f,settings.color[2]/255.f,settings.opacity/100.f));
    for(float x:layout.vertical) context.DrawLine({x,layout.clip.top},{x,layout.clip.bottom},&brush,1);
    for(float y:layout.horizontal) context.DrawLine({layout.clip.left,y},{layout.clip.right,y},&brush,1);
    context.PopAxisAlignedClip();
    brush.SetColor(oldColor);
    context.SetAntialiasMode(oldMode);
}
}
