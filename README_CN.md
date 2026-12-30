<div align="center">

<a href="https://felix86.com"><img src="https://cdn.felix86.com/images/felix86.png" width="300"></a>

[![Version](https://img.shields.io/github/v/release/felix86-emu/felix86?style=for-the-badge&label=version&color=brightgreen)](https://github.com/felix86-emu/felix86/releases/latest) [![Build](https://img.shields.io/github/actions/workflow/status/felix86-emu/felix86/build.yml?branch=master&style=for-the-badge)](https://github.com/felix86-emu/felix86/actions/workflows/build.yml) [![License](https://img.shields.io/github/license/felix86-emu/felix86?style=for-the-badge&color=blue)](./LICENSE)

[![Website](https://img.shields.io/badge/Website-felix86.com-red?style=for-the-badge)](https://felix86.com) [![Discord](https://img.shields.io/badge/Discord-Join-5865F2?style=for-the-badge&logo=discord&logoColor=white)](https://discord.gg/TgBxgFwByU) [![English](https://img.shields.io/badge/README-English-brightgreen?style=for-the-badge)](./README.md)

</div>

# felix86：在 RISC-V 上运行 x86 和 x86-64 游戏

felix86 是一款 Linux 用户空间模拟器，可在 RISC-V 处理器上运行 x86 和 x86-64 程序

## 核心特性

<table>
<tr>
<td align="center" valign="top" width="33%">
<img src="https://felix86.com/images/felix86GamingIcon_small.webp" width="140">
<h3>为游戏优化</h3>
<p>借助 Proton 以及快速的 OpenGL 和 Vulkan 直通，运行 Steam 和 Windows 游戏。<a href="https://felix86.com/compat">已确认 200 多款游戏和应用可正常运行</a></p>
</td>
<td align="center" valign="top" width="33%">
<img src="https://felix86.com/images/felix86ScienceIcon_small.webp" width="140">
<h3>速度飞快</h3>
<p>优化型即时 (JIT) 重编译器，<a href="https://felix86.com/benchmarks">最高可达原生速度的 80%</a>。支持 x86-64-v3 及以下的所有扩展，包括 AVX2</p>
</td>
<td align="center" valign="top" width="33%">
<img src="https://felix86.com/images/felix86ThinkIcon_small.webp" width="140">
<h3>经过广泛测试</h3>
<p>我们非常重视准确性。已通过大量测试、Linux 程序和游戏的验证</p>
</td>
</tr>
</table>

## 实际效果

<table>
<tr>
<td align="center" width="33%">
<a href="https://github.com/felix86-emu/compatibility-list/issues/169"><img src="docs/screenshots/nfsheat.webp" alt="Need for Speed Heat 在 felix86 上运行"></a>
<br><b>Need for Speed Heat</b>
</td>
<td align="center" width="33%">
<a href="https://github.com/felix86-emu/compatibility-list/issues/165"><img src="docs/screenshots/tekken8.webp" alt="TEKKEN 8 在 felix86 上运行"></a>
<br><b>TEKKEN 8</b>
</td>
<td align="center" width="33%">
<a href="https://github.com/felix86-emu/compatibility-list/issues/183"><img src="docs/screenshots/doometernal.webp" alt="DOOM Eternal 在 felix86 上运行"></a>
<br><b>DOOM Eternal</b>
</td>
</tr>
</table>

## 入门指南

### Ubuntu/Debian/Bianbu 及其他系统
执行以下命令：

```bash
curl -fsSL https://install.felix86.com | bash
```

该命令将下载并执行脚本，自动安装 felix86 及您选择的根文件系统。

用户和开发者文档请参阅：https://felix86.com/docs

欢迎加入我们的**Discord 服务器**：[https://discord.felix86.com](https://discord.felix86.com)

## 兼容性
**felix86 不仅仅用于游戏**：我们的目标是支持所有能在 x86 Linux 上运行的应用程序。

以下仅列举部分已能正常运行的应用：

<table>
<tr>
<td><b>游戏启动器</b></td>
<td>
<a href="https://github.com/felix86-emu/compatibility-list/issues/190"><img src="https://img.shields.io/badge/Steam-1B2838?style=for-the-badge&logo=steam&logoColor=white" alt="Steam"></a>
<a href="https://github.com/felix86-emu/compatibility-list/issues/125"><img src="https://img.shields.io/badge/Heroic-4B2E83?style=for-the-badge&logo=heroicgameslauncher&logoColor=white" alt="Heroic"></a>
<a href="https://github.com/felix86-emu/compatibility-list/issues/229"><img src="https://img.shields.io/badge/Epic%20Games%20Store-313131?style=for-the-badge&logo=epicgames&logoColor=white" alt="Epic Games Store"></a>
<a href="https://github.com/felix86-emu/compatibility-list/issues/169"><img src="https://img.shields.io/badge/EA-FF4747?style=for-the-badge&logo=ea&logoColor=white" alt="EA"></a>
<a href="https://github.com/felix86-emu/compatibility-list/issues/207"><img src="https://img.shields.io/badge/Rockstar-FCAF17?style=for-the-badge&logo=rockstargames&logoColor=black" alt="Rockstar"></a>
</td>
</tr>
<tr>
<td><b>应用</b></td>
<td>
<picture><img src="https://img.shields.io/badge/Spotify-1DB954?style=for-the-badge&logo=spotify&logoColor=white" alt="Spotify"></picture>
<picture><img src="https://img.shields.io/badge/%E5%BE%AE%E4%BF%A1-07C160?style=for-the-badge&logo=wechat&logoColor=white" alt="微信"></picture>
<picture><img src="https://img.shields.io/badge/Nginx-009639?style=for-the-badge&logo=nginx&logoColor=white" alt="Nginx"></picture>
<picture><img src="https://img.shields.io/badge/AWS%20CLI-FF9900?style=for-the-badge&logo=gnometerminal&logoColor=white" alt="AWS CLI"></picture>
<a href="https://felix86.com/felix86-26-03/#flatpaks"><img src="https://img.shields.io/badge/Flatpak-4A90D9?style=for-the-badge&logo=flatpak&logoColor=white" alt="Flatpak"></a>
</td>
</tr>
</table>

兼容性列表可在此处找到：https://felix86.com/compat

## 依赖关系
felix86 依赖于多个优秀项目：

- [FEX](https://github.com/FEX-Emu/FEX) 的综合单元测试套件
- [Biscuit](https://github.com/lioncash/biscuit) 用于 RISC-V 代码生成
- [Zydis](https://github.com/zyantific/zydis) 用于解码和反汇编
- [Catch2](https://github.com/catchorg/Catch2) 用于单元测试
- [fmt](https://github.com/fmtlib/fmt) 用于字符串格式化
- [nlohmann/json](https://github.com/nlohmann/json) 用于 JSON 解析
- [tomlc17](https://github.com/cktan/tomlc17) 用于 TOML 解析
- [berkeley-softfloat-3](https://github.com/ucb-bar/berkeley-softfloat-3) 用于 x87 80 位浮点模拟

我们还采用其他项目的二进制测试来验证正确行为并防止回归。    
[测试用例详见此处](https://github.com/felix86-emu/binary_tests)

## 为什么？
开发 felix86 的初衷包括：

- 加深对 x86-64、RISC-V、Linux 和高层模拟的理解
- 探索优化编译器和 JIT（SSA、寄存器分配、优化遍等）
- 了解更多底层细节，如信号、系统调用、程序加载
- 开展一个有趣且具有挑战性的项目

## 还可查看

- [Panda3DS](https://github.com/wheremyfoodat/Panda3DS)，3DS 模拟器，适用于 Windows、macOS、Linux 和 Android
- [shadPS4](https://github.com/shadps4-emu/shadPS4)，领先的 PS4 模拟器之一
- [ChonkyStation3](https://github.com/liuk7071/ChonkyStation3)，实验性 HLE PS3 模拟器，适用于 Windows、macOS 和 Linux


<sub>美术作品不适用 MIT 许可证，请参阅<a href="https://felix86.com/docs/general/art/">署名和条款</a>。</sub>