# 汉字笔画结构压缩工具（hzip）

验证 **“基于汉字笔画序列 + Huffman 编码”** 文本压缩思路的桌面小工具。

- **纯 Win32 原生 GUI，零依赖**：不用 Qt、不用任何运行时，编译出**单个 `hzip.exe`**，拷到任意 Windows 电脑双击即用。
- **Material Design 3 深色主题界面**：窗口 `#1C1B1F`、卡片 `#2B2930`、主色 `#A8C7FA`（按钮文字 `#062B54`）、正文 `#E6E1E5`、次要文字 `#CAC4D0`；胶囊按钮、16px 圆角卡片、8px 圆角输入框描边、自绘复选框/进度条/拖放区（GDI+ 抗锯齿绘制，无 Qt，hover 8% / pressed 12% 白色 state layer）。
- **Google 风格图标**：蓝色渐变圆角底 + 白色小写 `h` + 红/黄/绿三色圆点；程序图标为圆角方形，`.hzip` 文件图标为同风格**竖向黄金分割长方形**（多尺寸 `.ico` 已嵌入 exe）。
- 核心目标：验证“结构编码”思路，**不是**追求极致压缩率（压缩后比原文大属正常）。
- 第一优先级：编解码可逆 —— `输入 .txt → .hzip → .txt` 内容完全一致。

## 目录结构

```
├── build.bat               # 一键编译脚本（g++ 静态链接 → 单文件 hzip.exe）
├── CMakeLists.txt          # 备选 CMake 构建脚本（同样无 Qt）
├── hzip.rc                 # Win32 资源脚本（嵌入程序图标 + .hzip 文件图标）
├── hzip.ico                # 程序图标（蓝色渐变圆角方形 + 白色 h + 三色点，多尺寸）
├── hzip_file.ico           # .hzip 文件图标（蓝色渐变竖向黄金长方形 + 白色 h + 三色点）
├── sample.txt              # 中英文混合测试样例
├── README.md
├── tools/
│   └── make_icon.ps1       # 图标生成脚本（-Aspect 0.618 生成竖向黄金长方形）
└── src/
    ├── main.cpp            # Win32 入口 (WinMain)
    ├── mainwindow.cpp/h    # Win32 原生 GUI（左右分栏、拖放、进度、日志、统计）
    ├── compressor.cpp/h    # 压缩/解压主控 + .hzip 文件格式 + UTF-8 解析
    ├── huffman.cpp/h       # Huffman 树构建、编码、解码、序列化
    ├── bitstream.cpp/h     # BitWriter / BitReader 位流读写
    └── stroke_table.cpp/h  # 汉字 ↔ 笔画序列映射表
└── tests/test_core.cpp     # 核心编解码往返自检（可选，不需要 GUI）
```

## 编译（二选一）

**方式 A：一键脚本（推荐）**

1. 装一个 MinGW-w64（WinLibs 等），把 `g++.exe` 加入 PATH，或把 WinLibs 解压到 `_toolchain\mingw64`。
2. 双击 `build.bat`（或命令行 `build.bat`）。
3. 得到 `hzip.exe` —— **单文件、无任何 DLL 依赖**，拷走即用。

**方式 B：手动 g++**

```powershell
windres -i hzip.rc -O coff -o hzip_res.o
g++ -std=c++11 -O2 -DUNICODE -D_UNICODE -static -static-libgcc -static-libstdc++ -mwindows `
    src/main.cpp src/mainwindow.cpp src/compressor.cpp src/huffman.cpp src/bitstream.cpp src/stroke_table.cpp `
    hzip_res.o `
    -o hzip.exe -lgdiplus -luuid -lcomctl32 -lcomdlg32 -lshell32 -lgdi32 -luser32 -ladvapi32
