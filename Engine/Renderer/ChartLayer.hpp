#pragma once
#include "Platform/ChartFont.hpp"
#include <utility>

namespace ge::render {
struct ChartLayer {
    ChartLayer(const platform::ChartFont& faces,double w,double h):font(faces),width(w),height(h){}
    const platform::ChartFont& font;
    double width,height;
    std::vector<rhi::Vertex> verts;
    std::vector<std::uint32_t> ix;
    static constexpr unsigned white=0xeaf7ff,dim=0xa3bace,mint=0x64e3c4,bg=0x0a1622;
    void tile(double x,double y,double w,double h,unsigned color,const platform::Glyph* glyph=nullptr){
        auto index=std::uint32_t(verts.size());
        for(auto [s,t]:{std::pair{0,0},{1,0},{1,1},{0,1}}){
            float u=0,v=0;
            if(glyph){
                u=(glyph->x+2.f+(glyph->w+1.f)*s)/2048.f;
                v=(glyph->y+2.f+36.f*t)/2048.f;
            }
            verts.push_back({{float((x+w*s)*2/width-1),float(1-(y+h*t)*2/height),.04f},{0,0,1},
                {float(color>>16)/255.f,float((color>>8)&255)/255.f,float(color&255)/255.f,glyph?1.f:0.f},{u,v}});
        }
        for(auto k:{0,1,2,0,2,3})ix.push_back(index+k);
    }
    double text(double x,double y,double scale,std::wstring_view s,unsigned ink,bool show=true){
        double start=x;
        for(auto c:s){
            auto& g=font.chars.at(font.chars.contains(c)?c:L'?');
            const double w=(g.w+1)*scale;
            if(show && c!=L' ')tile(x,y,w,36*scale,ink,&g);
            x+=w;
        }
        return x-start;
    }

};
}
