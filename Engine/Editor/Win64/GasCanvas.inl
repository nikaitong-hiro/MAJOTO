using Str=std::wstring;
constexpr int W=1440,H=922,X=38,Y=158,A=1024,B=512;
constexpr COLORREF bg=RGB(9,18,28),panel=RGB(16,31,45),edge=RGB(44,66,83),
    ink=RGB(227,239,245),dim=RGB(154,183,198),mint=RGB(97,228,207),gold=RGB(255,194,111);
constexpr std::array names{L"静压",L"马赫数",L"密度",L"温度",L"密度梯度"};
constexpr std::array units{L"kPa",L"Ma",L"kg/m³",L"K",L"1/m"};
struct Canvas {
    HDC dc=CreateCompatibleDC(nullptr);
    HBITMAP image{};
    HGDIOBJ old{};
    std::uint32_t* bitmap=nullptr;
    std::array<HFONT,6> font{};
    Canvas(){
        BITMAPINFO info{};
        info.bmiHeader={sizeof(BITMAPINFOHEADER),W,-H,1,32,BI_RGB};
        image=CreateDIBSection(dc,&info,DIB_RGB_COLORS,reinterpret_cast<void**>(&bitmap),nullptr,0);
        if(!dc||!image||!bitmap)throw std::runtime_error("gas view bitmap");
        old=SelectObject(dc,image);SetBkMode(dc,TRANSPARENT);
        for(int i=0;i<6;i++){
            const int pt[]={16,18,21,28,34,15};
            font[i]=CreateFontW(-pt[i],0,0,0,i==0||i==5?400:600,0,0,0,DEFAULT_CHARSET,0,0,
                ANTIALIASED_QUALITY,0,i==5?L"Consolas":L"Microsoft YaHei UI");
        }
    }
    ~Canvas(){
        SelectObject(dc,old);DeleteObject(image);DeleteDC(dc);
        for(auto f:font)DeleteObject(f);
    }
    void box(int x,int y,int w,int h,COLORREF c){
        RECT r{x,y,x+w,y+h};SetDCBrushColor(dc,c);FillRect(dc,&r,(HBRUSH)GetStockObject(DC_BRUSH));
    }
    void line(int x,int y,int u,int v,COLORREF c){
        auto pen=SelectObject(dc,GetStockObject(DC_PEN));SetDCPenColor(dc,c);
        MoveToEx(dc,x,y,nullptr);LineTo(dc,u,v);SelectObject(dc,pen);
    }
    void text(int x,int y,int w,int h,const Str& s,COLORREF c,int id=0,UINT align=DT_LEFT){
        auto tmp=SelectObject(dc,font[id]);SetTextColor(dc,c);
        RECT r{x,y,x+w,y+h};
        DrawTextW(dc,s.data(),int(s.size()),&r,DT_NOPREFIX|DT_SINGLELINE|DT_VCENTER|align);
        SelectObject(dc,tmp);
    }
    void save(const fs::path& file){
        GdiFlush();
        std::vector<uint8_t> rgba(W*H*4);
        for(size_t i=0;i<W*H;i++){
            const auto word=bitmap[i];
            rgba[i*4]=uint8_t(word>>16);rgba[i*4+1]=uint8_t(word>>8);
            rgba[i*4+2]=uint8_t(word);rgba[i*4+3]=255;
        }
        platform::write_png(file,W,H,rgba);
    }
};