```

**核心往返自检（不需要 GUI，可独立跑）：**

```powershell
g++ -std=c++11 -O2 -Isrc tests/test_core.cpp src/compressor.cpp src/huffman.cpp src/bitstream.cpp src/stroke_table.cpp -o test_core.exe
.\test_core.exe
```

## 使用方法

1. 把 `sample.txt`（或任意 UTF-8 文本）拖进左侧区域，或点“选择文件”。
2. 左侧显示：文件名、原始字节数、汉字/非汉字字符数。
3. 右侧选 **压缩模式**，点 **开始处理**，选保存路径 → 生成 `*.hzip`。
4. 切换到 **解压模式**，拖入 `*.hzip`，点 **开始处理** → 还原 `*.txt`。
5. 底部显示原始大小 / 压缩后大小 / 压缩率；右侧日志区显示过程与错误。
6. 处理成功后，进度条会先走满再归零，并弹出大号「转换完成」提示框。

### .hzip 文件关联（图标 / 双击打开）

1. 顶部菜单 **工具 → 关联 .hzip 文件**：写入当前用户注册表（`HKCU\Software\Classes`，无需管理员权限）。
2. 关联后：资源管理器里 `.hzip` 文件显示**竖向黄金分割长方形**图标，双击自动用本程序打开并进入解压模式。
3. 顶部菜单 **工具 → 解除 .hzip 关联** 可恢复原状。
4. 不想写注册表也可以不关联，继续用拖放/“选择文件”的方式使用。

图标细节：Google 风格——蓝色渐变圆角底 + 白色小写 h + 红/黄/绿三色圆点；程序图标为圆角方形，`.hzip` 文件图标为同风格竖向黄金分割长方形（高:宽 ≈ 1.618:1），均内嵌在 exe 里（资源 ID 1 = 程序图标，2 = 文件图标）。

### 加密模式（需密钥）

> 默认普通压缩模式下，密钥输入框是**收起隐藏**的；勾选「加密模式（需密钥）」后才会展开，界面下方控件自动上移/下移。

1. 勾选右侧 **加密模式（需密钥）**，密钥输入框随之展开。
2. 顶部菜单 **密钥 → 生成密钥**，生成一段 32 位十六进制密钥并填入密钥栏（可点「复制密钥」保存好）；也可手动输入/粘贴密钥。
3. 点「开始处理」压缩 → 生成加密的 `*.hzip`。
4. 解压加密文件：切到 **解压模式**（密钥框会自动显示），输入/粘贴同一密钥，点「开始处理」。
5. 密钥错误或为空会报错并拒绝还原。**密钥丢失无法恢复文件**，请妥善保存。

> 说明：这是演示级的对称流加密（FNV-1a 播种 + SplitMix64 密钥流，对 Huffman 数据体逐字节 XOR），不是 AES 等强加密；用于验证“密钥决定解码”的思路。

## 实现要点

### 符号空间（Huffman 共用一套编码空间）

| 符号值 | 含义 |
|--------|------|
| 0..255 | 原始字节：ASCII 字节 + 未收录 Unicode 的 UTF-8 原字节 |
| 256..262 | 笔画符号（对应笔画类型 1..7） |

笔画与字节在 Huffman 层共用同一套前缀码，但符号值互不重叠，解码无歧义。

### 笔画类型

`1 横 / 2 竖 / 3 撇 / 4 捺 / 5 点 / 6 提 / 7 折·钩`（`uint8_t`）。

### 汉字映射表

`stroke_table` 覆盖 **CJK Unified Ideographs 基本区（U+4E00..U+9FFF，共 20992 字）**。
采用**确定性的可逆编码**：把汉字在该区段内的序号按 7 进制展开为固定 6 位笔画序列（每位数映射 1..7），从而：

- 每个汉字对应**定长**笔画序列（固定长度分组，解码无需最长匹配即可无歧义还原）；
- 编码/解码共用同一张表，保证可逆。

如需真实笔画顺序数据，只需把 `strokeOf()` 换成查询 Unihan（kTotalStrokes / 笔画顺序）或外部 `stroke_data.bin`，接口不变。区段外字符（emoji、韩文、未收录汉字）**直接保留 UTF-8 原字节**，不报错。

### .hzip 文件格式

当前写出 v2（加密/普通均为此格式）：

```
[0..3]  魔数 "HZIP" (0x48 0x5A 0x49 0x50)
[4]     版本 0x02
[5]     标志位 flags（bit0 = 1 表示加密）
[6..]   若加密：密钥校验码 uint32（小端，FNV-1a 32 of key）
[..]    频率表（序列化 Huffman 频率表：uint32 符号数 + 每项 uint32 符号/uint64 频率）
[..]    原始文本字节长度 uint64（小端，用于解压校验）
[..]    编码符号总数 uint64
[..]    数据体位流总位数 uint64
[..]    数据体（Huffman 编码位流，按字节打包，MSB-first；加密时按密钥流 XOR）
```

解压端仍兼容旧版 v1（`[4] = 0x01`，无标志位）。

### 错误处理

魔数错误 / 版本不符 / 头截断 / 非法符号 / 笔画残段 / 长度校验失败 → 都在日志区报错并终止。

## 已知说明

- 本工具为“结构编码”验证性质，短文本或高频异质内容（emoji 等）压缩后可能**大于原文**，统计面板如实显示压缩率。
- 未收录汉字与其它 Unicode 走“原样保留”路径，不影响可逆性。
