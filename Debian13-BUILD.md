# Debian 13 (trixie) 构建 Ladybird 笔记

Debian 13 仓库的 Qt 是 6.8.2，低于 Ladybird 要求的 6.10+，所以系统 Qt 只装开发依赖兜底，
实际构建用 aqtinstall 装的 Qt 6.10.x。

## 第一步：安装系统依赖

```bash
sudo apt install autoconf autoconf-archive automake build-essential ccache cmake \
  curl fonts-liberation2 git glslang-tools libdrm-dev libgl1-mesa-dev libncurses-dev \
  libpipewire-0.3-dev libpulse-dev libtool libwayland-dev libxcb-icccm4-dev nasm \
  ninja-build pkg-config python3-venv qt6-base-dev qt6-positioning-dev \
  qt6-tools-dev-tools qt6-wayland tar unzip zip
```

## 第二步：用 aqtinstall 安装 Qt 6.10+

> Debian 13 的 pip 受 PEP 668 保护，`pip install --user` 会报
> `externally-managed-environment`，所以用 pipx 装 aqtinstall。

```bash
sudo apt install pipx
pipx ensurepath        # 把 ~/.local/bin 加进 PATH，之后重开终端或 source ~/.zshrc
pipx install aqtinstall
```

查看可用版本（注意新版 aqt 主机名是 `linux`，不是 `linux_x64`）：

```bash
aqt list-qt linux desktop | grep '^6\.10'
# 6.10.0 6.10.1 6.10.2 6.10.3
```

安装到 `/data/Qt`（Qt 本体约 1GB+）：

```bash
aqt install-qt linux desktop 6.10.3 linux_gcc_64 --outputdir /data/Qt
```

如果提示架构名不对，先看可用架构：

```bash
aqt list-qt linux desktop --arch 6.10.3
```

### 补装附加模块（必须）

aqt 默认不装附加模块，首次配置会报
`Failed to find required Qt component "Positioning"`。Ladybird 还需要
qtlocation（内含 Positioning）等模块，用 `-m` 补装：

```bash
aqt install-qt linux desktop 6.10.3 linux_gcc_64 -m qtlocation --outputdir /data/Qt
```

> 踩坑记录：Qt6 里 Positioning 已经拆成独立模块 `qtpositioning`，
> 实际需要装的是它（不是/不只是 qtlocation）：
>
> ```bash
> aqt install-qt linux desktop 6.10.3 linux_gcc_64 -m qtpositioning --outputdir /data/Qt
> ```
>
> 装完确认 `ls /data/Qt/6.10.3/gcc_64/lib/cmake/ | grep -i position`
> 能看到 `Qt6Positioning`。

查看可用模块（多个用逗号分隔一次装齐，如 `-m qtlocation,qtpositioning`）：

```bash
aqt list-qt linux desktop --modules 6.10.3 linux_gcc_64
```

验证安装：

```bash
ls /data/Qt/6.10.3/gcc_64/lib/cmake/Qt6
```

## 第三步：构建运行

带 `CMAKE_PREFIX_PATH` 指向自装 Qt（CMake 会读这个环境变量）：

```bash
CMAKE_PREFIX_PATH=/data/Qt/6.10.3/gcc_64 ./Meta/ladybird.py run
```

### 踩坑：Noto Emoji LICENSE 下载失败

首次配置时 CMake 会从 GitHub raw / web.archive.org 下载 Noto Emoji 字体和
LICENSE，网络抖动会直接报
`Failed to download ... from any source` 导致 configure 中断。

字体文件通常已下载成功（`Build/caches/NotoEmoji/<hash>/Noto-COLRv1.ttf`），
只差 LICENSE。手动补一个即可：

```bash
curl -sL -o Build/caches/NotoEmoji/8998f5dd683424a73e2314a8c1f1e359c19e8742/LICENSE \
  https://raw.githubusercontent.com/googlefonts/noto-emoji/8998f5dd683424a73e2314a8c1f1e359c19e8742/fonts/LICENSE
```

然后重跑构建命令。

### 踩坑：GCC 编译 LibIPC 报错（上游按 Clang 写的）

编译到 `Libraries/LibIPC/RawMessage.cpp` 时 GCC 报：

```
error: operands to ‘?:’ have different types ‘std::nullptr_t’ and
  ‘IPC::RawMessage::hand_to_rust(...)::<lambda(void*)>’
```

原因：`make_reply_poster = !reply_poster() ? nullptr : [](void*){...}` 三元运算符
一边是 `nullptr` 一边是 lambda，Clang 接受但 GCC 不接受（上游用 Clang 开发）。
本地临时修复（增量构建已验证）：把三元改成先声明的函数指针变量：

