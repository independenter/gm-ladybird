# NTLS 行为探针（诊断工具）

用本仓库 vcpkg 构建出的 Tongsuo（libssl-3-x64.dll / libcrypto-3-x64.dll），
以两种模式对指定站点发起握手，回答"NTLS 遇到非国密服务端会怎样"：

- 模式 `n`：`NTLS_client_method()` + `SSL_CTX_enable_ntls()` + `SSL_OP_NO_TICKET`
  （curl overlay 补丁今日的语义）
- 模式 `t`：`TLS_client_method()` + `SSL_CTX_enable_ntls()` + `SSL_OP_NO_TICKET`
  （Tongsuo 双栈风格，红莲花浏览器式；预期国际站点走标准 TLS、国密站点走 TLCP）

## 使用（Windows）

1. 先完成一次主工程构建，得到 `Build/release/vcpkg_installed/x64-windows/`。
2. 用 VS 环境（或装了 clang-cl 的终端）编译：

       clang-cl /MD /O2 /I Buildeleasecpkg_installedd-windows\include probe.c ^
         /link /LIBPATH:Buildeleasecpkg_installedd-windows\lib ^
         libssl.lib libcrypto.lib ws2_32.lib advapi32.lib crypt32.lib user32.lib /OUT:probe.exe

3. 运行（PATH 需含 libssl-3-x64.dll 所在目录；在干净机器上运行以避免
   终端安全软件注入干扰结果，参见 Windows-BUILD.md 坑 3）：

       probe.exe n www.baidu.com 443 5
       probe.exe t 10.50.91.234 443 5

## 判定

- 模式 t 下国密站点若显示 `version=NTLSv1.1` 且套件含 SM 算法，说明
  TLS_client_method + enable_ntls 的双栈语义成立，可将 curl 补丁改为
  默认双栈（无需站点清单）。
- 模式 n 对国际站点若反复失败，说明 NTLS-only 语义不可靠。
