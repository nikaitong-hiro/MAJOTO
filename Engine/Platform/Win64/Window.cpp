#include "Platform/Window.hpp"
#include <Windows.h>
#include <windowsx.h>
#include <algorithm>
#include <limits>
#include <string>
#include <system_error>

namespace ge::platform {
namespace {
void check(BOOL value) {
    if (!value) throw std::system_error(static_cast<int>(GetLastError()),std::system_category(),"Win32 window");
}
constexpr wchar_t class_name[] = L"GameEngine.MainWindow";
constexpr unsigned mouse_keys[]{VK_LBUTTON,VK_RBUTTON,VK_MBUTTON,VK_XBUTTON1,VK_XBUTTON2};

void accumulate(int& value,int delta){
    const auto total=static_cast<std::int64_t>(value)+delta;
    value=static_cast<int>(std::clamp(total,static_cast<std::int64_t>((std::numeric_limits<int>::min)()),
        static_cast<std::int64_t>((std::numeric_limits<int>::max)())));
}

bool mouse_registration(RAWINPUTDEVICE& mouse){
    std::array<RAWINPUTDEVICE,32> devices{};
    UINT count=static_cast<UINT>(devices.size());
    const auto read=GetRegisteredRawInputDevices(devices.data(),&count,sizeof(RAWINPUTDEVICE));
    if(read==UINT(-1) || read>devices.size()) return false;
    mouse={1,2,RIDEV_REMOVE,nullptr};
    for(UINT i=0;i<read;++i){
        if(devices[i].usUsagePage==1 && devices[i].usUsage==2){mouse=devices[i];break;}
    }
    return true;
}
}
struct Window::Impl {
    Surface surface{};
    Input in;
    bool open=true,close_on_escape=true;
    bool relative_requested=false;
    bool in_modal_loop=false;
    RAWINPUTDEVICE prior_mouse{};
    RECT prior_clip{},own_clip{};
    unsigned hides{};
    WINDOWPLACEMENT placement{sizeof(WINDOWPLACEMENT)};
    HWND hwnd() const { return static_cast<HWND>(surface.handle); }

    static bool foreground(HWND handle){
        if(!handle || !IsWindowVisible(handle)) return false;
        const auto root=GetAncestor(handle,GA_ROOT);
        return root && root==GetForegroundWindow() && !IsIconic(root);
    }
    static bool focused(HWND handle){return foreground(handle) && GetFocus()==handle;}

    void key(unsigned index,bool down){
        if(in.held[index]==down) return;
        in.held[index]=down;
        if(down) in.pressed[index]=true;
        else in.released[index]=true;
    }

    void keyboard(UINT msg,WPARAM code,LPARAM state){
        if(code>=in.held.size()) return;
        const bool down=msg==WM_KEYDOWN || msg==WM_SYSKEYDOWN;
        if(code==VK_MENU || code==VK_LMENU || code==VK_RMENU){
            const auto side=code==VK_MENU?((state&(1L<<24))?VK_RMENU:VK_LMENU):static_cast<unsigned>(code);
            key(side,down);
            key(VK_MENU,in.held[VK_LMENU] || in.held[VK_RMENU]);
        }else key(static_cast<unsigned>(code),down);
    }

    void drag_state(){
        in.dragging=in.held[VK_LBUTTON] || in.held[VK_RBUTTON];
        in.secondary=in.held[VK_RBUTTON];
    }

    void read_cursor(HWND handle){
        POINT at{};
        if(handle && GetCursorPos(&at) && ScreenToClient(handle,&at)){in.x=at.x;in.y=at.y;}
    }

    void button(HWND handle,unsigned index,bool down,LPARAM position){
        if(down && foreground(handle)){
            if(GetFocus()!=handle) SetFocus(handle);
            if(GetCapture()!=handle) SetCapture(handle);
        }
        key(index,down);
        in.x=GET_X_LPARAM(position);in.y=GET_Y_LPARAM(position);
        drag_state();
        if(!down && GetCapture()==handle && std::ranges::none_of(mouse_keys,[&](unsigned i){return in.held[i];}))
            ReleaseCapture();
    }