```cpp
FfiThreadSafeMessagePoster (*make_reply_poster)(void*) = nullptr;
if (reply_poster())
    make_reply_poster = [](void* outcome) { return static_cast<Outcome*>(outcome)->message.reply_poster()->to_ffi_with_one_reference(); };
```

（上游修复后记得 `git checkout` 还原这个文件。）

> 提示：如果不想逐个修 GCC 兼容问题，也可以直接用 clang 编译：
> `CMAKE_PREFIX_PATH=... CC=clang CXX=clang++ ./Meta/ladybird.py run`
> （需要 `sudo apt install clang`）。

### 踩坑：同款 GCC 三元报错第二处（LocalNavigable.cpp）

`Libraries/LibWeb/HTML/LocalNavigable.cpp` 的
`transport.has_value() ? transport->handle : nullptr` 同样混用
`NonnullRefPtr` 和 `nullptr`。修复：给第一边包一层目标参数类型：

```cpp
transport.has_value() ? RefPtr<Fetch::Engine::NetworkTransportHandle> { transport->handle } : nullptr
```

这类 `?: 混类型` 报错大概率还会出现，套路一致：把三元两边统一成显式类型。

## TLS 栈：Tongsuo 8.5.0（国密 + 后量子）

TLS 已从 vcpkg 的 OpenSSL 3.6.5 整体切换为 **Tongsuo 8.5.0**（基于 OpenSSL
3.5.4 的国密分支）：

- **源码**：git 子模块 `Meta/CMake/vcpkg/Tongsuo`，钉在
  https://github.com/Tongsuo-Project/Tongsuo 的 `8.5.0` tag。克隆本仓库后用
  `git submodule update --init` 拉取。
- **构建**：`Meta/CMake/vcpkg/overlay-ports/openssl/` overlay port 用
  `enable-ntls` 配置 Tongsuo，替换 vcpkg 的 openssl；curl、QtNetwork、
  LibCrypto、RequestServer 全部链接同一份 Tongsuo。
- **HTTP/3**：`Meta/CMake/vcpkg/overlay-ports/ngtcp2/` 打补丁禁用
  quictls/LibreSSL 后端、启用 ngtcp2 原生 OpenSSL QUIC 后端
  （Tongsuo 的 `SSL_set_quic_method` 是 OpenSSL 3.5 签名，quictls 风格编不过）。
- **后量子**：Tongsuo 基于 OpenSSL 3.5.4，TLS 1.3 默认组含
  X25519MLKEM768 等混合 PQC 密钥交换，与支持 PQC 的服务端自动协商；
  LibCrypto/Rust 的 ML-KEM/ML-DSA EVP 调用直接落到 Tongsuo 实现。
- **国密 TLCP（已打通）**：curl overlay port 补丁
  `tongsuo-ntls.patch` 对回环地址（127.0.0.1/localhost/::1，临时代替国密站点清单）
  使用 `NTLS_client_method()` + `SSL_CTX_enable_ntls()` + `SSL_OP_NO_TICKET`
  （GmSSL 不认 session_ticket 扩展，会断连），并跳过 curl 的 TLS 版本下限与
  标准 cipher list（否则国密套件被清空）。已实测与 Ukey 的 GmSSL TLCP
  双证书服务端（端口 61231）完成国密握手并渲染页面。
- **TLCP 握手的三个坑**（都已解决）：
  1. Tongsuo record 头保持 GB/T 的 0x0101（GmSSL 对 0x0301 回
     protocol_version）；读路径双向兼容 0x0101/0x0301（子模块本地分支
     `ladybird-tongsuo-8.5.0` 两个 commit）。
  2. 客户端必须用 `NTLS_client_method()`，光 `enable_ntls` 会走普通状态机；
     且设置了 TLS 版本下限后 NTLS 的 ssl_security 检查会直接失败。
  3. Tongsuo 握手后会先发一条**零长度 AppData 记录**（RFC 合法），
     服务端解析器必须忽略空记录 —— Ukey 的 `recvRequest` 已修
     （alg-tool 仓库 StdTls.h，需自行提交）。
- **国密/国际标签**：地址栏锁旁小字显示"国密"/"国际"（来自
  `SSL_get_version()` 的真实协商协议），证书对话框也有"协议"行。
