<div align="center">

<a href="https://felix86.com"><img src="https://cdn.felix86.com/images/felix86.png" width="300"></a>

[![Version](https://img.shields.io/github/v/release/felix86-emu/felix86?style=for-the-badge&label=version&color=brightgreen)](https://github.com/felix86-emu/felix86/releases/latest) [![Build](https://img.shields.io/github/actions/workflow/status/felix86-emu/felix86/build.yml?branch=master&style=for-the-badge)](https://github.com/felix86-emu/felix86/actions/workflows/build.yml) [![License](https://img.shields.io/github/license/felix86-emu/felix86?style=for-the-badge&color=blue)](./LICENSE)

[![Website](https://img.shields.io/badge/Website-felix86.com-red?style=for-the-badge)](https://felix86.com) [![Discord](https://img.shields.io/badge/Discord-Join-5865F2?style=for-the-badge&logo=discord&logoColor=white)](https://discord.gg/TgBxgFwByU) [![中文](https://img.shields.io/badge/README-%E4%B8%AD%E6%96%87-brightgreen?style=for-the-badge)](./README_CN.md)

</div>

# felix86: Run x86 and x86-64 games on RISC-V

felix86 is a Linux userspace emulator that allows you to run x86 and x86-64 programs on RISC-V processors

## Features

<table>
<tr>
<td align="center" valign="top" width="33%">
<img src="https://felix86.com/images/felix86GamingIcon_small.webp" width="140">
<h3>Optimized for gaming</h3>
<p>Run Steam and Windows games with Proton and fast OpenGL and Vulkan passthrough. <a href="https://felix86.com/compat">200+ games and apps confirmed working</a></p>
</td>
<td align="center" valign="top" width="33%">
<img src="https://felix86.com/images/felix86ScienceIcon_small.webp" width="140">
<h3>Seriously fast</h3>
<p>Optimizing just-in-time recompiler, <a href="https://felix86.com/benchmarks">up to 80% of native speed</a>. Supports all extensions up to x86-64-v3, including AVX2</p>
</td>
<td align="center" valign="top" width="33%">
<img src="https://felix86.com/images/felix86ThinkIcon_small.webp" width="140">
<h3>Extensively tested</h3>
<p>We care a lot about accuracy. Validated against a wide range of tests, Linux programs, and games</p>
</td>
</tr>
</table>

## See it in action

<table>
<tr>
<td align="center" width="33%">
<a href="https://github.com/felix86-emu/compatibility-list/issues/169"><img src="docs/screenshots/nfsheat.webp" alt="Need for Speed Heat running on felix86"></a>
<br><b>Need for Speed Heat</b>
</td>
<td align="center" width="33%">
<a href="https://github.com/felix86-emu/compatibility-list/issues/165"><img src="docs/screenshots/tekken8.webp" alt="TEKKEN 8 running on felix86"></a>
<br><b>TEKKEN 8</b>
</td>
<td align="center" width="33%">
<a href="https://github.com/felix86-emu/compatibility-list/issues/183"><img src="docs/screenshots/doometernal.webp" alt="DOOM Eternal running on felix86"></a>
<br><b>DOOM Eternal</b>
</td>
</tr>
</table>

## Getting started

### Ubuntu/Debian/Bianbu and others
Run the following command:

```bash
curl -fsSL https://install.felix86.com | bash
```

This command downloads and runs a script which installs felix86 and a rootfs of your choice.

Documentation for developers and users can be found here: https://felix86.com/docs

Feel free to join our **Discord server**: [https://discord.felix86.com](https://discord.felix86.com)

## Compatibility
**felix86 isn't just for games**: We aim to support any application that runs on x86 Linux.

Here are some that work, among many more:

<table>
<tr>
<td><b>Game launchers</b></td>
<td>
<a href="https://github.com/felix86-emu/compatibility-list/issues/190"><img src="https://img.shields.io/badge/Steam-1B2838?style=for-the-badge&logo=steam&logoColor=white" alt="Steam"></a>
<a href="https://github.com/felix86-emu/compatibility-list/issues/125"><img src="https://img.shields.io/badge/Heroic-4B2E83?style=for-the-badge&logo=heroicgameslauncher&logoColor=white" alt="Heroic"></a>
<a href="https://github.com/felix86-emu/compatibility-list/issues/229"><img src="https://img.shields.io/badge/Epic%20Games%20Store-313131?style=for-the-badge&logo=epicgames&logoColor=white" alt="Epic Games Store"></a>
<a href="https://github.com/felix86-emu/compatibility-list/issues/169"><img src="https://img.shields.io/badge/EA-FF4747?style=for-the-badge&logo=ea&logoColor=white" alt="EA"></a>
<a href="https://github.com/felix86-emu/compatibility-list/issues/207"><img src="https://img.shields.io/badge/Rockstar-FCAF17?style=for-the-badge&logo=rockstargames&logoColor=black" alt="Rockstar"></a>
</td>
</tr>
<tr>
<td><b>Apps</b></td>
<td>
<picture><img src="https://img.shields.io/badge/Spotify-1DB954?style=for-the-badge&logo=spotify&logoColor=white" alt="Spotify"></picture>
<picture><img src="https://img.shields.io/badge/WeChat-07C160?style=for-the-badge&logo=wechat&logoColor=white" alt="WeChat"></picture>
<picture><img src="https://img.shields.io/badge/Nginx-009639?style=for-the-badge&logo=nginx&logoColor=white" alt="Nginx"></picture>
<picture><img src="https://img.shields.io/badge/AWS%20CLI-FF9900?style=for-the-badge&logo=gnometerminal&logoColor=white" alt="AWS CLI"></picture>
<a href="https://felix86.com/felix86-26-03/#flatpaks"><img src="https://img.shields.io/badge/Flatpak-4A90D9?style=for-the-badge&logo=flatpak&logoColor=white" alt="Flatpak"></a>
</td>
</tr>
</table>

A compatibility list can be found here: https://felix86.com/compat

## Dependencies
felix86 relies on several great projects:

- [FEX](https://github.com/FEX-Emu/FEX)'s comprehensive unit test suite
- [Biscuit](https://github.com/lioncash/biscuit) for RISC-V code emission
- [Zydis](https://github.com/zyantific/zydis) for decoding and disassembly
- [Catch2](https://github.com/catchorg/Catch2) for unit testing
- [fmt](https://github.com/fmtlib/fmt) for string formatting
- [nlohmann/json](https://github.com/nlohmann/json) for JSON parsing
- [tomlc17](https://github.com/cktan/tomlc17) for TOML parsing
- [berkeley-softfloat-3](https://github.com/ucb-bar/berkeley-softfloat-3) for x87 80-bit float emulation

We also use binary tests from other projects to verify correct behavior and prevent regressions.    
[You can find these tests here.](https://github.com/felix86-emu/binary_tests)

## Why?
felix86 was started for several reasons, including:

- Gaining a deeper understanding of x86-64, RISC-V, Linux, and high-level emulation
- Exploring optimizing compilers and JITs (SSA, register allocation, optimization passes, etc.)
- To learn more about low level details, such as signals, syscalls, program loading
- Taking on a fun and challenging project

## Also Check Out

- [Panda3DS](https://github.com/wheremyfoodat/Panda3DS), a 3DS emulator for Windows, macOS, Linux, and Android
- [shadPS4](https://github.com/shadps4-emu/shadPS4), one of the leading PS4 emulators
- [ChonkyStation3](https://github.com/liuk7071/ChonkyStation3), experimental HLE PS3 emulator for Windows, macOS and Linux


<sub>Art is not covered by the MIT license, see <a href="https://felix86.com/docs/general/art/">credits and terms</a>.</sub>