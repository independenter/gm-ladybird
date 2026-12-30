# Windows 11 原生构建 gm-ladybird 笔记

> 状态：进行中（首次构建踩坑记录会随时补）

## 思路

上游 Ladybird 原生支持 Windows（Clang-CL 路线），MinGW/MSYS2 明确不支持。
Windows 上没有独立的 deps 步骤，vcpkg 依赖（含 Qt6、skia、ffmpeg、Tongsuo）
全部在 CMake configure 阶段由 vcpkg 工具链编译，首次构建非常久。

所有便携工具统一放 `D:\Tools`，不改系统 PATH，构建时在 VS 环境里临时前置。

## 第一步：工具链（全部便携版，装在 D:\Tools）

| 工具 | 版本 | 位置 |
|---|---|---|
| VS2022 Community | MSVC 14.44（已装） | `C:\Program Files\Microsoft Visual Studio\2022` |
| LLVM/clang-cl | 22.1.4（对齐上游 CI 的 clang-22，最低要求 19） | `D:\Tools\clang+llvm-22.1.4-x86_64-pc-windows-msvc` |
| CMake | 4.5.2（最低要求 3.30；Strawberry 自带 3.29.2 不够且会抢 PATH） | `D:\Tools\cmake-4.5.2-windows-x86_64` |
| Ninja | 1.13.2（Strawberry 自带 1.12 太旧，vcpkg 要求 ≥1.13.2 且会自己下一份但校验路径挂掉，不如 PATH 上直接给足） | `D:\Tools\ninja-1.13.2` |
| pkg-config | pkg-config-lite 0.28（Strawberry 的 pkg-config 缺 Perl 模块，坏的） | `D:\Tools\pkg-config-lite-0.28-1` |
| NASM | 已有 | `D:\Tools\NASM` |
| Rust | 1.98.0（对齐 rust-toolchain.toml） | 已有 |

下载源：
- LLVM：GitHub llvm-project release `clang+llvm-22.1.4-x86_64-pc-windows-msvc.tar.xz`
  （注意：最新 23.x 已不再发 x64 Windows 便携包，22.1.4 是最后的便携版）
- CMake：GitHub Kitware/CMake release `cmake-4.5.2-windows-x86_64.zip`
- pkg-config-lite：SourceForge pkgconfiglite `0.28-1_bin-win32.zip`

## 第二步：拉子模块

Tongsuo 以 git 子模块形式钉在 `Meta/CMake/vcpkg/Tongsuo`（8.5.0 + 本地
`ladybird-tongsuo-8.5.0` 分支的两个 NTLS 补丁 commit），必须先拉：

```bash
git submodule update --init
```

## 第三步：构建

必须从 VS 环境跑（ladybird.py 检查 `VCINSTALLDIR`），并前置便携工具 PATH：

```bat
cd /d D:\workspace\github\gm-ladybird
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"
set PATH=D:\Tools\clang+llvm-22.1.4-x86_64-pc-windows-msvc\bin;D:\Tools\cmake-4.5.2-windows-x86_64\bin;D:\Tools\pkg-config-lite-0.28-1\bin;%PATH%
py Meta\ladybird.py build
```

Windows 上不需要 `CMAKE_PREFIX_PATH`，Qt 由 vcpkg 编。

国密站点清单：curl 的 NTLS（TLCP）启发式默认只对 `localhost / 127.0.0.1 / ::1`
启用；其余国密站点通过环境变量 `LADYBIRD_NTLS_HOSTS` 配置（逗号分隔的主机名
或 IP，如 `10.50.91.234,gm.example.com`）。日常运行建议 `setx` 写入用户环境，
否则只有从设置了该变量的终端启动的浏览器生效。

运行（`run` 会给浏览器挂控制台，否则日志看不到）：

```bat
py Meta\ladybird.py run
```

## 与 Debian 构建的差异 / 注意点

- Debian 那两个 GCC 三元运算符补丁（`RawMessage.cpp`、`LocalNavigable.cpp`）
  在 clang-cl 下本来就不需要，本地 commit 带着也无害。
- openssl overlay port 在 Windows 走 `windows/portfile.cmake`（nmake +
  `VC-WIN64A`），不是 Linux 的 Configure wrapper；`enable-ntls` 两条路都会传。
- `run` 后不能直接跟网址（会传给 ninja 当目标），和 Debian 一样。

