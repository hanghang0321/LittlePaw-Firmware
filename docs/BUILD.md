# 从源码做出两份独立的镜像

[返回首页](../README.md) · [查看第三方组件](../NOTICE.md)

## 环境与命令

在 [ESP-IDF 5.5.2](https://docs.espressif.com/projects/esp-idf/en/v5.5.2/esp32s3/get-started/index.html) 的已激活终端中，从仓库根目录运行。首次构建由组件管理器按各自的 `dependencies.lock` 下载依赖。两个工程各有自己的 `build`、`sdkconfig` 和 `managed_components`。不要混用。

```sh
python tools/build.py mini
python tools/build.py full
```

也可运行 `python tools/build.py both --jobs 4 --check-release`，检查是否与发布版逐字节一致。脚本只构建和校验，不打开串口。工具链、依赖、已有 sdkconfig 或代码变化都可能改变哈希。建议在新检出的目录验证。产物在各自的 `build/` 下，以 `-Voice-0x0.bin` 结尾，旁边有 `image-check.json`。

手工构建时进入对应工程，依次运行 `idf.py build` 和 `python ../tools/merge.py mini`。完整版把最后的参数改为 `full`。工程固定为 ESP32-S3。合并工具为正式配置提供严格检查，做个性化参数修改时也要同步审查断言。

## 硬件差异

| 项目 | Mini M13 / M1 | 完整版 A2.5 |
| --- | --- | --- |
| 主控 | ESP32-S3-WROOM-1-N16R8 | ESP32-S3R8，外接 W25Q128JVSIQ |
| 存储 | 16 MB Flash，8 MB Octal PSRAM | 16 MB Flash，8 MB Octal PSRAM |
| 音频 | ES7210 采集，ES8311 播放，PAM8302A 功放 | 同一音频链，独立板级实现 |
| 功放使能 | GPIO4 | TCA9555 的 EXIO8，P1.0 |
| GPIO38 | 状态灯 | 7 颗 WS2812B-2020-V6，RMT |
| 录放初值 | 播放 82，麦克风 21 dB，回采 24 dB | 播放 70，麦克风 24 dB，回采 30 dB |
| 电源 | 监测 SYS、VBUS 与充电状态，支持深睡 | 使用完整版电源电路，不执行 Mini 电源策略 |

- I²C 使用 GPIO10 / 11，分别为 SCL / SDA。音频 MCLK、BCLK、LRCK、RX、TX 依次为 GPIO12–16。MIC1、MIC2 采集，MIC3 为功放前的回采参考。
- Mini 的 GPIO5、6 接充电状态，ADC1 通道 0、1 分别测 SYS、VBUS。有效测量显示无有效 USB 供电且 SYS 持续低于 3250 mV 约 6 秒时，运行中的应用请求深睡。此逻辑仅为辅助措施，不能替代电池保护。
- 固件使用 16 kHz 双工、VADNet1 Medium、AEC 和可打断播放。声音参数是首测起点，需装壳后再测回声与啸叫。Wi-Fi、提示灯与音频状态见各工程的 `main/`。

## 合并镜像布局

采用 DIO 40 MHz Flash，80 MHz Octal PSRAM。板端存储布局相同，**应用不可互换**。

| 起始地址 | 内容 | 说明 |
| --- | --- | --- |
| `0x000000` | 引导程序 | ESP32-S3 |
| `0x008000` | 分区表 | 工程内 partitions.csv |
| `0x009000` | NVS | 大小 0x6000，发布时填充 FF |
| `0x00F000` | PHY 初始化区 | 大小 0x1000，发布时填充 FF |
| `0x010000` | factory 应用 | 分区 6 MiB |
| `0x610000` | 语音模型 | 分区 4 MiB，镜像只到模型数据结尾 |

这是覆盖式整包，未分配 OTA 双槽。擦除镜像写入范围以外的旧资料不在本工具的功能之内。设备配置按板型放在独立的 NVS 名字空间 `lp_mini` 或 `lp_full`，控制器使用每台独立的令牌和随机设备 ID。

## 无需开发板的测试

在普通 Python 环境运行。主机逻辑测试需要支持 C11 的 cc 或 Zig，网页测试使用 Playwright 和本机 Chrome。

```sh
python tests/host_checks.py
python tests/test_usb.py
python -m pip install playwright
python mini/tests/check_portal.py
python full/tests/check_portal.py
```

Zig 用户使用 `python tests/host_checks.py --cc zig`。所有这些测试都不写入硬件。请在实物上另行验证冷启动、USB、双麦、回采、灯效、按键、网络掉线恢复、真实语音延迟和供电。
