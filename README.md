# ESP32-C5 四路充电监测

当前版本：Android App **V1.0.0**；ESP32-C5 固件 **V1.0.0**。本版本用于验证 MQTT 通信，电池数据均为模拟值，不代表真实电池状态。

## 目前进度

- ESP32-C5 使用 ESP-IDF v6.1.1，已验证连接 Wi-Fi 和 MQTT 服务器，并每 10 秒向 `charger/test` 发送四路模拟数据。电脑订阅端已收到消息。
- Android App 可连接 MQTT 服务器、订阅 `charger/test`、显示消息和发送自测消息；安卓手机自测收发成功。页面打开时接收消息。
- 充电板的 ADC 和 CHRG 尚未接入固件，电压采集、电量计算、空槽识别、后台通知均尚未实现。手机显示固件模拟数据仍需用户验证。
- 原理图显示每路 ADC 采用 100 kΩ / 100 kΩ 分压、100 nF 滤波；实板引脚、上拉、供电及电池充电参数需接线前确认。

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

测试固件发布 JSON，包含 `simulated: true`、递增的 `sequence` 和四个电池槽的 `voltage`、`charging` 字段。当前无真实电池百分比；`charging: false` 不能视为已充满。

不要提交 `sdkconfig`、密码、私钥、构建目录或 APK。menuconfig 的 Wi-Fi 和 MQTT 凭据会保存在本机配置文件并编入固件；请使用单独的设备账号。当前测试配置的 MQTT 1883 未加密，正式使用前应启用服务器 TLS、认证和主题权限。
