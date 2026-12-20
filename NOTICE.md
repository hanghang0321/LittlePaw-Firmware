# 小爪语音固件 · 来源与许可

Copyright © 2026 hanghang0321 and LittlePaw contributors.

本仓库由作者授权的原创应用代码、工具与文档按 [MIT](LICENSE) 发布。保留小爪陪伴语音工程的 16 kHz 链路，面向下列开源硬件分别维护。公开版于 2026-12-20 整理，调整了板级驱动、配网、随机设备标识、构建和验证工具。产品名、硬件设计与第三方库各有自己的许可。

- [小爪 Mini M13](https://github.com/hanghang0321/LittlePaw-Mini/tree/M13) 和 [小爪完整版 A2.5](https://github.com/hanghang0321/LittlePaw-Full/tree/A2.5) 的硬件工程和原先的工装包保持 CERN-OHL-P-2.0。原作者将本项目里的应用实现也按 MIT 单独提供。硬件使用说明和署名见各仓库 NOTICE。
- [Waveshare ESP32-S3-AUDIO-Board](https://docs.waveshare.net/ESP32-S3-AUDIO-Board/) 是硬件参考。本项目由社区开发，独立维护，未获微雪或乐鑫的认证或背书。
- ESP-IDF 5.5.2 与第三方组件由构建环境提供。锁定版本和组件校验值可在两个工程的 dependencies.lock 中查看。保留 [各组件许可原文](third-party)。编译结果包含乐鑫的无线驱动和音频处理库，含 VADNet 模型。ESP-SR 等采用附乐鑫产品适用条件的许可，请在许可适用的乐鑫产品上使用并随再分发保留声明。部分库和模型由上游提供预编译文件。
- 依赖信息可参阅 [ESP-IDF](https://github.com/espressif/esp-idf/tree/v5.5.2)、[ESP-SR 2.6.2](https://components.espressif.com/components/espressif/esp-sr/versions/2.6.2/license)、[ESP-DL](https://components.espressif.com/components/espressif/esp-dl/versions/3.3.13)、[编解码驱动](https://components.espressif.com/components/espressif/esp_codec_dev/versions/1.5.11)、[WebSocket 客户端](https://components.espressif.com/components/espressif/esp_websocket_client/versions/1.8.0)。分发时请连同相关通知和许可一起提供。
- 用于可选配网的 [pySerial](https://github.com/pyserial/pyserial) 与开发测试所用 Playwright、esptool、工具链均为独立工具，按各自许可安装，固件镜像不包含桌面工具。
