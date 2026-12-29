# 夜間如廁安全守護 Night Bathroom Safety Guard

長輩夜間起床如廁，是跌倒風險最高的時刻之一。本專案以**床邊壓力墊 + 走道 PIR 路徑感測 + 浴室門磁 + 如廁停留超時**，在**不裝攝影機、不錄音**的前提下，守護夜間如廁安全：離床自動點亮夜燈、追蹤移動路徑、停留過久或長時間無動作時提醒家人，並以 AI 風險分數彙整當晚狀態。

![status](https://img.shields.io/badge/status-showcase-blue) ![platform](https://img.shields.io/badge/platform-ESP32-green) ![privacy](https://img.shields.io/badge/camera-none-lightgrey)

## 特色

- 🛏️ **床邊壓力墊離床偵測**：壓力釋放即判定離床，第一時間點亮走道夜燈。
- 👀 **PIR 路徑確認**：HC-SR501 人體紅外線感測走道移動，確認長輩確實往浴室方向移動。
- 🚪 **門磁 + 停留計時**：浴室門磁簧開關觸發後開始計時，超過門檻（預設 10 分鐘）發出超時提醒。
- 🚨 **無動作警示**：離床後走道長時間無移動，可能是跌倒或不適，立即警示家人查看。
- 🧠 **AI 風險分數**：整合起床次數、移動狀態、停留時間，輸出 0–100 分風險評估。
- 📷 **無攝影機、重隱私**：只上報狀態事件，不蒐集影像與聲音，適合臥室與浴室場景。
- 📡 **ESP32 + MQTT**：狀態、警示、指令分主題上報，可串接 Home Assistant、LINE Notify 或自建儀表板。
- 🌙 **儀表板**：開啟 `index.html` 為**真實模式預設**（等待裝置、不顯示假數據）；無硬體時可手動切換示範模式展示完整流程，示範數據明確標示。

## 系統架構

```text
床邊壓力墊 ──┐
走道 PIR ────┤
浴室門磁 ────┼──► ESP32 ──► 夜燈（繼電器／MOSFET）
             │       │
             │       └──► MQTT Broker
             │              ├─ home/night-bathroom/state   狀態（retained）
             │              ├─ home/night-bathroom/alert   警示事件
             │              ├─ home/night-bathroom/cmd     遠端指令
             │              └─ home/night-bathroom/availability  在線狀態（LWT）
             │
             └──► index.html 儀表板（模擬模式／可改接 MQTT 即時資料）
```

狀態機：`in_bed → bed_exit → hallway → in_bathroom → returning → in_bed`
任一階段逾時（停留超時、走道無動作）都會提高風險分數並發送警示。

## 硬體清單

| 元件 | 用途 | 備註 |
|---|---|---|
| ESP32 DevKit | 主控、Wi-Fi、MQTT | Arduino 開發環境 |
| 床邊壓力墊／FSR 壓力感測 | 離床偵測 | 類比輸出，需依墊子校正門檻 |
| HC-SR501 PIR | 走道人體移動感測 | 調整延遲與靈敏度旋鈕 |
| 磁簧開關 reed switch | 浴室門開關偵測 | 門框與門片各一 |
| 繼電器模組／MOSFET | 走道夜燈控制 | 注意市電隔離與用電安全 |
| 蜂鳴器（可選） | 本地警示音 | 避免夜間過度驚嚇，音量適中 |
| 5V 電源供應器 | 系統供電 | 建議使用穩壓電源 |

## 接線表

| ESP32 腳位 | 連接元件 | 說明 |
|---|---|---|
| GPIO 34 | 壓力墊／FSR 分壓輸出 | ADC 輸入，門檻 `PRESSURE_IN_BED_THRESHOLD` 需校正 |
| GPIO 27 | HC-SR501 OUT | 高電位代表偵測到移動 |
| GPIO 26 | 磁簧開關 | 另一端接 GND，`INPUT_PULLUP`，門開為高電位 |
| GPIO 25 | 夜燈繼電器／MOSFET Gate | 高電位點亮夜燈 |
| GPIO 33 | 蜂鳴器 | 可選，警示時短鳴 |
| GPIO 2 | 狀態 LED | 板載 LED，連線常亮、高風險閃爍 |
| 3.3V／5V | 各感測器 VCC | 依元件規格供電，共地 GND |

> ⚠️ 涉及市電的夜燈控制請使用合格繼電器模組並做好絕緣；不熟悉市電接線時，請改用低壓 LED 燈條。

## MQTT 主題

| 主題 | 方向 | 說明 |
|---|---|---|
| `home/night-bathroom/state` | ESP32 → Broker | 每 5 秒上報狀態 JSON（retained） |
| `home/night-bathroom/alert` | ESP32 → Broker | 離床、進入浴室、停留超時、無動作等事件 |
| `home/night-bathroom/cmd` | Broker → ESP32 | 遠端指令，如 `{"light":"on"}`、`{"reset_trips":true}` |
| `home/night-bathroom/availability` | ESP32 → Broker | `online`／`offline`（LWT） |

狀態 JSON 範例：

```json
{
  "device": "night-bathroom-guard-01",
  "state": "in_bathroom",
  "in_bed": false,
  "pir_motion": false,
  "door_open": true,
  "night_light": true,
  "dwell_sec": 245,
  "trips_tonight": 2,
  "risk_score": 42,
  "uptime_sec": 3600
}
```

警示類型：`bed_exit`、`bathroom_enter`、`dwell_warn`、`dwell_timeout`、`no_motion`、`returned_to_bed`。

## 快速開始

### 1. 儀表板（真實模式預設；示範免硬體）

線上版：https://tsengmo.github.io/night-bathroom-safety-guard/（也可直接用瀏覽器開啟 `index.html`）。預設真實模式訂閱 MQTT 等待裝置，裝置未上線時只顯示等待與 `--`、不顯示假數據；切換到示範模式後可看到模擬的風險分數、感測卡片、路徑追蹤、趨勢圖與警示列表，並可用上方按鈕切換情境：

- ✅ 正常如廁
- ⏰ 久坐超時
- 🚨 無動作警示
- 🔁 頻繁夜尿

儀表板 CSS/JS 內嵌於單一 HTML，唯一外部相依為 CDN 載入的 MQTT.js（載入失敗時頁面仍會顯示並提示，真實連線需網路）；支援手機與桌面響應式版面。

### 2. 燒錄 ESP32 韌體

1. Arduino IDE 安裝 ESP32 開發板支援與 `PubSubClient` 函式庫。
2. 開啟 `firmware/night-bathroom-safety-guard.ino`。
3. 將佔位符改為自己的設定（切勿把真實密碼提交到公開 repo）：
   - `YOUR_WIFI_SSID`、`YOUR_WIFI_PASSWORD`
   - `YOUR_MQTT_BROKER`（Broker 主機名稱或 IP）
4. 依實際壓力墊校正 `PRESSURE_IN_BED_THRESHOLD`，並視需求調整 `DWELL_TIMEOUT_MS`（預設 10 分鐘）。
5. 選擇 ESP32 Dev Module 開發板與連接埠，上傳韌體。
6. 以 MQTT 客戶端訂閱 `home/night-bathroom/#` 驗證上報。

## 檔案結構

```text
night-bathroom-safety-guard/
├── index.html                                      # 儀表板（繁體中文、響應式；真實模式預設）
├── firmware/
│   └── night-bathroom-safety-guard.ino             # ESP32 Arduino 韌體
├── README.md
├── LICENSE
└── .gitignore
```

## 安全聲明

本專案為居家輔助提醒與技術展示系統，**不是醫療器材**，不能取代醫療診斷、照護人員巡視或緊急救援服務。感測結果可能受安裝位置、環境干擾與個人習慣影響，可能出現誤報或漏報。若長輩身體不適、跌倒或長時間未回應，請立即聯絡家人、照護人員或撥打緊急電話。

安裝時請注意：壓力墊與線材不可造成絆倒風險；浴室環境潮濕，電子元件應避開水氣；夜燈亮度以看清路徑但不刺眼為原則。

## 授權

MIT License，詳見 [LICENSE](LICENSE)。