### 坑5：rustup 代理 rustc 污染 cargo 探测输出（exit 101，已绕过）

vcpkg 依赖编完后，主工程在编译 Rust FFI crate（`allocator_ffi`）时失败：
`error: output of --print=file-names missing ...` + `exec failed (exit 101)`。

根因：cargo 对 rustc 做能力探测时，`C:\Users\AH\.cargo\bin\rustc.exe`（rustup 代理）
的输出混入了 3 行 `bad conversion`，cargo 解析不了探测结果直接 panic。
`bad conversion` 的打印者是 MSVC 探测链里的 `vswhere.exe`（该字符串就在
`C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe` 的二进制里，
zh-CN 环境下某些调用会打印，且几乎每次 spawn 相关工具都会出现 ×3/×6，
在 vcpkg 下载日志里也能看到——平时无害）。

解决：把 rustup 工具链的真 rustc 目录前置到 PATH，ladybird.py 的 `which rustc`
就会找到真 rustc 而不是代理：

```bat
set PATH=C:\Users\AH\.rustup\toolchains\<版本>-x86_64-pc-windows-msvc\bin;%PATH%
```

实测换真 rustc 后探测通过，整个 crate 编译成功（`bad conversion` 噪音仍在，无害）。

注意：`find_program(RUST_RUSTC rustc)` 的结果缓存在 `Build/release/CMakeCache.txt`，
改 PATH 前先清掉缓存，否则还是旧的代理路径：

```bash
sed -i '/^RUST_RUSTC/d' Build/release/CMakeCache.txt   # 或删掉 CMakeCache.txt 重新 configure
```

补充：`bad conversion` 噪音有一条路径是真会炸的——`cargo metadata --filter-platform`
的 stdout 头部会漏 3~6 行垃圾，所有严格解析 cargo stdout 的工具全部受害：
`generate-licenses.py` 的 json.loads、cbindgen 构建脚本（`CargoMetadata(... Json
Error)` panic，炸在 Rust FFI crate 的编译）。

终解（两层防御）：
1. **vendor 补丁 cbindgen**：`Meta/vendor/cbindgen`（根 Cargo.toml [patch.crates-io]
   指向），在 `serde_json::from_str` 前跳过 JSON 前的垃圾行——治本。
2. **generate-licenses.py** 同样跳过 JSON 前的垃圾行。
3. cargo 包装器 `D:\Tools\cargofix\cargo.exe`（CMakeCache 的 RUST_CARGO 指向它）
   兜底拦截 `cargo metadata` 清洗 stdout；rustc/cargo 路径改动后要清
   `Build/release/CMakeCache.txt` 里缓存的 RUST_RUSTC / RUST_CARGO 行。
4. 构建循环重试 `D:\Tools\_setup\ladybird-build-loop.bat`（最多 25 轮，只编失败目标）。

期间试过 cargo / rustc 两级包装器拦截都拦不全：垃圾行不走 rustc/cargo 的
管道，而是外部钩子直接写进程 stdout 句柄。最终实测配置：**RUST_CARGO=包装器
cargo，RUST_RUSTC=签名真 rustc**——未签名的新包装器 exe 反而更容易触发钩子
污染 cargo 的探测捕获。本机最终全量构建成功，ladybird.exe 正常启动。

## 踩坑记录

### 坑1：ninja 版本门槛（vcpkg required ≥1.13.2）

首跑报 `A suitable version of ninja was not found (required v1.13.2)`，vcpkg 自行下载
解压 ninja 后又报 `no such file or directory`（自下载的 ninja 校验/调用失败）。
解决：官方 ninja-win 1.13.2 解压到 `D:\Tools\ninja-1.13.2` 并前置 PATH，一次通过。

### 坑2：openssl 端口读不到 LADYBIRD_SOURCE_DIR（Windows 特有，已修）

编到 openssl（Tongsuo）端口时报
`Tongsuo source not found at /Meta/CMake/vcpkg/Tongsuo`——`$ENV{LADYBIRD_SOURCE_DIR}`
在 Windows 的 vcpkg port build worker 里是空的（ladybird.py 和 cmake 的
environment.cmake 都设过，照样丢）。已修：portfile 改为从 overlay port 自身位置
相对定位 `${CMAKE_CURRENT_LIST_DIR}/../../Tongsuo`，平台无关。
bat 里的 `set LADYBIRD_SOURCE_DIR=...` 可留可去。

