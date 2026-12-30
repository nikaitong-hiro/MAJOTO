# 窗口相对鼠标与按键边沿

`ge::platform::Window::relative_mouse(true)` 请求窗口相对鼠标模式。请求只在窗口可见、有键盘焦点且所属顶层窗口在前台时生效。最小化、失焦、隐藏、进入系统菜单或关闭窗口会释放光标裁剪及隐藏。恢复前台焦点时，保留的请求会重新生效。飞行控制退出、打开游戏内菜单或遇到失焦时若要取消自动重新启用，应调用 `relative_mouse(false)`。

`Input::focused` 表示真实的前台键盘焦点，`Input::relative` 表示实际启用相对模式。相对模式下，`dx` 和 `dy` 是本次 `poll()` 收到的有符号鼠标计数，可在没有按住鼠标按钮时连续移动。切换模式会清空位移并同步当前光标坐标，避免把旧的绝对拖动算成新模式的位移。普通模式继续通过左键或右键拖动计算位移。按钮、滚轮和键盘消息在两种模式中都通过常规 Win32 消息读取。 [Microsoft Raw Input](https://learn.microsoft.com/en-us/windows/win32/inputdev/about-raw-input) · [Microsoft WM_INPUT](https://learn.microsoft.com/en-us/windows/win32/inputdev/wm-input)

`Input::held`、`pressed` 和 `released` 沿用虚拟键索引。左键、右键、中键和两个扩展键分别对应 `VK_LBUTTON`、`VK_RBUTTON`、`VK_MBUTTON`、`VK_XBUTTON1`、`VK_XBUTTON2`。相同 `poll()` 内的短点击同时设置按下和松开边沿。按住键产生的系统自动重复不会重复设置边沿。左右 Alt 也各有自己的状态，`VK_MENU` 会在两侧都松开后释放。系统键仍交给默认窗口过程，使 Alt+F4 和系统菜单保持可用。

Raw Input 只在拥有前台焦点时临时注册鼠标类，不请求后台输入。退出时恢复已有的进程鼠标注册和之前的光标裁剪，并配平光标显示计数。相对模式只读取相对型 HID 位移，绝对型设备仍可使用普通指针消息。 [Microsoft RegisterRawInputDevices](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-registerrawinputdevices)

独立 `MouseInputTest` 在隐藏窗口通过本地消息验证拖动、鼠标按键边沿、Alt、失焦、系统关闭和后台请求不抢焦点、不裁剪光标。测试不模拟全局硬件输入，也不弹出或聚焦窗口。真实 HID 的连续移动可在可见窗口接入后手动验证。
