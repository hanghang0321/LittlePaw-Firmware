# 🐾 小爪Mini M13 · 日常语音固件

绿色单灯、GPIO4 控制功放，带电源监测。正常启动后按住 BOOT 约 7 秒再松开可重新配网。 这份应用配合[小爪控制台](https://github.com/hanghang0321/LittlePaw-Console)使用。

[对应硬件](https://github.com/hanghang0321/LittlePaw-Mini) · [下载合并镜像](https://github.com/hanghang0321/LittlePaw-Firmware/releases/download/v1.0.0/LittlePaw-Mini-M13-Voice-0x0.bin) · [写入和配网](../docs/FLASH.md) · [从源码构建](../docs/BUILD.md)

只适用于相应板型。合并镜像从 0x0 写入，覆盖原配网区。请先按硬件手册完成新板自检。应用已编译和离线验证，尚待实板试用。

在仓库根目录的 ESP-IDF 5.5.2 终端运行 `python tools/build.py mini`。构建成功后在本工程的 `build` 下找到 `LittlePaw-Mini-M13-Voice-0x0.bin`。

SHA-256 为 `7951a7a877fb6cea86e391fa2f0ac96655390425ea5e93e2161b80574bfd7202`。
