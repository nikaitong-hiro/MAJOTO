#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <string_view>

namespace ge::platform {
struct Surface {
    void* handle{};
    std::uint32_t width{}, height{};
};
struct Input {
    std::array<bool,256> held{}, pressed{};
    int x{}, y{}, dx{}, dy{}, wheel{};
    bool dragging{}, secondary{};
    std::array<bool,256> released{};
    bool focused{}, relative{};
};

class Window {
    struct Impl;
    std::unique_ptr<Impl> impl_;
public:
    Window(std::wstring_view title, unsigned width, unsigned height, bool visible);
    ~Window();
    Window(const Window&)=delete;
    Window& operator=(const Window&)=delete;
    [[nodiscard]] Surface surface() const;
    [[nodiscard]] const Input& input() const;
    // Tools keep their legacy close shortcut. Games can route Esc through Input.
    void close_on_escape(bool enable);
    void relative_mouse(bool enable);
    bool poll();
    void set_title(std::wstring_view title);
    void resize(unsigned width, unsigned height);
    void toggle_fullscreen();
    void embed(void* parent,int x,int y,unsigned width,unsigned height);
    void wait_for_event();
};
}
