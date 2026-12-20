![小爪语音固件 · Mini M13 与 Full A2.5](docs/welcome.png)

# 🐾 小爪语音固件

小爪是一只可以插话的语音小伙伴。板子负责听和说，电脑负责识别、聊天和合成声音。这里是两套可以分别编译的 ESP32-S3 工程，配一套[小爪控制台](https://github.com/hanghang0321/LittlePaw-Console)。

[💾 两款固件下载](https://github.com/hanghang0321/LittlePaw-Firmware/releases/tag/v1.0.0)　·　[🪟 Windows 版控制台](https://github.com/hanghang0321/LittlePaw-Console/releases/download/v1.0.0/LittlePaw-Console-Windows-x64.exe)　·　[📖 下载离线上手卡](https://github.com/hanghang0321/LittlePaw-Firmware/releases/download/v1.0.0/LittlePaw-Guide.html)　·　[🛠 自己编译](docs/BUILD.md)

> **先看手里是哪一块。** 这是一套供小爪开源硬件首板验证的应用固件。两款 USB 标识一样，驱动和功放控制不同。不要凭电脑显示的串口名称选板，也不要刷到正在用的设备、官方原板或其他相似板上。

## 🌱 找到自己的小爪

| 手里的板 | 最容易认的地方 | 推荐日常固件 | 工程 |
| --- | --- | --- | --- |
| [小爪 Mini M13](https://github.com/hanghang0321/LittlePaw-Mini) | 长方形小板，单颗绿灯，有电池接口 | [下载 Mini 的 BIN](https://github.com/hanghang0321/LittlePaw-Firmware/releases/download/v1.0.0/LittlePaw-Mini-M13-Voice-0x0.bin) | [mini](mini) |
| [小爪完整版 A2.5](https://github.com/hanghang0321/LittlePaw-Full) | 圆板，七颗彩灯围成一圈 | [下载完整版的 BIN](https://github.com/hanghang0321/LittlePaw-Firmware/releases/download/v1.0.0/LittlePaw-Full-A2.5-Voice-0x0.bin) | [full](full) |

两份都是从 **0x0** 写入的合并镜像，含引导程序、分区表、应用和 VAD 模型。写入会覆盖配网区。新打样的板子先用硬件仓库里的专用自检程序，确认电源与音频通路后，再换这里的日常语音固件。

## 💬 从第一次见面到第一句话

1. **接好小喇叭和 USB 数据线。** Windows 用户打开[小爪控制台](https://github.com/hanghang0321/LittlePaw-Console/releases/tag/v1.0.0)，选「固件与配网」。程序已经带了两份镜像，按板上版本选择，只连接目标板，确认串口后开始写入。已刷过对应版本的板子可以跳过写入。
2. **建一个小伙伴。** 在控制台设置管理员密码，填写自己的对话、语音识别和合成服务，选 16 kHz 实时识别。添加设备，选角色，在电脑上保留设备二维码。
3. **拿到热点的临时密码。** 小爪处于配网状态时，在「固件与配网」点「读取配网码」。浏览器版也可在电脑的本机控制台用 Chrome 或 Edge 查看。只读码就能配对，不必再次写入。
4. **用手机连上热点。** 名字以 `LittlePaw-Mini-` 或 `LittlePaw-Full-` 开头。输入刚才的 12 位码，没有互联网也保持连接。手机相机扫电脑显示的设备二维码，选家里的 2.4 GHz Wi-Fi 并保存。未自动弹出时，在手机浏览器输入 `http://192.168.4.1/`，手动填设备地址与令牌。
5. **等控制台显示在线。** 说“讲一个十秒钟的小故事”，再插一句“换个结局”。能听到它停下并接住新话题，就是一次完整的试聊。

热点码只用于这次加入临时网络。**二维码里另有设备令牌，请勿截图分享。** 热点码和设备二维码都无需填模型 API Key。使用第三方语音和模型服务可能有费用，需按自己的账户开通。

## 🪄 按哪个键、看哪盏灯

| 日常语音程序 | Mini M13 | 完整版 A2.5 |
| --- | --- | --- |
| 进入配网 | 绿灯双闪 | 蓝色光点沿灯环移动 |
| 重新配网 | 正常启动后按住 BOOT 约 7 秒，松开 | 正常启动后按住 BOOT 约 4 秒，松开 |
| 休眠 | 按住 BOOT 至少 2.5 秒、不足 6 秒，松开。按 RESET 唤醒 | 没有 Mini 的深睡手势 |
| 调试入口 | [电源与按键](mini/main/mini_power.c) | [七色灯效](full/main/ring.c) |

- BOOT 是 Key4。RESET 是 Key5。要进下载模式，按住 BOOT，点按并松开 RESET，再松开 BOOT。**重新配网时请在正常运行后操作**，两种手势不同。
- 手机连热点失败、换过电脑、找不到端口或使用 Linux 时，可查看[手动写入与常见问题](docs/FLASH.md)。
- 语音处理包含 16 kHz 全双工采放、AEC 回声消除、VAD 语音检测、播放缓冲和插话中断。两款都要配合服务端工作。完整版的扩展接口仍保留在硬件上，本应用不使用相机、屏幕和 TF 卡。

## 🔎 这版检查了什么

- 两个目标均用 ESP-IDF 5.5.2 编译。镜像检查了芯片、分区偏移、应用名称、校验和、模型内容和空白 NVS，并与 esptool 独立合并的结果比对。见 [Mini 报告](verification/mini.json)、[完整版报告](verification/full.json)、[SHA-256 校验表](https://github.com/hanghang0321/LittlePaw-Firmware/releases/download/v1.0.0/SHA256SUMS.txt)。
- 电脑测试覆盖收音分段、播放队列、USB 解析、Mini 按键和低压逻辑、完整版灯环。模拟手机完成了局域网与服务器两条配网流程。**还没有在两款新制 PCB 上进行首次通电、射频、回声或续航实测。**
- 预置镜像没有用户 Wi-Fi、固定热点密码、设备身份、模型密钥或家庭控制授权。首次配网生成随机身份。设备保存配置后，NVS 中会有网络资料。此开发版默认不启用安全启动与闪存加密，请妥善保管实物。

## 🧵 许可与来源

由作者授权的原创软件使用 [MIT](LICENSE)。硬件继续使用 CERN-OHL-P 2.0。乐鑫语音库、无线驱动、模型及其他依赖保留各自许可，详见[来源与许可](NOTICE.md)及[可下载的完整声明](https://github.com/hanghang0321/LittlePaw-Firmware/releases/download/v1.0.0/Firmware-Notices.txt)。