    void release_relative(HWND handle){
        if(!in.relative) return;
        in.relative=false;
        in.dx=in.dy=0;
        RAWINPUTDEVICE current{};
        if(mouse_registration(current) && current.hwndTarget==handle && current.dwFlags==0){
            if(prior_mouse.hwndTarget && !IsWindow(prior_mouse.hwndTarget)) prior_mouse={1,2,RIDEV_REMOVE,nullptr};
            RegisterRawInputDevices(&prior_mouse,1,sizeof(prior_mouse));
        }
        RECT clip{};
        if(GetClipCursor(&clip) && EqualRect(&clip,&own_clip)){
            const auto x=GetSystemMetrics(SM_XVIRTUALSCREEN),y=GetSystemMetrics(SM_YVIRTUALSCREEN);
            const RECT desktop{x,y,x+GetSystemMetrics(SM_CXVIRTUALSCREEN),y+GetSystemMetrics(SM_CYVIRTUALSCREEN)};
            ClipCursor(EqualRect(&prior_clip,&desktop)?nullptr:&prior_clip);
        }
        while(hides){ShowCursor(TRUE);--hides;}
        if(foreground(handle)) read_cursor(handle);
    }

    void lose_focus(HWND handle){
        release_relative(handle);
        for(unsigned i=0;i<in.held.size();++i) key(i,false);
        in.pressed.fill(false);
        in.focused=false;
        in.dx=in.dy=in.wheel=0;
        drag_state();
        if(handle && GetCapture()==handle) ReleaseCapture();
    }

    static bool client_clip(HWND handle,RECT& box){
        RECT client{};
        if(!GetClientRect(handle,&client) || client.right<=client.left || client.bottom<=client.top) return false;
        POINT a{client.left,client.top},b{client.right,client.bottom};
        if(!ClientToScreen(handle,&a) || !ClientToScreen(handle,&b)) return false;
        box={a.x,a.y,b.x,b.y};
        return true;
    }

    void sync_relative(HWND handle){
        const bool focus=open && focused(handle);
        if(!focus && in.focused) lose_focus(handle);
        in.focused=focus;
        RECT clip{};
        if(!relative_requested || !focus || in_modal_loop || !surface.width || !surface.height || !client_clip(handle,clip)){
            release_relative(handle);
            return;
        }
        if(in.relative){
            if(!EqualRect(&own_clip,&clip)){
                if(ClipCursor(&clip)) own_clip=clip;
                else release_relative(handle);
            }
            return;
        }
        if(!mouse_registration(prior_mouse) || !GetClipCursor(&prior_clip)) return;
        MSG stale{};
        while(PeekMessageW(&stale,handle,WM_INPUT,WM_INPUT,PM_REMOVE))
            DefWindowProcW(handle,stale.message,stale.wParam,stale.lParam);
        const RAWINPUTDEVICE device{1,2,0,handle};
        if(!RegisterRawInputDevices(&device,1,sizeof(device))) return;
        if(!ClipCursor(&clip)){
            RegisterRawInputDevices(&prior_mouse,1,sizeof(prior_mouse));
            return;
        }
        own_clip=clip;
        in.relative=true;
        in.dx=in.dy=0;
        int visibility=0;
        do{visibility=ShowCursor(FALSE);++hides;}while(visibility>=0 && hides<32);
        if(visibility>=0){release_relative(handle);return;}
        read_cursor(handle);
    }

    void raw_motion(HWND handle,LPARAM message){
        if(!in.relative || !focused(handle)) return;
        RAWINPUT raw{};
        UINT bytes=sizeof(raw);
        const auto read=GetRawInputData(reinterpret_cast<HRAWINPUT>(message),RID_INPUT,&raw,&bytes,sizeof(RAWINPUTHEADER));
        if(read==UINT(-1) || read<sizeof(RAWINPUTHEADER)+sizeof(RAWMOUSE) || raw.header.dwType!=RIM_TYPEMOUSE ||
           (raw.data.mouse.usFlags&MOUSE_MOVE_ABSOLUTE)) return;
        accumulate(in.dx,raw.data.mouse.lLastX);
        accumulate(in.dy,raw.data.mouse.lLastY);
    }

