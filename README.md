# reaction_game

在 **Raspberry Pi 4** 上執行的反應時間測試遊戲，以 C 語言撰寫。  
玩家等待 LED 亮起後立刻按下按鈕，程式會測量並顯示反應時間（毫秒）。

---

## 硬體需求

| 元件 | 說明 |
|------|------|
| Raspberry Pi 4 | 任意記憶體版本皆可 |
| LED | 接至 GPIO 輸出腳位（預設：GPIO17） |
| 按鈕 | 接至 GPIO 輸入腳位（預設：GPIO27） |
| 220 Ω 電阻 | LED 限流用 |
| 10 kΩ 電阻 | 按鈕下拉用 |
| 杜邦線 | 麵包板接線用 |

### GPIO 接線圖

```
RPi4 GPIO17 ──[220Ω]── LED(+) ── GND
RPi4 GPIO27 ── 按鈕 ── 3.3V
RPi4 GPIO27 ──[10kΩ]── GND   （下拉電阻）
```

---

## 軟體需求

- GCC（在 Pi 上原生編譯，或使用 `aarch64-linux-gnu-gcc` 交叉編譯）
- [`wiringPi`](https://github.com/WiringPi/WiringPi) 或直接使用 `/dev/gpiomem`

在 Pi 上安裝 WiringPi：

```bash
sudo apt update && sudo apt install wiringpi
```

---

## 專案結構

```
reaction_game/
├── main.c      # 程式進入點與遊戲主迴圈
├── gpio.c      # GPIO 初始化、讀取、寫入函式
├── gpio.h
├── timer.c     # 高精度計時器工具（clock_gettime）
├── timer.h
├── Makefile
├── .gitignore
└── README.md
```

---

## 編譯方式

```bash
# 複製專案
git clone <repo-url>
cd reaction_game

# 在 RPi4 上直接編譯
make

# 從 x86_64 主機交叉編譯
make CROSS_COMPILE=aarch64-linux-gnu-
```

編譯完成後，執行檔會輸出為 `./reaction_game`。

---

## 執行方式

```bash
sudo ./reaction_game
```

> 直接存取 GPIO 需要 `sudo` 權限。  
> 若要免除 sudo，可將使用者加入 `gpio` 群組：
> ```bash
> sudo usermod -aG gpio $USER
> # 登出再登入後生效
> ```

---

## 遊戲玩法

1. 程式隨機等待 `MIN_DELAY_MS` 到 `MAX_DELAY_MS` 毫秒。
2. **LED 亮起** — 這是你的反應信號。
3. 盡快按下**按鈕**。
4. 終端機顯示本輪的**反應時間（毫秒）**。
5. 完成 `NUM_ROUNDS` 輪後，顯示**平均反應時間**。

---

## 參數設定

編輯 `main.c` 頂部的常數即可調整：

| 常數 | 預設值 | 說明 |
|------|--------|------|
| `LED_PIN` | `17` | LED 的 BCM GPIO 腳位 |
| `BUTTON_PIN` | `27` | 按鈕的 BCM GPIO 腳位 |
| `NUM_ROUNDS` | `5` | 每局遊戲的回合數 |
| `MIN_DELAY_MS` | `1000` | LED 亮起前最短延遲（毫秒） |
| `MAX_DELAY_MS` | `5000` | LED 亮起前最長延遲（毫秒） |

---

## 授權

MIT License — 詳見 [LICENSE](LICENSE)。
