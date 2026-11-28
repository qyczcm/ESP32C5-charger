# ESP32-C5 四路充电监测

当前源码版本：Android App **V1.0.0**；ESP32-C5 固件 **V1.1.0**。四路电压与充电状态已接入测试，实测精度和空槽判断仍待验证。

## 目前进度

- ESP32-C5 使用 ESP-IDF v6.1.1，每 10 秒向 `charger/test` 发送四路 ADC 与 CHRG 数据；已验证 Wi-Fi、MQTT 通信。超量程返回 null 的最新源码尚未烧录实测。
- Android App 可连接 MQTT 服务器、订阅 `charger/test`、显示消息和发送自测消息；安卓手机自测收发成功。页面打开时接收消息。
- ADC 和 CHRG 已接入；电量百分比、空槽识别、后台通知尚未实现。电压需逐路与万用表比对校准；空槽 BAT 端可能有电压，不能将 `charging:false` 判断为已充满。
- 板卡已飞线修正分压：原理图为每路 100 kΩ / 100 kΩ 分压、100 nF 滤波。实板接线和电池充电参数仍需逐路验证。

| 电池槽 | CHRG GPIO | ADC_BAT GPIO | ADC1 通道 |
| --- | --- | --- | --- |
| 1 | 0 | 1 | 0 |
| 2 | 2 | 3 | 2 |
| 3 | 8 | 6 | 5 |
| 4 | 7 | 5 | 4 |

CHRG 使用输入上拉，低电平表示检测到充电信号。GPIO2 和 GPIO7 是启动配置引脚，需检查外部电路的上电电平。

## 项目目录

- `charger_firmware/`：ESP-IDF 固件源码及分区配置。
- `mqtt_android/`：Android 测试 App 源码。
- `CHANGELOG.md`：各版本变更与验证记录。后续每次发布请更新此文件，分别记录 App 和固件版本、变更、测试结果及未完成事项。

## ESP32-C5 构建

安装 ESP-IDF v6.1.1，在不含中文和空格的路径中复制 `charger_firmware`，激活 ESP-IDF PowerShell 后运行：

```powershell
idf.py set-target esp32c5
idf.py menuconfig
idf.py -p COM4 flash monitor
```

在 `Example Connection Configuration` 中设置 Wi-Fi，在 `Charger MQTT settings` 中设置服务器 URI、用户名、密码和主题。串口号按实际修改。固件默认适配已检测到的 4 MB Flash，使用 2 MB factory 应用分区；烧录会覆盖现有应用和分区表。

## Android 构建和使用

使用 Android Studio 打开 `mqtt_android`，需要 Android SDK 36、JDK 21 和 Gradle 9.3.1；项目使用 Android Gradle Plugin 9.1.1 和 Eclipse Paho MQTT 1.2.5。运行 `gradle assembleDebug` 生成调试 APK。App 最低支持 Android 6.0（API 23）。

在手机中输入服务器、端口和 MQTT 凭据，点击连接后自动订阅 `charger/test`。电脑可向同一主题发布消息，或通过 App 自测按钮验证发布和接收。

## 数据与安全

固件发布 JSON，包含 `simulated: false`、递增的 `sequence` 和四个电池槽的 `voltage`（伏特或 `null`）、`charging` 字段。`null` 表示 ADC 校准不可用、采样失败或输入超出预计范围；当前无真实电池百分比，`charging: false` 不能视为已充满。

不要提交 `sdkconfig`、密码、私钥、构建目录或 APK。menuconfig 的 Wi-Fi 和 MQTT 凭据会保存在本机配置文件并编入固件；请使用单独的设备账号。当前测试配置的 MQTT 1883 未加密，正式使用前应启用服务器 TLS、认证和主题权限。
