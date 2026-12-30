#include "Bootstrap.hpp"
#if MAJOTO_HAS_GASFLOW
#include "Editor/GasLab.hpp"
#if MAJOTO_HAS_GASVOLUME
#include "Editor/VolumeLab.hpp"
#endif
#endif
#include <filesystem>
#include <string_view>
namespace ge::editor {int launch_studio(const std::filesystem::path&,const std::filesystem::path&,const std::filesystem::path& = {});}
namespace ge::editor {int launch_airport(const std::filesystem::path&,const std::filesystem::path&,const std::filesystem::path&);}
int main(int argc, char** argv) {
#if MAJOTO_HAS_GASFLOW
#if MAJOTO_HAS_GASVOLUME
    if(argc==2&&std::string_view(argv[1])=="--volume-test")return ge::editor::volumeLab({},{},true);
    if(argc==2&&std::string_view(argv[1])=="--volume-lab")return ge::editor::volumeLab();
    if(argc==3&&std::string_view(argv[1])=="--volume-check")return ge::editor::volumeLab({},argv[2]);
#endif
    if(argc==2&&std::string_view(argv[1])=="--gas-ui-test")return ge::editor::gasLab({},{},true);
    if(argc==2&&std::string_view(argv[1])=="--gas-lab")return ge::editor::gasLab();
    if(argc==3&&std::string_view(argv[1])=="--gas-check")return ge::editor::gasLab({},argv[2]);
#endif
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
