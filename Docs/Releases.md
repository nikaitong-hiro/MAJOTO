# MAJOTO 发行流程

版本号来自顶层 CMakeLists.txt 的 project(MAJOTO VERSION …) 声明。稳定版本使用 v主版本.次版本.修订号。构建要求和测试入口见 [README](../README.md)。代码采用 [MIT](../LICENSE)。地理数据另见 [NOTICE](../NOTICE.md)。

普通构建与验证只在本地运行。发布工作站在本地的 out/GitHubRelease.json 指明仓库、登录名与 GitHub CLI 路径，且 enabled 为 true 时，执行 `./Tools/Verify.ps1 -Configuration release` 或完整验证可自动发布新的稳定版本。工作站配置不进入 Git。登录使用系统凭据管理器。去掉该配置或使用 `-LocalOnly` 即可关闭上传。单独执行 cmake --build 不发布。

1. 核对 Tools/PublishFiles.txt 的文件路径和数据摘要。加入新源文件要同步更新清单，测试用例使用的极小遗留格式样本列在清单中。未列出的本地文件不会上传。
2. 执行构建与 CTest。拒绝测试失败、跳过、文件变动和版本倒退。为 Windows 发行创建独立的空安装目录，打包时只导入 CMake 的安装结果。
3. 核对登录身份、远端仓库和公开状态。每次从 main 的最新提交开始，保留仓库历史。普通推送遇到并发写入即停止，不强推。创建版本标签和 GitHub Release 草稿，上传 Windows x64、源码与 SHA256SUMS.txt。核实附件后再公开。
4. 已公开的版本保持原状。版本号不变的后续调试不会重复发布。若网络异常发生在上传中途，保留原提交和草稿，核对记录后重试。不同版本的源码和发行记录可从 Releases 查阅。

发行包不包含完整游戏、用户配置、密钥、开发日志、外部授权素材和本地编译缓存。Windows 附件解压后从 bin 目录运行，保持着色器和示例数据的相对位置。

## 发布工作站

维护者需要 Python 3.11 或更新版本、Git 和已登录的 GitHub CLI。工作站只允许向已配置账号名下现有的公开 MAJOTO 仓库发布。使用专用工作目录，不要将来自外部的构建脚本交给已登录的工作站执行。

本地配置文件位于 `out/GitHubRelease.json`。下例默认关闭。启用前把 `account`、`repository`、`cli` 和 `head` 改成对应账号、仓库、GitHub CLI 可执行文件绝对路径和已经审查的 main 提交完整 ID。不要把访问令牌写到配置文件中。

```json
{
  "enabled": false,
  "account": "OWNER",
  "repository": "OWNER/MAJOTO",
  "cli": "D:/Tools/gh.exe",
  "head": "REVIEWED_MAIN_COMMIT"
}
```

初始配置完成后，脚本会记录上次发布的提交与文件清单。远端 main 出现预期之外的更新时应先审查并合并这些改动，再更新本地记录。清单每行使用数据文件的 SHA-256 或源码的减号标识，后接两个空格和相对路径。不得将游戏素材列入引擎清单。

若 GitHub 接口暂时未返回草稿或附件，脚本会等待后再次查询。网络恢复后可在原工作目录重新执行发布流程。保留 `out/releases/v版本号` 的状态与附件，已推送的标签和正式版不会被覆盖。
