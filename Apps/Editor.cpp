#include "Bootstrap.hpp"
#include <filesystem>
#include <string_view>
namespace ge::editor {int launch_studio(const std::filesystem::path&,const std::filesystem::path&,const std::filesystem::path& = {});}
namespace ge::editor {int launch_airport(const std::filesystem::path&,const std::filesystem::path&,const std::filesystem::path&);}
int main(int argc, char** argv) {
    if(argc==2 && std::string_view(argv[1])=="--airport")return ge::editor::launch_airport({},{},{});
    if(argc==3 && std::string_view(argv[1])=="--airport-check")return ge::editor::launch_airport({},argv[2],{});
    if((argc==3||(argc==5&&std::string_view(argv[3])=="--models"))&&std::string_view(argv[1])=="--airport-source")
        return ge::editor::launch_airport(argv[2],{},argc==5?argv[4]:"");
    if(argc==1) return ge::editor::launch_studio({},{});
    if(argc==3 && std::string_view(argv[1])=="--models") return ge::editor::launch_studio({},{},argv[2]);
    if(argc==5 && std::string_view(argv[1])=="--source" && std::string_view(argv[3])=="--models")
        return ge::editor::launch_studio(argv[2],{},argv[4]);
    if(argc==3 && std::string_view(argv[1])=="--source") return ge::editor::launch_studio(argv[2],{});
    if(argc==3 && std::string_view(argv[1])=="--studio-check") return ge::editor::launch_studio({},argv[2]);
    return ge::app::launch(ge::app::Mode::editor,argc,argv);
}