- **后量子优先（本轮改造）**：curl 补丁不再对回环地址强制 TLCP。默认走
  标准 TLS 1.3（带 X25519MLKEM768 等混合 PQC 组）；只有 TLCP-only 服务端
  拒绝（protocol_version 告警 → `CURLE_SSL_CONNECT_ERROR`）才一次性回退
  NTLS，并把结论记入探测缓存（`<host> gm|tls`）。方向反过来也一样：
  NTLS 探测失败会记住"该主机用标准 TLS"。RequestServer 侧
  （`request.rs`）加了 `should_retry_after_refused_tls` 回退重试，与
  NTLS 探测重试共享一次回退预算（`tls_fallback_retried` /
  `ntls_probe_retried`），防止 NTLS↔TLS 死循环。强制清单
  （`LADYBIRD_NTLS_HOSTS`/`LADYBIRD_TLS_HOSTS`）与缓存优先级不变。
  效果：12443（Ukey 服务，GM/PQ/标准三通道按 ClientHello 分流）现在
  默认协商后量子通道，不再是国密。
- 切换后全量重编过 vcpkg 依赖（curl/qtbase 重链），标准 TLS 回归通过。

### SKF（GM/T 0016）双向认证（已打通）

服务端发起 CertificateRequest 时，浏览器自动出示 Ukey 容器里的国密客户端
证书，CertificateVerify 的 SM2 签名在 SKF 库内完成（私钥不出 token）：

- **桥接库**：`Meta/skfbridge/skfbridge.cpp`（`./build.sh` 手工编译到
  `Build/release/lib/libskfbridge.so`）。职责：按环境变量加载 Ukey 的 SKF
  动态库 → 打开设备/应用/容器/验 PIN → 导出签名证书与加密证书 → 把
  "证书 + SKF 签名"挂上 curl 传来的 SSL_CTX。
- **启用开关**（RequestServer 进程的环境变量，UI 启动时全局导出即可）：
  `LADYBIRD_SKF_LIBRARY`（SKF 库路径，总开关）、`LADYBIRD_SKF_STORE`（软
  Ukey 数据目录）、`LADYBIRD_SKF_APP/_CONTAINER/_PIN`、`LADYBIRD_SKF_BRIDGE`
  （桥接库路径）、`LADYBIRD_SKF_CA_FILE`（客户端证书的签发 CA PEM，进
  客户端证书链）。
- **沙箱放行**：`SandboxLinux.cpp` 按上述环境变量给 Landlock 加只读/读写
  规则（SKF 库依赖目录用 ldd 解析后放行）；seccomp 禁止可执行 mmap，所以
  `tls::skf_preload()` 在 apply_sandbox **之前**把桥接库和 SKF 库加载进进程
  （dlopen 幂等）。
- **实测**：GmSSL `tlcp_server -cert_request` 双向认证，浏览器页面渲染
  HTTP 200；12443（Ukey 服务双证书端点）与公网站点（TLS1.3 + X25519MLKEM768）
  回归通过。

#### SKF/TLCP 的坑（本轮踩过，都已解决）

1. **Tongsuo 的 NTLS 客户端链组成**（子模块 commit `45cc28877`）：
   GmSSL 把客户端链里第一张之后的证书**一律当 CA** 校验
   （`x509_certs_verify` 要求 ca=TRUE + keyCertSign），所以 ECC 套件的客户端
   链必须只发 `[签名证书, CA链]`（GB/T 38636 本来就规定加密证书只在
   ECDHE 套件的客户端认证里出示）。`ssl_add_cert_chain_ntls` 原本 sign/enc
   任一缺失就发**空链**，也一并修了（`c407ebb12` 补 NULL 守卫，否则
   enc_pk=NULL 直接段错误）。
2. **"只有 SM2DHE 才发 CertificateVerify"是误诊**（`728223144` revert）：
   GmSSL 服务端只要开了 `-cert_request`，`tls_init` 就无条件期待
   CertificateVerify（ECC 套件也要）；Tongsuo 服务端同样期待。真正的历史
   失败原因是链校验，不是 CertVerify 本身。
3. **CertificateVerify 的摘要口径**（`eb0183e2f`）：Tongsuo 原来先
   SM3(transcript) 再把摘要当消息，签出 e=SM3(Z||SM3(transcript))；GmSSL 验
   的是 e=SM3(Z||transcript)。改回直接签握手消息原始字节，签名/验签两端同改。
4. **OpenSSL 3.x 的 provider 路径绕过 EC_KEY_METHOD**：占位私钥（d=1）会
   被 EVP_DigestSignInit_ex 导入默认 provider，SKF 签名钩子根本不执行。
   所以桥接库导出 `skfbridge_sign_transcript`（自己算 Z + SM3(Z||transcript)
   后调 SKF_ECCSignData），Tongsuo 的 CertVerify 构造 dlsym 到该符号就绕过
   EVP 直签。Rust FFI 侧必须用 **CString**（`String::as_ptr()` 无 \0，
   实测把相邻堆里的 cipher list 拼进了 SKF 库路径）。
