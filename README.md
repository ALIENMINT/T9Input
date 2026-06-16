![示意图](example.png)
# T9Input

T9Input 是一个 Windows 数字小键盘九宫格中文输入工具。
该程序旨在满足有时无法双手打字需求，比如在一些场合下，用**右手**🤓☝️方便地打字。


## 实现逻辑
使用`Codex`开发
程序使用原生 `Win32` `C++` 编写，以 `librime` 和`wan-xiang`提供中文候选，并保留轻量原生词库作为拼音显示与离线回退引擎。
**全局Hook + 模拟输入**
*软件为普通后台托盘程序，非正式IME输入法，**不会影响**原来输入法的使用，也无需安装到系统输入法中。*


## 如何使用？
*首次启动会编译万象词典，通常需要数秒至十几秒。*
| 功能 | 默认按键 |
|---|---|
| 开关 T9 | 小键盘 `/ + NumLock` |
| 删除 | 小键盘 `7` |
| 分词 | `NumLock` |
| 选择候选 |小键盘 `0 . + - * /` |
| 翻页 | 方向键`↑↓`或 Page Up / Page Down |

没在打字且不处于联想词状态时，标点对应：
|小键盘按键|标点&符号|
|---|---|
| `/` | `，` |
| `*` | `。` |
| `-` | `？` |
| `+` | `！` |
| `.` | `.`|
| `0` | `space空格` |

- *开启T9要确保NumLock键处于**打开**状态。T9开启后会截获所有小键盘输入（包括NumLock）*
- *关闭T9使用相同操作，或者键入主键盘的字母T9便会自动关闭。*

自定义快捷键、映射表等其他功能请**右键托盘程序**图标查看。



## 构建

需要 Windows 10/11 x64、PowerShell 5.1 或更高版本、Python 3，以及以下任一
C++ 工具链：

- Visual Studio 2022 + CMake
- LLVM `clang++` 和 `llvm-rc`

依赖被固定到已记录的提交版本：

```powershell
.\scripts\setup-dependencies.ps1
.\app\scripts\build.ps1
```

构建用户发布目录：

```powershell
.\app\scripts\publish.ps1
```

同时生成用户运行包和对应词库源码包：

```powershell
.\scripts\package-artifacts.ps1
```

用户运行包内置全部运行所需词库，无需联网下载。


## 仓库内容

- `app/src/`：程序与输入引擎实现
- `app/include/`：头文件
- `app/rime/`：精简 T9 Rime 方案
- `app/tests/`：核心、分词与 Rime 烟雾测试
- `app/tools/`：原生回退词库构建器
- `scripts/setup-dependencies.ps1`：下载固定版本的第三方构建依赖
- `scripts/package-artifacts.ps1`：生成运行包和对应词库源码包

## 第三方项目

本项目依赖 [librime](https://github.com/rime/librime)、[万象拼音](https://github.com/amzxyz/rime-wanxiang)和[雾凇拼音](https://github.com/iDvel/rime-ice)。详细来源、固定版本、修改说明和
许可证见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)。

## License

T9Input 自有源码以 GPL-3.0-only 发布，见 [LICENSE](LICENSE)。第三方作品继续
适用各自许可证，文本位于 `LICENSES/`。项目版权说明见 [COPYRIGHT.md](COPYRIGHT.md)。
