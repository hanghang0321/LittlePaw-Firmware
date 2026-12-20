# 给小爪写入第一份语音固件

[返回选板页](../README.md) · [下载镜像](https://github.com/hanghang0321/LittlePaw-Firmware/releases/tag/v1.0.0) · [控制台](https://github.com/hanghang0321/LittlePaw-Console)

## 先分清三个动作

| 目的 | 操作 | 对已有数据的影响 |
| --- | --- | --- |
| 新板验收 | 按硬件仓库里的工装说明逐项确认 | 按工装的独立手册操作 |
| 换网络 | 日常程序启动后长按 BOOT，Mini 约 7 秒，完整版约 4 秒，再松开 | 保留已有设备身份。只换 Wi-Fi 且服务器地址相同时，可保留已有设备令牌 |
| 换成日常语音程序 | 从 0x0 写入对应的 Voice 镜像 | 会覆盖固件、分区和原配网区，不能当作保留设置的升级 |

### Windows 推荐方法

下载 [Windows x64 控制台](https://github.com/hanghang0321/LittlePaw-Console/releases/download/v1.0.0/LittlePaw-Console-Windows-x64.exe)，核对[校验值](https://github.com/hanghang0321/LittlePaw-Console/releases/download/v1.0.0/SHA256SUMS.txt)。关闭串口监视器，只连接目标板。在「固件与配网」选择模型与串口。再次核对实物和型号。写入后等待校验成功。未启动时松开 BOOT 并点按 RESET。

### 也可以手动写入

使用官方 [esptool 4.14.0](https://github.com/espressif/esptool/releases/tag/v4.14.0) 和 Python 3。下面命令中的 PORT 要换成你亲自确认的目标板串口，IMAGE 要换成上面选择的完整文件名。只对已完成首板验收、允许覆盖的未加密开发板操作。需要保留时请先另行备份。备份可能含私密内容，勿上传。

```sh
python -m pip install esptool==4.14.0 pyserial==3.5
python -m esptool --chip esp32s3 --port PORT flash_id
```

确认是 **ESP32-S3、16 MB Flash**。核对下表的 SHA-256。Windows 可用 `Get-FileHash -Algorithm SHA256 .\IMAGE`，Linux 可用 `sha256sum IMAGE`。若芯片、闪存或文件不匹配，请停下核对。

| 合并镜像 | SHA-256 |
| --- | --- |
| `LittlePaw-Mini-M13-Voice-0x0.bin` | `7951a7a877fb6cea86e391fa2f0ac96655390425ea5e93e2161b80574bfd7202` |
| `LittlePaw-Full-A2.5-Voice-0x0.bin` | `57902e8c61027dd967a5af8f6d9edb77b3da527c626b8dd5e1622db8a14187d4` |

```sh
python -m esptool --chip esp32s3 --port PORT --baud 460800 write_flash 0x0 IMAGE
```

这条命令会写板。**只写所选的一份文件**。不要再叠加 bootloader、分区表或工装。不要使用强制选项或修改 eFuse。等工具正常退出并显示数据校验通过，再松开 BOOT，必要时按 RESET。

## 从 USB 读一次临时热点码

在本仓库根目录执行以下命令。第一条只列出可选的原生 USB Serial/JTAG 端口，第二条才会请求所选设备回复。

```sh
python tools/pair_usb.py
python tools/pair_usb.py --port PORT
```

只在配网热点启动期间有效。电脑要用原生 USB 数据口。Windows 也可以点「读取配网码」。如果使用串口终端，波特率设为 115200，发送一行 `LP-PAIR?` 并带换行。别把含有回复的屏幕或串口记录上传。读完请关闭串口。

- **没找到串口**　确认使用数据线，关闭占用串口的程序。按住 Key4，点按 Key5，松开 Key4 可进下载模式。读热点码时需运行应用，请松开两键再按一次 Key5。
- **手机能连热点但没弹窗**　保持连接并暂时关闭自动切网。手动输入 `http://192.168.4.1/`。服务器地址形如 `ws://电脑的局域网地址:18792/voice/ws`，用控制台生成即可。切勿把电脑回环地址填给板子。
- **云端连接不上**　只填写你的服务器域名，如 `wss://voice.example.org/voice/ws`。需要可信的证书链、WebSocket 升级、DNS 和网络校时。不要跳过证书检查。
- **重刷后无法沿用旧设备**　重刷会让旧的本地身份消失。在控制台撤销原设备令牌并生成新凭据，重新核对角色和工具权限。访客单独建档。
- **有声音却听不清**　回到对应硬件验收手册，核对拾音孔、回采通路、扬声器和供电。先用低音量测试。不要把扬声器任一端接地。