5. **SSL_CTX_set1_groups_list 会杀死 NTLS 握手**（连 ClientHello 都发不出，
   服务端只看到空连接）。curl 补丁给 NTLS ctx 打 `SSL_CTX_set_app_data`
   标记，Ladybird 的组列表（X25519MLKEM768 等）对 NTLS ctx 跳过。
6. **SKF 签名 blob 与公钥 blob 同款布局**：ECCSIGNATUREBLOB 的 r/s 也是
   64 字节槽**右对齐**（GM/T 0017），取槽尾 32 字节；取前 32 字节读到的
   是零，签名必然无效。
7. **`add_preference_action` 这类本地 lambda 只收 `StringView`**：传
   `LadybirdLang::tr()`（返回 `QString`）编译不过，改参数为
   `QString const&` 即可（`Menu.h` 的 `create_action` 本来就有
   QString 重载）。
8. **LibWebView 不能 include UI/Qt 的 `Lang.h`**：WebUI 基类查 UI 语言
   用的是环境变量 —— UI 进程启动时（`Application::Application`）调
   `LadybirdLang::publish_language_environment()` 把保存的语言写进
   `LADYBIRD_UI_LANG`，WebContent 继承后经 `WebUI` 基类注册的
   `getUiLanguage` 桥接口回给页面（`i18n.js`）。注意
   `SettingsUI::received_message` 覆盖了基类实现，得先判
   `handles_common_message()` 再转给基类，否则通用接口收不到消息。

### SKF 的浏览器内配置（本轮新增）

不再需要手工设环境变量。菜单 **编辑 → SKF/Ukey 设置…**（`UI/Qt/SkfSettingsDialog`）
里选择 SKF 库 (.so)、软 Ukey 数据目录、应用/容器名、PIN 和签发 CA PEM，
保存到 QSettings（`skf/*` 键）并在启动时导出为 `LADYBIRD_SKF_*` 环境变量
（已显式设置的进程环境变量优先）。PIN 可以选择不落盘：只对本会话生效。

**站点触发的 PIN 弹窗**：桥接库新导出 `skfbridge_set_pin` /
`skfbridge_pin_needed`；握手要签名而 PIN 未验证时
`skfbridge_sign_transcript` 返回失败，RequestServer 检测到后经 IPC
`prompt_for_skf_pin`（RequestServerControlClient.ipc）让 UI 弹 PIN 框
（`UI/Qt/main.cpp` 里的 `on_skf_pin_prompt` 钩子，QInputDialog 密码框），
用户输入后 `skfbridge_set_pin` 验证并重试请求。PIN 错误不落盘、不重试
第二次弹窗（本次请求直接失败）。

### 远程 Ukey 的 SKF 库（Ukey SDK 的 GM/T 0016 客户端库，2027-01-01）

`alg-tool/Ukey` 的 SDK 现在自带一个 GM/T 0016 客户端动态库
`build/sdk/gmt0016/libukeyskfremote.so`（源码 `sdk/gmt0016/skf_remote.cpp`）：
接口面是 SKF_*（与厂商库同构，skfbridge 直接加载），设备面是远端 ukeyserv
的 UKSEC-1 加密通道 —— 私钥永远在服务端令牌里。自带自检
`ukeyskfremote_selftest`（EnumDev→…→ECCSignData 全链）。

skf.conf 相应多了三个键（about:settings 页面只管 library/ca_file/pin/store，
这三个是部署级的，手写配置文件）：

    host = 127.0.0.1        # 远端 Ukey 服务地址（UKEY_SKF_HOST）
    port = 18080            # 远端 Ukey 服务端口（UKEY_SKF_PORT）
    client_cert = /path/uksec-client.der   # UKSEC-1 客户端身份证书（UKEY_SKF_CLIENT_CERT）

RequestServer 在健康检查**之前**就把 host/port/client_cert 写进环境变量
（探活本身要连设备，配错了会打到库内默认的 127.0.0.1:18080）；证书绑公钥，
客户端库把配对的软件私钥持久化在 `<client_cert>.key`，两者都会给 Landlock
放行。不配 client_cert 时每次连接自动向服务端注册领一张新证（可用但吵）。

#### 本轮踩的坑（都已解决）

1. **`ukey.sign` 不是 `SKF_ECCSignData` 的口径**：`ukey.sign` 是整消息签名
   （服务端自己再算 Z_A），而 GM/T 0016 的 `ECCSignData` 传入的已是摘要。
   客户端库走新增的 `ukey.sign_digest`（服务端不加 Z 直接签），否则 TLCP
   双向认证的 CertificateVerify 必然验签失败。
