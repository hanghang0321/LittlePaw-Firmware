# 🐾 小爪完整版 A2.5 · 日常语音固件

七彩灯环、TCA9555 控制功放。正常启动后按住 BOOT 约 4 秒再松开可重新配网。 这份应用配合[小爪控制台](https://github.com/hanghang0321/LittlePaw-Console)使用。

[对应硬件](https://github.com/hanghang0321/LittlePaw-Full) · [下载合并镜像](https://github.com/hanghang0321/LittlePaw-Firmware/releases/download/v1.0.0/LittlePaw-Full-A2.5-Voice-0x0.bin) · [写入和配网](../docs/FLASH.md) · [从源码构建](../docs/BUILD.md)

只适用于相应板型。合并镜像从 0x0 写入，覆盖原配网区。请先按硬件手册完成新板自检。应用已编译和离线验证，尚待实板试用。

在仓库根目录的 ESP-IDF 5.5.2 终端运行 `python tools/build.py full`。构建成功后在本工程的 `build` 下找到 `LittlePaw-Full-A2.5-Voice-0x0.bin`。

SHA-256 为 `57902e8c61027dd967a5af8f6d9edb77b3da527c626b8dd5e1622db8a14187d4`。
