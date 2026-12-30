#include "Assets/SceneIO.hpp"
#include "Platform/Platform.hpp"
#include <iostream>
int wmain(int argc,wchar_t** argv) try{
    if(argc!=3){std::cerr<<"Usage: MAJOTOCook source.ge output.gpk\n";return 2;}
    auto p=ge::assets::import_source(argv[1]);
    const auto bytes=ge::assets::cook(p);
    const auto copy=ge::assets::unpack(bytes);
    if(serialize(p)!=serialize(copy)) throw std::logic_error("inconsistent package");
    ge::platform::write_file(argv[2],bytes);
    std::cout<<"Cooked "<<p.scene.objects.size()<<" objects / "<<p.assets.size()<<" assets / "<<bytes.size()<<" bytes\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
