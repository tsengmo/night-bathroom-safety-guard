# night-bathroom-safety-guard
夜間如廁安全守護｜ESP32 + PIR/mmWave + MQTT 長照 AIoT 儀表板：起床離床、浴室停留逾時與夜間照明提醒


## 線上展示

GitHub Pages：https://tsengmo.github.io/night-bathroom-safety-guard/

開啟 `index.html` 即可操作情境模擬：離床如廁、導引燈亮起、浴室停留計時、逾時警示、回到床上與今晚統計。

## 為什麼需要

夜間如廁是長者跌倒的高風險時段：剛醒來血壓變化、光線不足、走道障礙與浴室濕滑同時存在。本專案以非攝影機感測保護隱私，在離床當下點亮導引燈，並在浴室停留異常時通知照護者。

## 功能

- 床邊壓力墊 / PIR 偵測離床，自動亮起暖光導引燈
- mmWave 毫米波確認浴室有人並開始計時（可調 3–30 分鐘門檻）
- 停留達門檻 70% 進入留意、逾時升級警示
- MQTT `care/bathroom/alert` 通知照護者 App / LINE
- 統計起床次數、平均停留與警示次數，協助觀察夜尿變化

## 硬體建議

ESP32、床邊壓力墊或 PIR、mmWave 人體存在感測器、BH1750 照度感測、LED 燈帶與繼電器。

## MQTT 主題

- `care/bed/presence`：床上是否有人
- `care/bathroom/presence`：浴室是否有人
- `care/bathroom/alert`：停留逾時警示

## 作者與授權

曾默（tsengmo）｜MIT License。本專案為照護輔助示範，不取代醫療或照護專業判斷。
