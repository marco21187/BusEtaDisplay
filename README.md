# ESP32-S3 KMB Bus ETA Display

一個用 **ESP32-S3 + ST7789 2.0 吋屏幕** 製作的九巴到站時間顯示器。裝置可以連接家中 Wi-Fi，自動查詢 KMB ETA，最多顯示 4 組路線/站位，並支援左側自訂圖片和中文站名顯示。

## 功能

- KMB ETA 即時到站查詢
- 最多 4 組獨立路線/站位設定
- 手機網頁設定 Wi-Fi、路線、方向、站位
- 自動載入 KMB Stop ID
- 左側自訂圖片上載、裁剪和預覽
- 支援中文站名顯示
- 設定資料儲存在 ESP32 NVS，不需要每次重新輸入
- 開機長按 `BOOT` 或運行中長按 `BOOT` 約 1.5 秒返回設定模式

## 硬件需求

- ESP32-S3 N16R8
- 2.0 吋 ST7789 非觸控屏幕
- 屏幕解像度：`240 x 320`
- 顯示方向：橫屏 `320 x 240`

## GPIO 腳位

| 功能 | GPIO | 備註 |
| --- | ---: | --- |
| LCD MOSI | 40 | SPI data |
| LCD SCLK | 41 | SPI clock |
| LCD DC | 39 | Data / command |
| LCD CS | -1 | 無 CS |
| LCD RST | -1 | 無 RST |
| LCD Backlight | 42 | 反相，`0 = 開` |
| I2C SDA | 1 | PCA9557 |
| I2C SCL | 2 | PCA9557 |
| BOOT | 0 | 長按進入設定模式 |
| PCA9557 | `0x19` | 需要開 LCD power |

## Arduino IDE 設定

請使用以下設定，尤其是 `Flash Size` 和 `Partition Scheme`。中文字體會令程式變大，使用預設 4MB 分區會編譯失敗。

| 選項 | 設定 |
| --- | --- |
| Board | `ESP32S3 Dev Module` |
| Flash Size | `16MB (128Mb)` |
| Partition Scheme | `Huge APP (3MB No OTA/1MB SPIFFS)` |
| PSRAM | `OPI PSRAM` |
| Upload Speed | `921600` |
| USB Mode | `Hardware CDC and JTAG` |

## 需要安裝的 Library

在 Arduino IDE 的 Library Manager 安裝：

- `ArduinoJson`
- `GFX Library for Arduino`

程式亦會使用 ESP32 Arduino core 內建 library：

- `WiFi`
- `WebServer`
- `DNSServer`
- `Preferences`
- `HTTPClient`
- `WiFiClientSecure`
- `LittleFS`
- `Wire`

## 第一次使用

1. 用 Arduino IDE 打開 `BusEtaDisplay.ino`
2. 按上面設定好 Board、Flash Size、Partition Scheme 和 PSRAM
3. Upload 到 ESP32-S3
4. 開機後，如果未有設定，屏幕會顯示 Setup Mode
5. 用手機連接 Wi-Fi 熱點：

   ```text
   SSID: ESP32-Bus-Setup
   Password: 12345678
   ```

6. 在手機瀏覽器打開：

   ```text
   http://192.168.4.1
   ```

7. 先進入 `Wi-Fi 設定`，填入家中 Wi-Fi
8. 再進入 `巴士路線設定`，設定最多 4 組 KMB 路線和站位
9. 可進入 `圖片設定`，上載和裁剪左側圖片
10. 儲存後裝置會重啟並顯示 ETA

## 路線設定說明

每一組站位包含：

| 欄位 | 例子 | 說明 |
| --- | --- | --- |
| Route | `270A` | KMB 路線號碼 |
| Direction | `outbound` / `inbound` | 去程 / 回程 |
| Service Type | `1` | 一般班次通常用 `1` |
| Stop ID | 自動載入 | KMB 站位 ID |
| Stop Name | `往 尖沙咀東` | 屏幕顯示用站名，可用中文 |

如果 Stop ID 自動載入不到，可以手動輸入 Stop ID 作 fallback。

## Project Structure

```text
BusEtaDisplay/
├── BusEtaDisplay.ino
├── U8g2lib.h
└── README.md
```

- `BusEtaDisplay.ino`：主要 Arduino sketch
- `U8g2lib.h`：啟用 Arduino_GFX UTF-8 / CJK 字體支援的小型 shim
- `README.md`：本說明文件

## Screenshots

實機畫面：

> TODO: 加入 ESP32-S3 屏幕實機相片

設定頁：

> TODO: 加入手機設定頁截圖

## Troubleshooting

### 編譯時顯示 Sketch too big

請確認 Arduino IDE 設定：

```text
Flash Size: 16MB (128Mb)
Partition Scheme: Huge APP (3MB No OTA/1MB SPIFFS)
PSRAM: OPI PSRAM
```

### 中文不能顯示

請確認：

- `U8g2lib.h` 和 `BusEtaDisplay.ino` 在同一個資料夾
- 已安裝 `GFX Library for Arduino`
- 使用 `Huge APP` 分區成功編譯

### Stop ID 載入不到

請先確認：

- ESP32 已連上家中 Wi-Fi
- 手機仍連住 `ESP32-Bus-Setup`
- 路線號碼、方向、Service Type 正確
- Serial Monitor 有沒有顯示 KMB API error

### 只有背光，沒有畫面

請檢查：

- 屏幕是否 ST7789 2.0 吋非觸控版
- MOSI / SCLK / DC / BL 腳位是否一致
- PCA9557 I2C 地址是否為 `0x19`
- 是否有執行 LCD power enable

### 想重新進入設定模式

有兩種方法：

- 開機前按住 `BOOT`，再插電 / reset
- 正常顯示 ETA 時，長按 `BOOT` 約 1.5 秒

## Data Source

本專案使用香港政府資料一線通 / KMB ETA API：

```text
https://data.etabus.gov.hk/v1/transport/kmb/eta/{stop_id}/{route}/{service_type}
```

路線站位資料：

```text
http://data.etabus.gov.hk/v1/transport/kmb/route-stop/{route}/{direction}/{service_type}
```

站名資料：

```text
http://data.etabus.gov.hk/v1/transport/kmb/stop/{stop_id}
```

## Privacy

Wi-Fi SSID 和密碼只會儲存在 ESP32 的 NVS。請不要把包含個人 Wi-Fi、住址、常用站位或私人相片的截圖直接上載到公開 repository。

## License

Personal project. You may change this to MIT License later if you want to make the project openly reusable.
