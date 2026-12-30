#include "Platform/Window.hpp"
#include <Windows.h>
#include <iostream>
#include <stdexcept>

namespace {
using ge::platform::Window;

void check(bool condition,const char* reason){if(!condition) throw std::runtime_error(reason);}

HWND handle(const Window& window){return static_cast<HWND>(window.surface().handle);}

void post(const Window& window,UINT message,WPARAM key=0,LPARAM value=0){
    check(PostMessageW(handle(window),message,key,value)!=FALSE,"PostMessageW failed");
}

void advance(Window& window){check(window.poll(),"hidden window unexpectedly closed");}

void plain_drag_and_buttons(Window& window){
    post(window,WM_MOUSEMOVE,0,MAKELPARAM(45,30));
    advance(window);
    check(window.input().dx==0 && window.input().dy==0 && window.input().x==45 && window.input().y==30,
        "movement without dragging generated a delta");
    post(window,WM_RBUTTONDOWN,MK_RBUTTON,MAKELPARAM(53,31));
    post(window,WM_MOUSEMOVE,MK_RBUTTON,MAKELPARAM(68,17));
    advance(window);
    auto& input=window.input();
    check(input.held[VK_RBUTTON] && input.pressed[VK_RBUTTON] && input.dragging && input.secondary && input.dx==15 && input.dy== -14,
        "right-button drag did not preserve legacy deltas");
    post(window,WM_LBUTTONDOWN,MK_RBUTTON|MK_LBUTTON,MAKELPARAM(70,17));
    post(window,WM_RBUTTONUP,MK_LBUTTON,MAKELPARAM(70,17));
    post(window,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(71,19));
    advance(window);
    check(input.released[VK_RBUTTON] && !input.held[VK_RBUTTON] && input.held[VK_LBUTTON] && input.dragging &&
        !input.secondary && input.dx==1 && input.dy==2,"releasing the right button ended a left drag");
    post(window,WM_LBUTTONUP,0,MAKELPARAM(71,19));
    post(window,WM_MBUTTONDOWN,MK_MBUTTON,MAKELPARAM(71,19));
    post(window,WM_XBUTTONDOWN,MAKEWPARAM(MK_XBUTTON1,XBUTTON1),MAKELPARAM(71,19));
    post(window,WM_XBUTTONDOWN,MAKEWPARAM(MK_XBUTTON2,XBUTTON2),MAKELPARAM(71,19));
    post(window,WM_MOUSEMOVE,MK_MBUTTON,MAKELPARAM(75,21));
    advance(window);
    check(input.released[VK_LBUTTON] && input.pressed[VK_MBUTTON] && input.held[VK_XBUTTON1] && input.held[VK_XBUTTON2] &&
        !input.dragging && input.dx==0 && input.dy==0,"middle or extended input changed drag state");
    post(window,WM_MBUTTONUP);
    post(window,WM_XBUTTONUP,MAKEWPARAM(0,XBUTTON1));
    post(window,WM_XBUTTONUP,MAKEWPARAM(0,XBUTTON2));
    advance(window);
    check(input.released[VK_MBUTTON] && input.released[VK_XBUTTON1] && input.released[VK_XBUTTON2] &&
        !input.held[VK_MBUTTON] && !input.held[VK_XBUTTON1] && !input.held[VK_XBUTTON2],"missing mouse-button releases");
    post(window,WM_MBUTTONDOWN);
    post(window,WM_MBUTTONUP);
    advance(window);
    check(input.pressed[VK_MBUTTON] && input.released[VK_MBUTTON] && !input.held[VK_MBUTTON],"same-frame click loses an edge");
    advance(window);
    check(!input.pressed[VK_MBUTTON] && !input.released[VK_MBUTTON],"button edges persist across polls");
}

void keyboard_and_focus(Window& window){
    auto& input=window.input();
    constexpr LPARAM right_alt=1L<<24;
    post(window,WM_SYSKEYDOWN,VK_MENU);
    post(window,WM_SYSKEYDOWN,VK_MENU,right_alt);
    post(window,WM_SYSKEYDOWN,'K');
    advance(window);
    check(input.pressed[VK_MENU] && input.pressed[VK_LMENU] && input.pressed[VK_RMENU] && input.pressed['K'],
        "Alt or system key press missing");
    post(window,WM_SYSKEYDOWN,'K');
    post(window,WM_SYSKEYUP,VK_MENU,right_alt);
    advance(window);
    check(!input.pressed['K'] && input.held['K'] && input.held[VK_MENU] && !input.held[VK_RMENU] && input.released[VK_RMENU],
        "system key autorepeat or paired Alt release incorrect");
    post(window,WM_SYSKEYUP,'K');
    post(window,WM_SYSKEYUP,VK_MENU);
    advance(window);
    check(input.released['K'] && input.released[VK_MENU] && !input.held['K'] && !input.held[VK_MENU],
        "system-key release missing");
    post(window,WM_KEYDOWN,'W');
    post(window,WM_LBUTTONDOWN);
    post(window,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(60,60));
    post(window,WM_KILLFOCUS);
    advance(window);
    check(input.released['W'] && input.released[VK_LBUTTON] && !input.held['W'] && !input.dragging &&
        !input.focused && input.dx==0 && input.dy==0,"focus loss left held input or mouse motion");
}

void inactive_relative(Window& window){
    const auto active=GetForegroundWindow();
    RECT clip_before{},clip_after{};
    check(GetClipCursor(&clip_before)!=FALSE,"could not observe clip state");
    window.relative_mouse(true);
    post(window,WM_SETFOCUS);
    advance(window);
    check(!window.input().focused && !window.input().relative && GetForegroundWindow()==active,
        "relative request activated or focused a hidden window");
    post(window,WM_SIZE,SIZE_MINIMIZED);
    advance(window);
    check(!window.input().relative && window.surface().width==0 && window.surface().height==0,
        "minimized request remains active");
    window.relative_mouse(false);
    advance(window);
    check(GetClipCursor(&clip_after)!=FALSE && EqualRect(&clip_before,&clip_after),"inactive request changed system cursor clipping");
    post(window,WM_SYSCOMMAND,SC_CLOSE);
    check(!window.poll(),"the normal system close command was swallowed");
}
}

int main() try{
    Window hidden(L"MAJOTO local input test",320,180,false);
    plain_drag_and_buttons(hidden);
    keyboard_and_focus(hidden);
    inactive_relative(hidden);
    std::cout<<"MouseInput PASS / drag / button press and release / Alt and system keys / focus loss / hidden request / system close\n";
    return 0;
}catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}
