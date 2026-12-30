#pragma once
#include "RHI/Device.hpp"
#include <string>
#include <unordered_map>
namespace ge::platform {
struct Glyph {int x{},y{},w{};};
struct ChartFont {
    std::unordered_map<wchar_t,Glyph> chars;
    rhi::Image atlas;
    explicit ChartFont(std::wstring_view alphabet);
};
std::wstring wide_utf8(const std::string&);
}