### 坑3：本机终端安全软件注入 DLL 污染 stdout（已绕过）

本机常驻的终端安全软件会向业务进程的 stdout 句柄写入 `bad conversion`
诊断行，污染 cargo 的 rustc cfg 探测，导致 Rust crate 构建脚本、cbindgen、
generate-licenses 随机挂掉（exit 101 / Json 解析错误）。机制分析、厂商定位
与根治建议见独立文档：
`D:\公共文档\技术文档\Windows终端安全软件UES注入对开发构建的影响及规避.md`

本仓库内的绕过措施（不依赖外部包装器也尽量不挂）：
1. `Meta/vendor/cbindgen`（根 Cargo.toml [patch.crates-io] 指向）：调
   `cargo metadata` 时跳过会触发 rustc cfg 探测的参数、剥离子进程 RUSTFLAGS、
   加 `--offline` + `--no-deps` 回退、JSON 解析前剥离垃圾行；
2. `Meta/generate-licenses.py`：JSON 前垃圾剥离 + 去 target 过滤回退。

配合外部包装器（`D:\Tools\cargofix\`，过滤版 rustc/cargo，构建 PATH 首位，
CMakeCache 的 RUST_RUSTC / RUST_CARGO 指向它们）+ 构建循环重试
（`D:\Tools\_setup\ladybird-build-loop.bat`，污染是间歇性的，重跑只编失败目标），
本机可稳定完成全量构建。

### 坑4：子模块 NTLS commit 不在远端（已用 port patch 方案解决）

Tongsuo 的 NTLS 修复曾只在 Debian 机器的本地分支上，新克隆拿不到。
现已改为 **openssl overlay port 打补丁**：子模块回到纯上游 `8.5.0` tag，
三个补丁文件放在 `Meta/CMake/vcpkg/overlay-ports/openssl/`，
portfile 构建时把子模块源码拷到 buildtrees 干净副本里自动套补丁。
任何机器、任何新克隆，构建时自动生效，无需手动 `git am`。

Debian 机器同步方法（下次在那边构建前做一次）：

```bash
git pull
git submodule update --init --force   # 子模块被强制切回 8.5.0
git -C Meta/CMake/vcpkg/Tongsuo branch -D ladybird-tongsuo-8.5.0  # 清掉旧本地分支（可选）
```

openssl 端口 ABI 变了会自动重编，无需清理缓存。

## 国密自动降级与探测缓存（2026-12-30）

curl 补丁（`Meta/CMake/vcpkg/overlay-ports/curl/tongsuo-ntls.patch`）现已支持：

- **自动探测回退**：未缓存的 https 域名先发 TLCP 握手；服务器拒绝（协议层失败）
  时由 RequestServer 记录并整请求重试一次（全新 TCP 连接直接走标准 TLS）。
  同连接重试不可行——TLCP 失败后服务器会关闭 TCP 连接。
- **探测缓存**：`<cache>/Cache/NTLSCache.txt`（每行 `域名 gm|tls`），命中后不再
  双握手。缓存必须在磁盘缓存目录内——沙箱只允许 RequestServer 写那里。
  IP 直连站点不探测不缓存；loopback 与 `LADYBIRD_NTLS_HOSTS` 清单语义不变。
- **关闭开关**：`LADYBIRD_NTLS_MODE=off` 恢复纯清单行为。
- **清理**：编辑菜单"清除国密协议缓存"（IPC `clear_ntls_probes` 删缓存文件，
  补丁检测 mtime 变化自动重载）。
- **i18n**：`UI/Qt/Lang.h` 双语（中/英）；语言 = `LADYBIRD_UI_LANG` 环境变量 >
  QSettings 持久偏好（帮助菜单 Language / 界面语言 可切换）> 系统语言；重启生效。

补丁重生成方法：在 `C:\work\tools\_patchwork\curl-src`（curl-8_24_0 干净 clone +
旧补丁基线）上改源码后 `git diff e84766b -- lib/vtls/openssl.c lib/vtls/openssl.h
lib/libcurl.def`（注意导出须加进 `libcurl.def` 白名单；Windows 仅列出的符号导出）。
curl 端口改动必须**强制重新 configure** 才生效（删 `Build/release/build.ninja`、
`CMakeCache.txt`、根级 `CMakeFiles/` 后重跑构建；注意删缓存后 pkg-config 路径等
依赖环境变量会重新探测，PATH 必须正确）。
