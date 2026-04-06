# lmprBrainFuckCompiler

一个面向 Windows x86 的 Brainfuck 编译器（实验性）。

这个项目是为了参加学校“十行代码”比赛。它同时承担两条路线：

- `PE` 后端：正规实现方法，重点是 PE 结构、导入表、节布局、运行时内存与可维护性
- `PEB` 后端：安全研究方向，重点是 PEB、导出表解析、动态 API 解析、shellcode 风格启动过程、花指令、加壳等

项目还自带一个解释执行的 REPL，可以作为语义参考和调试工具。

本项目为比赛专门编译的bf-compiler.exe采用PE后端并默认开启O2优化。

## 特性

- 支持 Brainfuck 基础指令：`+ - < > [ ] , .`
- 前端会把源码解析成 IR，并在括号不匹配时给出行列定位
- 支持 `-O2` 基础优化
  - 合并连续的 `+ - < >`
  - 识别 `[-]` / `[+]` 并优化为 `SetZero`
- 支持三种原生生成模式
  - `PE`：传统导入表方案，比赛默认后端
  - `PEB`：运行时从 PEB 找 `kernel32`，动态解析 API
  - `PE-DBG`：在 `PE` 基础上插桩，用于定位超时和指针越界
- 支持交互式 Brainfuck Shell

## 后端路线

### PE

`PE` 后端是本项目的正规实现，也是当前比赛提交默认使用的后端。

当前特点：

- 使用导入表导入 `kernel32.dll`
- 使用 `GetStdHandle / ReadFile / WriteFile / VirtualAlloc / ExitProcess`
- 生成多节 PE
  - `.text`：代码
  - `.idata`：导入表与导入名称
  - `.bss`：运行时的元数据槽位
- BF tape 在运行时通过 `VirtualAlloc` 申请
- 输入 / 输出基于 `ReadFile / WriteFile`
  - 输出时每次写 1 字节
  - 输入时每次读 1 字节；如果读取失败或没有读到 1 字节，则当前 cell 写回 `0`

相关知识点：

- DOS Header / NT Header / Section Header
- Import Directory / IAT / ILT
- RVA / VA / FileAlignment / SectionAlignment
- VirtualAlloc / 进程虚拟内存布局

### PEB

`PEB` 后端目的是安全研究，风格较为激进，且是实验性的，~~如果希望赤石可以使用这个后端~~。

当前特点：

- 构建时先汇编 `src/utils/shellcode.asm`
- 再自动转成字节数组头文件注入 C++
- 启动时从 PEB 取 `kernel32.dll`
- 手动遍历导出表定位 `GetProcAddress`
- 再动态解析 `GetStdHandle / WriteFile / ReadFile / ExitProcess`
- 入口先执行一个 XOR 自解密 stub，再跳入真正的 shellcode prologue
- BF 运行时使用固定 scratch/tape 区布局
  - `0x407FEC`：缓存 `kernel32` 基址
  - `0x407FF0`：缓存 `ExitProcess`
  - `0x407FF4`：缓存标准输出句柄
  - `0x407FF8`：缓存标准输入句柄
  - `0x407FFC`：缓存入口 `ESP`
  - `0x408000`：Brainfuck tape 起始地址
- 输入 / 输出基于 `ReadFile / WriteFile`
  - 输出时每次写 1 字节
  - 输入时每次读 1 字节；如果读取失败或没有读到 1 字节，则当前 cell 写回 `0`

相关知识点：

- PEB / LDR 链表
- Export Address Table
- API hashing
- call-pop 字符串技巧
- shellcode 风格入口逻辑
- 自解密 stub / 简单壳
- 固定 VA 布局与手写最小 PE

## 架构

整体流程：

```text
Brainfuck 源码 -> Frontend(IR) -> Optimizer -> Backend(PE / PEB / PE-DBG) -> Windows EXE
```

模块说明：

- `src/frontend.*`
  - 负责解析 Brainfuck 源码
  - 生成统一的 IR
- `src/optimizer.*`
  - 对 IR 做简单 peephole 优化
- `src/backend_pe.*`
  - 生成传统导入表风格的 PE
  - 包含 `PE-DBG` 插桩版本生成逻辑
- `src/backend_peb.*`
  - 生成带 shellcode prologue、XOR 自解密 stub、固定 scratch/tape 布局的 PEB 风格 PE
- `src/interpreter.*`
  - REPL 和解释器
- `src/utils/shellcode.asm`
  - PEB 后端使用的汇编入口模板
  - 负责从 PEB 找 `kernel32`、解析 API、初始化标准输入输出句柄
- `src/utils/bin_to_header.py`
  - 把汇编产物 `.bin` 转为 C++ 头文件

## 依赖

构建需要：

- CMake 3.15+
- C++17 编译器
  - 推荐 MSVC
- Python 3
- NASM
  - 用于把 `shellcode.asm` 自动汇编为 PEB 后端使用的字节数组

## 构建

```powershell
cmake -S . -B cmake-build-release -DCMAKE_BUILD_TYPE=Release
cmake --build cmake-build-release --config Release
```

构建后会生成：

```text
cmake-build-release/Release/bfc.exe
cmake-build-release/Release/bf-compiler.exe
```

其中比赛版 `bf-compiler.exe` 会在构建结束后自动复制到项目根目录：

```text
./bf-compiler.exe
```

## 使用

查看帮助：

```powershell
.\cmake-build-release\Release\bfc.exe --help
```

编译为默认模式（标准构建默认是 `PEB`）：

```powershell
.\cmake-build-release\Release\bfc.exe hello.bf -o hello.exe
```

指定 `PE` 模式：

```powershell
.\cmake-build-release\Release\bfc.exe hello.bf -c pe -O2 -o hello_pe.exe
```

指定 `PEB` 模式：

```powershell
.\cmake-build-release\Release\bfc.exe hello.bf --config=peb -o hello_peb.exe
```

指定 `PE-DBG` 模式：

```powershell
.\cmake-build-release\Release\bfc.exe hello.bf --config=pedbg -O2 -o hello_dbg.exe
```

进入 Brainfuck Shell：

```powershell
.\cmake-build-release\Release\bfc.exe --shell
```

## 项目目录

```text
.
├─ src
│  ├─ main.cpp
│  ├─ frontend.*
│  ├─ optimizer.*
│  ├─ interpreter.*
│  ├─ backend_pe.*
│  ├─ backend_peb.*
│  └─ utils
│     ├─ shellcode.asm
│     └─ bin_to_header.py
├─ test
├─ CMakeLists.txt
├─ bf-compiler.exe
└─ README.md
```

