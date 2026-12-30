# 多模型开发助手 · 0.7

引擎默认没有模型连接。启动编辑器、试玩、打包和独立运行游戏均无需模型。点击“AI 开发助手”进入面板。离线演练使用固定输入和固定建议，网络请求数为零。演练可以修改未保存的场景，灯光与换桥可分两次撤销。

## 项目修改如何生效

- 灯光的日间、逆光和雨后预设可以单独生效、撤销、保存和打包。手动修改也沿用场景历史。
- 演练中的换桥将桥面替换为带交叉支撑的金属构件，保持对象 ID 和外部引用。桥身仍按单个冲量阈值判定断裂。支撑杆只参与显示。
- 换桥与 C++ 阈值声明依赖彼此，二者显示在同一预览中。拒绝会丢弃整组候选。修改文档或撤销其他操作后，旧预览过期。即使恢复到相同内容，也须重新预览。每次提交先在副本上校验，所有检查通过后一次性替换文档。
- 允许的 C++ 建议是 bridgeLimitNs 常量，编辑器按模板生成 BridgePolicy.hpp。启用状态和阈值保存在项目里，手动调整阈值会同步改变声明。确认后可以导出到源场景旁的同名新文件，已有文件不会被覆盖。导出的副本独立于撤销历史。运行包直接使用阈值，不需要编译器。模型不能执行脚本、选择外部路径或写入任意源码。
- “断开全部模型”清空本次会话的路由与授权，丢弃未提交建议和迟到的回复。已经发出的数据无法撤回。重新指定配置启动会再次读取该文件中的授权。

## 连接开发者指定的服务

仅在主动传递 --models 时读取指定的 UTF-8 无 BOM 配置。请使用自己核对过的配置，存放在项目源文件树外。编辑器启动时不发送请求。点击“发送指令”后，指定服务才会收到内容。以下示例中的模型和地址都是占位值。端口没有预置服务。

~~~text
project "F:/GameEngine/Content/ValleyBridge.ge"
route scene chat http://127.0.0.1:9001/v1/chat/completions scene-local -
route code text http://127.0.0.1:9002/suggest code-local -
route material chat https://model.example.invalid/v1/chat/completions material-v1 GE_AI_MATERIAL
route debug text https://model.example.invalid/explain debug-v1 GE_AI_DEBUG
allow scene chat http://127.0.0.1:9001/v1/chat/completions scene-local - Input prompt
allow scene chat http://127.0.0.1:9001/v1/chat/completions scene-local - Scene properties
~~~

~~~powershell
.\bin\MAJOTOEditor.exe --source "F:\GameEngine\Content\ValleyBridge.ge" --models "F:\MyConfigs\valley.cfg"
~~~

project 是规范化后的源场景绝对路径，区分大小写并使用正斜线。示例会打开指定源场景，按保存会写回该文件。若省略 --source，项目为运行包内 bin/Workspace/ValleyBridge.ge 的绝对路径。项目路径用于本机匹配，默认不会加入请求正文。

route 每行依次指定任务、协议、完整地址、模型标识和凭证环境变量名。无凭证时填短横线。只接受显式端口的 127.0.0.1 明文回环地址或 HTTPS 地址。禁用 HTTP 重定向和 Cookie。HTTPS 可使用名称以 GE_AI_ 开头的环境变量，其值只加入认证头。禁止将凭证填入指令、配置或地址。当前只拦截若干常见凭据模式，不能识别任意秘密。

allow 重复写明接收方，并指定来源目录和数据类型。目标服务、协议、模型和凭证配置完全一致时，匹配的目录和类型才可自动发送。未覆盖的请求会显示接收方、来源以及项目数据，默认拒绝，可当次放行。不同任务路由如连接同一接收方，会共享该接收方的数据授权。配置不支持任意文件读取。

| 逻辑来源 | 数据类型 | 实际内容 |
|---|---|---|
| Input/Command | prompt | 输入框的当次指令 |
| Scene/Bridge | properties | 桥 ID、阈值、光照中的有关字段 |
| Materials/Deck | surface | 当前桥面粗糙度 |
| Code/BridgePolicy.hpp | cpp | 生成的数值声明或待填写的声明模板 |
| Derived/Scene | summary | 加固建议摘要，同时沿用原指令和场景字段的授权 |

## 协议及测试

chat 发送包含 model、messages 和 stream=false 的 JSON，从 choices[0].message.content 读取回复。text 发送含 model 和 input 的 JSON，读取字符串字段 output。仅接受 HTTP 200，响应上限 64 KiB。每次发送独立检查。应用不维护自动重试队列，手动重发会重新检查。场景任务收到 REPLACE 时会向编程任务转交受限摘要和原指令等必要内容，编程任务缺失或被拒绝时不应用换桥。

| 任务 | 允许的单条回复 |
|---|---|
| scene | LIGHT 0、LIGHT 1、LIGHT 2 或 REPLACE |
| code | LIMIT 加 1000 至 50000 的整数 |
| material | ROUGHNESS 加 0.08 至 1 的数值 |
| debug | 只显示诊断文本 |

源码构建后运行下列命令。第一项启动仅绑定回环地址的短时 HTTP 夹具。第二项以隐藏窗口测试编辑器、异步模拟协作、审批及独立游戏一致性。

~~~powershell
.\out\build\win64\bin\Release\EngineTests.exe assistant
ctest --preset release -R Distribution.Isolated
~~~

连接器已通过本机模拟服务验证。实际模型生成质量、云端服务兼容性、模型推理性能和显存消耗尚待指定服务授权后单独测试。测试中的历史、附件和重试使用构造的输入片段，产品没有自动上传历史、任意附件、源目录或日志的功能。
