@echo off
set PATH=D:\workspace\github\gm-ladybird\Build\release\vcpkg_installed\x64-windows\bin;%PATH%
cd /d D:\workspace\github\gm-ladybird\Build\release\vcpkg_installed\x64-windows\bin
probe.exe n www.baidu.com 443 5 > D:\Tools\_setup\ntlsprobe\x_n_baidu.txt 2>&1
probe.exe n 10.50.91.234 443 5 > D:\Tools\_setup\ntlsprobe\x_n_gm.txt 2>&1
probe.exe t www.baidu.com 443 5 > D:\Tools\_setup\ntlsprobe\x_t_baidu.txt 2>&1
probe.exe t 10.50.91.234 443 5 > D:\Tools\_setup\ntlsprobe\x_t_gm.txt 2>&1