    static LRESULT CALLBACK route(HWND handle,UINT msg,WPARAM w,LPARAM l) {
        if (msg==WM_NCCREATE) {
            auto* data = reinterpret_cast<CREATESTRUCTW*>(l);
            SetWindowLongPtrW(handle,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(data->lpCreateParams));
        }
        auto* p=reinterpret_cast<Impl*>(GetWindowLongPtrW(handle,GWLP_USERDATA));
        if (!p) return DefWindowProcW(handle,msg,w,l);
        auto& input=p->in;
        switch (msg) {
        case WM_CLOSE: p->open=false; p->lose_focus(handle); return 0;
        case WM_DESTROY: p->open=false; p->lose_focus(handle); p->surface.handle=nullptr; return 0;
        case WM_ERASEBKGND: return 1;
        case WM_SIZE:
            p->surface.width=w==SIZE_MINIMIZED?0u:LOWORD(l);
            p->surface.height=w==SIZE_MINIMIZED?0u:HIWORD(l);
            if(w==SIZE_MINIMIZED) p->lose_focus(handle);
            return 0;
        case WM_DPICHANGED: {
            const auto& box=*reinterpret_cast<const RECT*>(l);
            SetWindowPos(handle,nullptr,box.left,box.top,box.right-box.left,box.bottom-box.top,SWP_NOZORDER|SWP_NOACTIVATE);
            return 0;
        }
        case WM_SETFOCUS: input.focused=focused(handle); return 0;
        case WM_KILLFOCUS: p->lose_focus(handle); return 0;
        case WM_ACTIVATEAPP:
            if(!w) p->lose_focus(handle);
            break;
        case WM_CANCELMODE: p->lose_focus(handle); break;
        case WM_ENTERMENULOOP: case WM_ENTERSIZEMOVE:
            p->in_modal_loop=true;
            p->release_relative(handle);
            break;
        case WM_EXITMENULOOP: case WM_EXITSIZEMOVE:
            p->in_modal_loop=false;
            break;
        case WM_SHOWWINDOW:
            if(!w) p->lose_focus(handle);
            break;
        case WM_INPUT:
            if(GET_RAWINPUT_CODE_WPARAM(w)==RIM_INPUT) p->raw_motion(handle,l);
            break; // DefWindowProc releases foreground raw input handles.
        case WM_SYSCOMMAND:
            // Releasing bare Alt ends a relative-mouse look gesture. Leave menu
            // shortcuts with an explicit character (Alt+Space) and Alt+F4 alone.
            if((w&0xfff0)==SC_KEYMENU && !l && p->relative_requested)return 0;
            break;
        case WM_SYSKEYDOWN: case WM_SYSKEYUP:
            p->keyboard(msg,w,l);
            break; // Preserve Alt+F4 and the system menu.
        case WM_KEYDOWN: case WM_KEYUP:
            p->keyboard(msg,w,l);
            if (p->close_on_escape && w==VK_ESCAPE && msg==WM_KEYDOWN) {
                if(auto parent=GetParent(handle)) PostMessageW(parent,WM_CLOSE,0,0);
                else p->open=false;
                p->lose_focus(handle);
            }
            return 0;
        case WM_LBUTTONDOWN: case WM_LBUTTONUP: p->button(handle,VK_LBUTTON,msg==WM_LBUTTONDOWN,l);return 0;
        case WM_RBUTTONDOWN: case WM_RBUTTONUP: p->button(handle,VK_RBUTTON,msg==WM_RBUTTONDOWN,l);return 0;
        case WM_MBUTTONDOWN: case WM_MBUTTONUP: p->button(handle,VK_MBUTTON,msg==WM_MBUTTONDOWN,l);return 0;
        case WM_XBUTTONDOWN: case WM_XBUTTONUP:
            p->button(handle,GET_XBUTTON_WPARAM(w)==XBUTTON1?VK_XBUTTON1:VK_XBUTTON2,msg==WM_XBUTTONDOWN,l);
            return TRUE;
        case WM_CAPTURECHANGED:
            for(auto key:mouse_keys) p->key(key,false);
            p->drag_state();
            return 0;
        case WM_MOUSEMOVE: {
            int x=GET_X_LPARAM(l),y=GET_Y_LPARAM(l);
            if(input.dragging && !input.relative){accumulate(input.dx,x-input.x);accumulate(input.dy,y-input.y);}
            input.x=x; input.y=y;
            return 0;
        }
        case WM_MOUSEWHEEL: accumulate(input.wheel,GET_WHEEL_DELTA_WPARAM(w)); return 0;
        }
        return DefWindowProcW(handle,msg,w,l);
    }
};

Window::Window(std::wstring_view title,unsigned width,unsigned height,bool visible) : impl_(std::make_unique<Impl>()) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    WNDCLASSEXW wc{};
    wc.cbSize=sizeof(wc);
    wc.hInstance=GetModuleHandleW(nullptr);
    wc.lpfnWndProc=Impl::route;
    wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    wc.lpszClassName=class_name;
    if (!RegisterClassExW(&wc) && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS) check(FALSE);
    RECT r{0,0,static_cast<LONG>(width),static_cast<LONG>(height)};
    DWORD style=visible?WS_OVERLAPPEDWINDOW:WS_POPUP;
    check(AdjustWindowRectExForDpi(&r,style,FALSE,0,GetDpiForSystem()));
    auto h=CreateWindowExW(0,class_name,std::wstring(title).c_str(),style,
        CW_USEDEFAULT,CW_USEDEFAULT,r.right-r.left,r.bottom-r.top,nullptr,nullptr,wc.hInstance,impl_.get());
    check(h!=nullptr);
    impl_->surface.handle=h;
    check(GetClientRect(h,&r));
    impl_->surface.width=r.right; impl_->surface.height=r.bottom;
    if (visible) ShowWindow(h,SW_SHOWNORMAL);
}
Window::~Window() {
    if(auto handle=impl_->hwnd()){
        impl_->release_relative(handle);
        DestroyWindow(handle);
    }
}
Surface Window::surface() const { return impl_->surface; }
const Input& Window::input() const { return impl_->in; }
void Window::relative_mouse(bool enable){
    impl_->relative_requested=enable;
    impl_->sync_relative(impl_->hwnd());
}
void Window::set_title(std::wstring_view title) { SetWindowTextW(impl_->hwnd(),std::wstring(title).c_str()); }
void Window::resize(unsigned width,unsigned height) {
    auto h=impl_->hwnd();
    RECT r{0,0,static_cast<LONG>(width),static_cast<LONG>(height)};
    check(AdjustWindowRectExForDpi(&r,DWORD(GetWindowLongPtrW(h,GWL_STYLE)),FALSE,0,GetDpiForWindow(h)));
    check(SetWindowPos(h,nullptr,0,0,r.right-r.left,r.bottom-r.top,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE));
}
void Window::embed(void* parent,int x,int y,unsigned w,unsigned h){
    auto handle=impl_->hwnd();
    if(GetParent(handle)!=parent){
        SetWindowLongPtrW(handle,GWL_STYLE,WS_CHILD|WS_VISIBLE|WS_CLIPSIBLINGS);
        SetParent(handle,static_cast<HWND>(parent));
        if(GetParent(handle)!=parent) check(FALSE);
    }
    check(SetWindowPos(handle,nullptr,x,y,int(w),int(h),SWP_FRAMECHANGED|SWP_NOACTIVATE|SWP_NOZORDER|SWP_SHOWWINDOW));
}
void Window::toggle_fullscreen(){
    auto h=impl_->hwnd();
    auto style=GetWindowLongPtrW(h,GWL_STYLE);
    if(style & WS_OVERLAPPEDWINDOW){
        MONITORINFO mi{sizeof(MONITORINFO)};
        check(GetWindowPlacement(h,&impl_->placement));
        check(GetMonitorInfoW(MonitorFromWindow(h,MONITOR_DEFAULTTONEAREST),&mi));
        SetWindowLongPtrW(h,GWL_STYLE,style & ~LONG_PTR(WS_OVERLAPPEDWINDOW));
        const auto& r=mi.rcMonitor;
        check(SetWindowPos(h,HWND_TOP,r.left,r.top,r.right-r.left,r.bottom-r.top,SWP_FRAMECHANGED|SWP_NOOWNERZORDER));
    }else{
        SetWindowLongPtrW(h,GWL_STYLE,style|WS_OVERLAPPEDWINDOW);
        check(SetWindowPlacement(h,&impl_->placement));
        check(SetWindowPos(h,nullptr,0,0,0,0,SWP_FRAMECHANGED|SWP_NOZORDER|SWP_NOMOVE|SWP_NOSIZE));
    }
}
void Window::close_on_escape(bool enable){impl_->close_on_escape=enable;}
bool Window::poll() {
    auto& i=impl_->in;
    i.pressed.fill(false);
    i.released.fill(false);
    i.dx=i.dy=i.wheel=0;
    MSG msg;
    while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
        if(msg.message==WM_QUIT){impl_->open=false;impl_->lose_focus(impl_->hwnd());return false;}
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    impl_->sync_relative(impl_->hwnd());
    return impl_->open;
}
void Window::wait_for_event() { WaitMessage(); }
}
