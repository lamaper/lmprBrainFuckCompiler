# lmprBrainFuckCompiler

一个面向 Windows x86 的 Brainfuck 编译器（实验性）。

这个项目最初是为了参加学校“十行代码”比赛。现在它同时承担两条路线：

- `PE` 后端：正规实现方法，重点是 PE 结构、导入表、节布局、可维护性和健壮性
- `PEB` 后端：安全研究方向，重点是 PEB、导出表解析、动态 API 解析、shellcode 风格启动过程、花指令、加壳等

项目还自带一个解释执行的 REPL，可以作为语义参考和调试工具。

## 特性

- 支持 Brainfuck 的基础指令：`+ - < > [ ] , .`
- 前端会把源码解析成 IR，并在括号不匹配时给出行列定位
- 支持 `-O2` 基础优化
  - 合并连续的 `+ - < >`
  - 识别 `[-]` / `[+]` 并优化为 `SetZero`
- 支持两种原生 Windows 后端
  - `PE`：传统导入表方案，当前已拆分为 `.text / .idata / .bss`
  - `PEB`：运行时从 PEB 找 `kernel32`，动态解析 `GetProcAddress / GetStdHandle / WriteFile / ReadFile / ExitProcess`
- 支持交互式 Brainfuck Shell


## 后端路线

### PE

`PE` 后端是本项目的正规实现。

当前特点：

- 使用导入表导入 `msvcrt.dll`
- 使用 `putchar / getchar / exit`
- 生成多节 PE
  - `.text`：代码
  - `.idata`：导入表与导入名称
  - `.bss`：Brainfuck tape

相关知识点：

- DOS Header / NT Header / Section Header
- Import Directory / IAT / ILT
- RVA / VA / FileAlignment / SectionAlignment
- 更正规的可执行文件组织方式

### PEB

`PEB` 后端目的是安全研究，风格较为激进。

当前特点：

- 构建时先汇编 `src/utils/shellcode.asm`
- 再自动转成字节数组头文件注入 C++
- 启动时从 PEB 取 `kernel32.dll`
- 手动遍历导出表定位 `GetProcAddress`
- 再动态解析 `GetStdHandle / WriteFile / ReadFile / ExitProcess`
- 使用单节、最小导入表的 PE 布局，不依赖 `.idata`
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
- 退出时显式调用 `ExitProcess(0)`，不依赖 `ret` 返回 CRT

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

```
Brainfuck 源码 -> Frontend(IR) -> Optimizer -> Backend(PE / PEB) -> Windows EXE
```

模块说明：

- `src/frontend.*`
  - 负责解析 Brainfuck 源码
  - 生成统一的 IR
- `src/optimizer.*`
  - 对 IR 做简单 peephole 优化
- `src/backend_pe.*`
  - 生成传统导入表风格的 PE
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

生成的可执行文件默认是：

```text
cmake-build-release/Release/bfc.exe
```

## 使用

查看帮助：

```powershell
.\cmake-build-release\Release\bfc.exe --help
```

编译为默认模式（`PEB`）：

```powershell
.\cmake-build-release\Release\bfc.exe hello.bf -o hello.exe
```

指定 `PE` 模式：

```powershell
.\cmake-build-release\Release\bfc.exe hello.bf -c pe -o hello_pe.exe
```

指定 `PEB` 模式：

```powershell
.\cmake-build-release\Release\bfc.exe hello.bf --config=peb -o hello_peb.exe
```

开启优化：

```powershell
.\cmake-build-release\Release\bfc.exe hello.bf -c pe -O2 -o hello_opt.exe
```

进入 Brainfuck Shell：

```powershell
.\cmake-build-release\Release\bfc.exe --shell
```

## 示例

输出一个 `A`：

```brainfuck
++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++.
```

输入一个字符再原样输出：

```brainfuck
,.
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
└─ README.md
```

## 当前状态

已经完成的部分：

- Brainfuck 基础语法解析
- IR 与基础优化
- `PE` 后端基础生成
- `PE` 后端多节布局：`.text / .idata / .bss`
- `PEB` 后端的构建时汇编注入流程
- `PEB` 后端输入 / 输出支持
- `PEB` 后端 XOR 自解密入口
- `PEB` 后端稳定退出流程（`ExitProcess`）
- REPL

仍在继续完善的部分：

- `PE` 后端重定位支持
- 更完整的测试
- 更强的优化
- 更清晰的调试输出和布局可视化

## 说明

- 当前目标平台是 Windows x86 PE
- 这是一个学习型 / 实验型项目，不是生产级编译器
- `PE` 和 `PEB` 两条线的目标不同
  - `PE` 追求更正规、更稳定
  - `PEB` 追求更贴近底层研究与逆向分析场景

## License

本项目采用仓库中提供的 [LICENSE](LICENSE)。
