#include "Platform/ChartFont.hpp"
#include <windows.h>
#include <stdexcept>
#include <algorithm>
namespace ge::platform {
std::wstring wide_utf8(const std::string& s){
    int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),int(s.size()),nullptr,0);
    std::wstring out(n,' ');if(n)MultiByteToWideChar(CP_UTF8,0,s.data(),int(s.size()),out.data(),n);
    return out;
}
ChartFont::ChartFont(std::wstring_view alphabet){
    constexpr int dim=2048,cell=40;
    struct Surface {
        HDC dc=CreateCompatibleDC(nullptr);
        HFONT font=CreateFontW(-28,0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,L"Microsoft YaHei UI");
        HBITMAP bmp{};
        ~Surface(){if(dc) DeleteDC(dc);if(font)DeleteObject(font);if(bmp)DeleteObject(bmp);}
    } canvas;
    BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth=dim;info.bmiHeader.biHeight=-dim;
    info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;info.bmiHeader.biCompression=BI_RGB;
    void* pixels{};
    const auto dc=canvas.dc;
    canvas.bmp=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&pixels,nullptr,0);
    if(!dc || !canvas.bmp || !canvas.font)throw std::runtime_error("could not create chart font");
    SelectObject(dc,canvas.bmp);SelectObject(dc,canvas.font);
    PatBlt(dc,0,0,dim,dim,BLACKNESS);
    SetTextColor(dc,RGB(255,255,255));SetBkColor(dc,RGB(0,0,0));
    int n=0;
    for(auto c:alphabet){
        if(chars.contains(c))continue;
        int x=(n%(dim/cell))*cell,y=(n/(dim/cell))*cell;
        if(y+cell>dim)throw std::runtime_error("too many glyphs in the chart");
        SIZE extent{};GetTextExtentPoint32W(dc,&c,1,&extent);
        TextOutW(dc,x+2,y+2,&c,1);chars.emplace(c,Glyph{x,y,int(std::min(extent.cx,35L))});++n;
    }
    GdiFlush();
    auto ptr=static_cast<unsigned char*>(pixels);
    atlas.width=atlas.height=dim;atlas.rgba.assign(ptr,ptr+dim*dim*4);
}
}