2. **skfbridge 取证书长度**：两段式调用的第一段（`pbCert=nullptr`）约定返回
   `SAR_OK` + 所需长度，不是 `SAR_BUFFER_TOO_SMALL`。
3. **gmssl `tlcp_server` 按 SNI 选证书链**：ukeyserv 重签 HTTPS 证书时会
   按 SAN 分文件（`tls_localhost_chain.pem` / `tls_127_0_0_1_chain.pem`），
   用 `localhost` 访问就必须给服务端配 localhost 那条链，否则
   `tlcp_cert_chains_select` 失败 → `handshake_failure`。
4. **headless 下 PIN 弹窗没人接**：E2E 要在 skf.conf 里写 `pin`（远程软
   Ukey 默认 12345678），否则 `sign_transcript` 直接失败 → 客户端不发
   CertificateVerify → 服务器报 `unexpected_message`。
5. **RequestServer 的环境是干净的**：外部 export 的 `UKEY_SKF_PORT` 传不进
   助手进程，远程库配置必须走 skf.conf（这也正是加这三个键的原因）。

## 构建结果（2026-12-27）

### 踩坑：`run` 后面直接跟网址会报错

`./Meta/ladybird.py run https://...` 会把网址误传给 ninja 当编译目标，
报 `ninja: error: unknown target 'https:/ladybird.org'`。这个版本的脚本
不支持这么传参 —— 直接 `run` 启动后在地址栏输入网址即可。

以上两处 GCC 补丁修完后，master 分支用系统 GCC 编译通过并成功启动。
日志末尾的两条运行时警告均为良性：

- `VA-API could not be initialized`：视频硬件加速不可用，不影响使用。
- `Failed to register with host portal`：Flatpak 门户注册失败，不影响使用。

以后启动/增量构建：

```bash
CMAKE_PREFIX_PATH=/data/Qt/6.10.3/gcc_64 ./Meta/ladybird.py run
```

注意：`Libraries/LibIPC/RawMessage.cpp` 和
`Libraries/LibWeb/HTML/LocalNavigable.cpp` 带有本地 GCC 兼容补丁
（已以两个本地 commit 提交到 master，见 `git log`），`git pull` 后如果上游
还没修，可能需要手动套用；上游修复后可以用 `git checkout` 还原这两个文件。

### 站点证书查看（本机新增功能）

已在本机 master 上实现了站点证书查看器（上游还没有此功能）：

- **入口**：https 页面地址栏左侧的**锁形图标**，点击或右键地址栏选
  "View site certificate"。
- **显示**：按证书链逐张显示 Subject / Issuer / SAN / 有效期 / 序列号 /
  签名算法 / SHA-256 指纹，下拉框可切换链中的证书。
- **保存**：每张证书可点 "Save…" 导出 PEM 文件（`openssl x509 -in xxx -text` 可核对）。
- **实现要点**：TLS 由 RequestServer 的 Rust 侧完成，验证回调
  （`Services/RequestServer/Rust/src/aia.rs` 的 `capture_presented_chain`）在
  **握手成功或失败时**都把对端证书链 DER 存入 `certificate_store`；UI 通过
  `RequestServerControl.ipc` 的 `get_certificate(host, port)` 查询；
  UI 代码在 `UI/Qt/CertificateDialog.{h,cpp}`，图标在 `UI/Qt/Icon.cpp`
  （`ChromeIcon::Lock`），接线在 `LocationEdit.cpp` / `Tab.cpp`。
- **注意**：必须先访问过该站点（哪怕连接被拒），证书才会被捕获。
- **下一阶段**：国密 TLCP 双证书支持（LibTLS/curl 层不支持 TLCP 握手，
  需另行改造）；当前只展示标准 TLS 协商出来的 RSA/ECDSA 证书。

### 上游原有的证书警告

上游自带的证书相关 UI 只有 `about:certificate` 警告页
（`Base/res/ladybird/about-pages/certificate.html`）：证书校验失败时出现，
仅对自签名证书提供"信任此证书"选项（`Libraries/LibWebView/WebUI/CertificateUI.cpp`）。

## 备注

- 之前用 vcpkg 编好的依赖不依赖系统 Qt，重跑配置时会直接复用，不会浪费。
- 以后每次构建都需要带 `CMAKE_PREFIX_PATH`，嫌麻烦可以写进 shell 配置或 `direnv`。
- `qt6-base-dev` 等系统 Qt 包只是满足部分 configure 探测，真正链接用的是 6.10.3。
