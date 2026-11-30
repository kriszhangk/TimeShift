# TimeShift — 程序时间虚拟化

[下载最新便携版](https://github.com/kriszhangk/TimeShift/releases/latest)

<img src="docs/icon.png" width="64" align="right" alt="TimeShift">

选择监控一个目录（**含所有子文件夹**，也支持盘符根），或按完整路径指定**一个/多个 EXE**。
匹配的新进程及其子进程（可关闭传播）会被注入 Hook DLL，让它们通过 Windows 常规 API
读到的“系统时间”变成你指定的那个时刻。

- `GetLocalTime` / `GetSystemTime` / `GetSystemTimeAsFileTime` / `GetSystemTimePreciseAsFileTime`
- `GetSystemTimeAdjustment(Precise)` / `NtQuerySystemTime`
- C 运行库的 `time()` / `_time32()` / `_time64()`
- C++ 的 `std::chrono::system_clock::now()`（经由 UCRT）
- .NET 的 `DateTime.Now/UtcNow`（经由 `GetSystemTimeAsFileTime`，注入足够早时生效）

支持两种语义：

| 模式 | 效果 |
|------|------|
| `offset`（默认） | 从你指定的时刻开始，时间**照常往前走**：12:00:00 → 12:00:01 → … |
| `freeze` | 时间**冻结**在你指定的时刻，每次读取都一样 |

> 本工具面向**软件测试/兼容性验证**：验证程序在特定日期下的行为（证书过期、跨年、闰年、时区、试用期逻辑等）。
> 它只影响被注入的进程，不会修改 Windows 系统时钟。
> 带内核级反作弊/保护的进程无法注入，这是设计使然。

---

## 1. 图形界面（推荐）

![TimeShift 图形界面](docs/gui.png)

运行 `bin\x64\TimeShiftGui.exe`：

编译后双击项目根目录的 `StartTimeShift.cmd`，或直接运行 `bin\x64\TimeShiftGui.exe`。
便携包解压后也可用同一个启动脚本；脚本优先选择同目录的程序，不需要安装到固定路径。
如果日志显示低完整性，请从桌面或资源管理器重新启动；需要操作管理员程序时，以管理员身份运行。

1. **监控目标**：先在下方选择 **选择目录** 或 **指定 EXE（可多选）**，再点“浏览...”。目录模式包含子目录；EXE 模式仅匹配选中的完整路径。
2. **目标时间**：左侧填日期（`YYYY-MM-DD`）、右侧填时间（`HH:MM:SS` 或 `HH:MM`），按**本机时区**解释。
3. **模式**：`偏移（时间继续流逝）` 或 `固定（冻结在该时刻）`。
4. 需要时勾选“同时注入子进程”，并调整：
   - **轮询间隔**（默认 10ms，越小越灵敏）；
   - **延时注入**（毫秒，检测到进程后等多久再注入，0 = 立即）；
   - **注入上限**（成功注入多少个进程后自动停止监控，0 = 不限）。
5. 点 **开始监控**，之后新启动且匹配所选目录或 EXE 的程序都会生效；日志区会显示每条注入记录和 `成功 / 失败` 计数。
6. 点 **测试注入**：目录模式会复制探针验证“监控 → 注入 → 时间生效”；EXE 模式仅验证注入引擎，再手动启动选中的 EXE 确认效果。
7. 点 **停止监控** 随时停止；关闭窗口也会停止监控。

界面第一条日志会显示当前权限，例如：

- `权限: 管理员，高完整性`：最好，能注入以管理员身份运行的程序；
- `权限: 标准用户，中完整性`：能注入普通程序，注入不了管理员程序；
- `权限: 标准用户，低完整性（受限）`：**注入不了普通程序**，通常是程序从受限的终端/沙箱里启动的，请从桌面重新以管理员身份运行。

状态行右侧的 **以管理员身份重启** 会对当前正在运行的程序请求 Windows UAC 提权，
无需安装到固定目录。确认 UAC 后，新窗口会保留当前目录/EXE 列表、时间、模式、子进程开关、
轮询间隔、延时、注入上限、日志路径和监控状态。取消或失败时原窗口继续运行，日志与状态行会显示原因。
低完整性环境同样会请求提权；若 Windows 拒绝请求，请从资源管理器右键当前程序，以管理员身份运行。

日志前缀含义：

| 前缀 | 含义 |
|------|------|
| `[+]` | 已成功注入 |
| `[-]` | 注入失败，后面跟着原因（如错误 5、32 位助手失败） |
| `[!]` | 检测到目标但跳过（无法打开进程、缺少 32 位组件等） |

界面下方参数会保存在 exe 同目录的 `TimeShiftGui.ini`，下次启动自动带出。

也支持命令行预填并自动开始（方便做桌面快捷方式）：

```bat
TimeShiftGui.exe --dir D:\TestDir --time "2020-05-01 12:00:00" --mode freeze --start
TimeShiftGui.exe --dir D:\TestDir --time "2020-05-01 12:00:00" --start --log D:\timeshift-gui.log
```

`--log <文件>` 会把界面日志同时追加写入文件，排查问题时很方便。

---

### 界面状态

默认**跟随系统主题**；点击标题栏右侧的月亮 / 太阳图标可在**浅色 / 深色**之间切换（160ms 颜色过渡，切换后记住选择）。

运行中，状态胶囊变绿、开始按钮禁用、输入区置灰，状态行显示已运行时长和计数。
连续注入多个进程时，日志会自动滚动到底部。

### 选择目录或指定一个/多个 EXE

![指定多个 EXE](docs/gui-exe.png)

在“监控目标”输入框下方，**选择目录 / 指定 EXE（可多选）** 是互斥的两种模式，只能选择其中一种。
选择 **指定 EXE（可多选）** 后，点击“浏览…”打开文件选择器，使用 Ctrl / Shift 选择多个 `.exe`。
也可在“监控目标”输入框填写完整路径，多个文件用 ` | ` 分隔，例如：

```text
D:\Apps\AppA.exe | E:\Other Apps\AppB.exe
```

监控会按文件的完整路径精确匹配：同文件夹中的其他程序、其他文件夹的同名 EXE 不受影响。
默认仍会向选中程序创建的子进程传播；如果只需要选中的 EXE 生效，取消“同时注入子进程”。
选中的 EXE 启动自己的新实例时，该实例仍会按文件监控规则生效。
切换回目录模式时，点击下方的 **选择目录**，再点击“浏览…”选择目录。选择会保存到 GUI 设置，下次自动恢复。
仍然只处理开始监控后新启动的进程；已经打开的程序需要重新启动。
EXE 模式的“测试注入”仅检查注入引擎，不会主动启动用户选中的程序；请手动启动目标确认效果。

## 2. 命令行版本

### 2.1 监控目录

把 `config.ini` 放到 `TimeShift.exe` 同目录（或任意位置用 `--config` 指定），修改：

```ini
[TimeShift]
WatchDir=D:\TestDir
TargetTime=2020-01-01 10:00:00
Mode=offset
IncludeChildren=1
PollIntervalMs=10
```

然后（建议以管理员身份运行，以便注入其他用户的进程）：

```bat
bin\x64\TimeShift.exe
```

或者全部用命令行：

```bat
bin\x64\TimeShift.exe --dir D:\TestDir --time "2020-01-01 10:00:00" --mode offset
```

之后**双击 / 从命令行启动 `D:\TestDir` 里的 exe**，监控程序会在几毫秒内发现它并注入：

```
[18:41:18.103] [+] PID 14028  D:\TestDir\app.exe  (x64)
```

### 2.2 指定 EXE 文件

```bat
bin\x64\TimeShift.exe --exe "D:\Apps\AppA.exe" --time "2020-05-01 12:00:00" --mode freeze
bin\x64\TimeShift.exe --exe "D:\Apps\AppA.exe" --exe "E:\Other Apps\AppB.exe" --time "2020-05-01 12:00:00" --no-children
```

`--exe` 可以重复指定，支持不同目录以及 x64 / x86 混合选择。路径必须是已存在的 `.exe` 文件，
可用绝对路径或相对当前工作目录的路径。界面也支持同样的重复 `--exe` 参数。

配置文件可重复写 `Exe=`：

```ini
[TimeShift]
Exe=D:\Apps\AppA.exe
Exe=E:\Other Apps\AppB.exe
TargetTime=2020-05-01 12:00:00
Mode=freeze
IncludeChildren=0
```

目录与文件是两种监控方式。命令行第一次 `--exe` 会替换配置中的目录或文件列表，后续 `--exe` 追加；
`--dir` 会切回目录模式并清空之前的文件选择。配置中非空的 `WatchDir=` 切回目录模式，
`Exe=` 则切换为文件模式并追加文件；建议每份配置仅使用其中一种方式。

### 2.3 直接启动一个程序（零竞态）

```bat
bin\x64\TimeShift.exe run --time "2020-01-01 10:00:00" -- D:\TestDir\app.exe
bin\x64\TimeShift.exe run --wait --time "2020-01-01 10:00:00" -- cmd.exe /c date /t
```

`run` 模式用 `CREATE_SUSPENDED` 创建目标、注入完成后再恢复主线程，
所以目标进程**第一条指令执行前** Hook 就已经就位，不存在竞态，适合验证“程序启动瞬间读时间”的场景。

### 2.4 参数速查

| 参数 | 说明 |
|------|------|
| `--dir <目录>` | 要监控的目录 |
| `--exe <文件>` | 精确监控一个 EXE，可重复传入指定多个文件 |
| `--time <时间>` | 目标时间，如 `"2020-01-01 10:00:00"`；加 ` UTC` 后缀或末尾 `Z` 表示 UTC |
| `--mode offset\|freeze` | 时间流逝 / 冻结 |
| `--interval <毫秒>` | 进程轮询间隔，默认 10 |
| `--delay <毫秒>` | 检测到新进程后延时多久再注入，默认 0（立即） |
| `--max-injections <N>` | 成功注入 N 个进程后自动停止监控，默认 0（不限） |
| `--no-children` | 不向子进程传播 |
| `--log <文件>` | 日志文件 |
| `--log-level 0\|1\|2` | 2 时会为每个目标进程在 `%TEMP%\TimeShift\hook-<pid>.log` 写详细日志 |
| `--wait` | `run` 模式下等待目标退出 |
| `--config <文件>` | 指定配置文件 |
| `--help` / `--version` | 帮助 / 版本 |

---

## 3. 编译与验证

需要 Visual Studio 的 C++ 生成工具（MSVC，x64 + x86 组件）。仓库自带 `build.ps1`，
它会用 `vswhere` 找到已安装的 Build Tools：

```powershell
powershell -ExecutionPolicy Bypass -File build.ps1        # 编译 x64 和 x86
powershell -ExecutionPolicy Bypass -File build.ps1 -Clean # 清空重编
```

产物在 `bin\` 下：

```
bin\x64\TimeShiftGui.exe         图形界面
bin\x64\TimeShift.exe            监控/注入主程序（x64）
bin\x64\TimeShiftHook64.dll      注入到 64 位目标进程的 Hook DLL
bin\x64\TimeProbe.exe            测试探针（64 位）
bin\x86\TimeShiftHook32.dll      注入到 32 位目标进程的 Hook DLL
bin\x86\TimeShiftInject32.exe    由主程序调用、负责向 32 位目标注入的助手
bin\x86\TimeProbe32.exe          测试探针（32 位）
```

自动化验证（会真的启动程序、注入、检查时间）：

```powershell
powershell -ExecutionPolicy Bypass -File test.ps1
# 无桌面环境（CI）跳过 GUI 集成检查
powershell -ExecutionPolicy Bypass -File test.ps1 -SkipGui
```

手工验证：

```powershell
# 1) 直接运行探针（真实时间）
bin\x64\TimeProbe.exe

# 2) 注入后运行（应显示 2020-05-01 12:00:00 本地时间，UTC 值取决于本机时区）
bin\x64\TimeShift.exe run --wait --time "2020-05-01 12:00:00" -- bin\x64\TimeProbe.exe

# 3) 冻结模式：两次采样时间完全相同
bin\x64\TimeShift.exe run --wait --mode freeze --time "2020-05-01 12:00:00" -- bin\x64\TimeProbe.exe --loop 2 --sleep 1200

# 4) 子进程传播：子进程同样看到假时间
bin\x64\TimeShift.exe run --wait --time "2020-05-01 12:00:00" -- bin\x64\TimeProbe.exe --spawn-child

# 5) 32 位目标
bin\x64\TimeShift.exe run --wait --time "2020-05-01 12:00:00" -- bin\x86\TimeProbe32.exe
```

真实程序验证（把 `cmd.exe` 复制进监控目录）：

```bat
copy C:\Windows\System32\cmd.exe D:\TestDir\
D:\TestDir\cmd.exe /c "timeout /t 1 >nul & date /t & time /t"
```

---

## 4. 工作原理

```
 TimeShiftGui.exe / TimeShift.exe
 └─ TsEngine（src/common/ts_engine.cpp）
     ├─ NtQuerySystemInformation(SystemProcessInformation) 每 10ms 快照一次进程表
     │   └─ 发现新 PID → OpenProcess → QueryFullProcessImageName
     │        └─ 路径在监控目录内？
     │             ├─ 64 位目标：CreateRemoteThread(LoadLibraryW) 注入 TimeShiftHook64.dll
     │             └─ 32 位目标：启动 TimeShiftInject32.exe 向其注入 TimeShiftHook32.dll
     │                  （64 位进程无法把 32 位 DLL 注入 WOW64 进程）
     ├─ 注入前创建命名共享内存 Local\TimeShiftCfg.<pid>，保存目标时间/偏移/模式
     └─ 注入前创建命名事件 Local\TimeShiftReady.<pid>，Hook 装好后置位
```

Hook DLL 内部：

1. `DllMain` 只做最小工作，另起线程读取共享内存配置；
2. **IAT Hook**：枚举进程内所有模块的导入表，把指向时间 API 的表项改写到自己的实现，
   原地址记录下来以便必要时转发（不修改目标代码段，不需要反汇编引擎）；
3. 同时 Hook `GetProcAddress`，让运行期动态解析到的 `GetSystemTime*` / `time` 也返回 Hook 函数；
4. Hook `LoadLibrary*`，新模块加载后立刻补一遍 IAT；
5. 后台线程每 400ms 再补一遍，覆盖延迟加载的 DLL；
6. Hook `CreateProcessW/A`：把子进程以挂起方式创建 → 注入 → 按调用方原意恢复，
   保证子进程从第一条指令起也看到假时间；
7. 递归保护：每个 Hook 都有线程局部深度计数，超过阈值直接转发给原函数，避免栈溢出。

时间换算：`fake = real + (target - real@启动时刻)`（offset）或 `fake = target`（freeze）；
`GetLocalTime` 用 `SystemTimeToTzSpecificLocalTimeEx` 按目标时刻所在的夏令时规则把 UTC 转成本地时间。

---

## 5. 为什么没有注入？

先看界面日志最上面的 **权限** 行，再点 **测试注入**。自检分两步，结论行是 `PASS` / `PARTIAL` / `FAIL`：

| 自检输出 | 含义 |
|----------|------|
| `引擎: PASS` + `目录: PASS` + `PASS` | 注入内核和目录监控都正常，问题在目标程序本身（见下表） |
| `引擎: PASS` + `目录: 跳过（错误 5）` + `PARTIAL` | 注入内核正常，只是 TimeShift 对该目录没有写权限（自检无法放探针），不影响监控目录里已有的 exe |
| `引擎: FAIL` | 注入内核失败，看后面的原因（缺 `bin\x86`、被安全软件拦截等） |

| 现象 | 原因 / 解决 |
|------|-------------|
| 日志顶部是 `低完整性（受限）` | **最常见原因**。程序是从受限的工作目录/终端启动的，Windows 不允许低完整性进程向普通程序写入，注入必然失败。点击“以管理员身份重启”并确认 UAC；请求失败时，从资源管理器右键当前程序，以管理员身份运行。 |
| `[!] ... 无法打开进程（错误 5）` | 目标以更高权限运行，或 TimeShift 自身权限不足。以管理员身份运行 TimeShift。 |
| `[-] ... 远程线程注入失败（错误 5）` | 同上，权限/完整性级别不足。 |
| 日志里完全没有该进程的记录 | 进程不是在监控目录（含子目录）里启动的。很多安装包、游戏启动器会把自己复制/释放到 `%TEMP%` 再运行，真正的进程路径并不在所选目录里。 |
| 程序在点“开始监控”**之前**就已经打开 | 只对开始监控之后新启动的进程生效，关掉重新启动即可。 |
| `[-] ... 32 位注入助手失败（退出码 4）` | 注入助手能打开目标，但目标内部加载 Hook DLL 失败：目标可能带自保护、或 TimeShift 权限低于目标。先确认日志首行是 `管理员，高完整性`；新版 `[-]` 行会附带目标完整性/安全缓解策略提示。 |
| 有 `[+]` 但程序仍显示真实时间 | 程序不读 Windows 常规时间 API：可能直接读 `KUSER_SHARED_DATA`、走内核驱动/反作弊，或时间由服务器下发。 |
| 监控的是快捷方式或联接点（junction） | 进程的真实路径是链接目标，请直接监控目标目录。 |

已经处理的边界：盘符根（`D:\`）、任意层级子目录、中文/空格路径、8.3 短文件名、同名不同大小写。

命令行版同样可以用 `run` 模式做自检：

```bat
bin\x64\TimeShift.exe run --wait --time "2020-05-01 12:00:00" -- bin\x64\TimeProbe.exe
```

---

## 6. 已知限制

1. **监控模式存在启动竞态**：进程从创建到被注入大约需要 1–15ms，
   如果目标在 `main` 一开始就读时间（例如 `cmd /c date /t`），可能已经读到真实时间。
   - 需要严格保证时用 `run` 模式（先挂起再注入），或图形界面里把轮询间隔调小（2–5）。
2. **只覆盖常规用户态 API**：直接读 `KUSER_SHARED_DATA`、自带反调试/自校验的代码、内核驱动不受影响。
3. **文件时间戳仍是真实时间**：工具只改“读时钟”的 API，不拦截文件系统。
4. **反作弊/受保护进程无法注入**（PPL、内核反作弊），注入会被拒绝，日志里会显示失败。
5. **32 位目标**需要 `bin\x86` 下的两个文件，且需要能创建进程（普通用户即可，管理员更稳）。
6. **低完整性运行时**无法注入普通程序：从受限工作目录（沙箱、远程终端等）启动的程序会拿到低完整性令牌，
   日志会显示 `[!] ... 无法打开进程（错误 5）`。点击“以管理员身份重启”；若请求被系统拒绝，从资源管理器右键当前程序，以管理员身份运行。
7. 某些安全软件可能把“远程线程注入”判为可疑行为，测试机可自行加白名单。
8. 图形界面停止监控时会等待正在进行的注入结束，极端情况下可能卡住 1–2 秒。

---

## 7. 目录结构

```
TimeShift/
├─ build.ps1              一键编译（x64 + x86）
├─ StartTimeShift.cmd     启动本地编译或便携包中的 GUI
├─ config.ini             命令行版配置示例
├─ test.ps1               自动化验证脚本
├─ tests/                 时间/路径回归与指定 EXE 集成测试
├─ docs/                  界面截图
├─ src/
│  ├─ common/             共享内存配置、时间解析、注入、监控内核（ts_engine）、路径工具
│  ├─ hook/               Hook DLL（IAT 引擎 + 时间 API + 子进程传播）
│  ├─ monitor/            命令行主程序
│  ├─ gui/                Win32 图形界面（ui.rc + main.cpp）
│  ├─ inject32/           32 位注入助手
│  └─ probe/              时间探针
├─ tools/                 开发期辅助（截屏 / 模拟点击 / 完整性查询，不随主程序编译）
└─ bin/                   编译产物
```

## 8. 开发与自动构建

每次推送和 Pull Request 都会通过 GitHub Actions 在 Windows 上编译 x64 / x86，
运行时间/路径解析、界面单选与管理员重启请求回归测试，以及进程注入集成测试。成功后可在 Actions 的 Artifacts 中下载便携包。
管理员重启回归测试使用模拟的 Windows Shell 启动接口，验证 UAC 请求与取消/失败反馈，不会自动确认 UAC。
GUI 进程监控集成测试需在本地桌面会话中运行；低完整性环境下自检按钮可能因错误 5 无法启动目录探针，
此时可用 `test.ps1 -SkipGuiSelfTest` 单独跳过按钮测试（其余 GUI 检查仍运行）。加 `build.ps1 -Tools` 还会编译自检按钮的自动化工具。

时间输入接受 `YYYY-MM-DD`、`YYYY-MM-DD HH:MM`、`YYYY-MM-DD HH:MM:SS`，
也支持 `T` 分隔符与 1–3 位小数秒（`.1` 表示 100 毫秒），末尾可加 `Z`、` UTC` 或 ` LOCAL`。
无效日期、不完整时间、尾随文本和非法数值参数会报错；`--` 后的所有参数原样交给目标程序。

`bin/`、`build/`、运行日志及本地设置不会提交到仓库。示例配置为 `config.ini`；
命令行默认从 exe 所在目录读取它，也可用 `--config` 指定项目根目录的配置文件。
