/*
 * reaction_driver.h
 * 
 * 反應速度測試系統 - Kernel Driver 標頭檔
 * 基於 GPIO 中斷實現高精度反應時間測量
 * 
 * 硬體配置：
 *   - GPIO 17: LED 輸出
 *   - GPIO 27: 按鈕輸入（中斷觸發）
 * 
 * 作者：choco (r14525077)
 * 平台：Raspberry Pi 4B (ARM64)
 */

#ifndef REACTION_DRIVER_H
#define REACTION_DRIVER_H

#include <linux/ioctl.h>

/* ========================================
 * GPIO 配置
 * ======================================== */
#define GPIO_BASE          512   /* GPIO chip base (Raspberry Pi 4B) */
#define LED_GPIO           22    /* LED 控制腳位 (BCM 編號) */
#define BUTTON_GPIO        27    /* 按鈕輸入腳位 (BCM 編號) */

/* 實際 kernel GPIO 編號 */
#define KERNEL_LED_GPIO    534   /* 512 + 22 */
#define KERNEL_BUTTON_GPIO 539   /* 512 + 27 */

/* ========================================
 * Debounce 設定
 * ======================================== */
#define DEBOUNCE_TIME_MS  20  /* 按鈕防彈跳時間（毫秒） */

/* ========================================
 * 遊戲狀態定義
 * ======================================== */
typedef enum {
    GAME_STATE_IDLE = 0,      /* 閒置狀態 */
    GAME_STATE_READY,         /* 準備狀態（LED 關閉） */
    GAME_STATE_WAITING,       /* 等待玩家反應（LED 亮起） */
    GAME_STATE_FINISHED       /* 遊戲結束 */
} game_state_t;

/* ========================================
 * 反應時間資料結構
 * ======================================== */
struct reaction_data {
    u64 start_time_ns;        /* LED 亮起時間（奈秒） */
    u64 end_time_ns;          /* 按鈕按下時間（奈秒） */
    u64 reaction_time_ns;     /* 反應時間（奈秒） */
    game_state_t state;       /* 當前遊戲狀態 */
    bool valid;               /* 本次測量是否有效 */
};

/* ========================================
 * 統計資料結構
 * ======================================== */
struct reaction_stats {
    u32 total_attempts;       /* 總嘗試次數 */
    u32 valid_attempts;       /* 有效測量次數 */
    u32 false_starts;         /* 搶跑次數 */
    u64 best_time_ns;         /* 最佳反應時間 */
    u64 worst_time_ns;        /* 最差反應時間 */
    u64 total_time_ns;        /* 總反應時間（用於計算平均） */
};

/* ========================================
 * PMU 效能計數器結構（整合 LAB 4）
 * ======================================== */
struct pmu_counters {
    u64 cycles;               /* CPU Cycles */
    u64 instructions;         /* Instructions 執行數 */
    u64 l1d_cache_access;     /* L1 Data Cache 存取次數 */
    u64 l1d_cache_refill;     /* L1 Data Cache Miss 次數 */
    u64 l2_cache_access;      /* L2 Cache 存取次數 */
    u64 l2_cache_refill;      /* L2 Cache Miss 次數 */
};

/* ========================================
 * IRQ Handler 效能分析結構
 * ======================================== */
struct irq_performance {
    u64 handler_entry_time;   /* Handler 進入時間 */
    u64 handler_exit_time;    /* Handler 離開時間 */
    u64 handler_duration_ns;  /* Handler 執行時間（奈秒） */
    struct pmu_counters pmu;  /* PMU 計數器快照 */
};

/* ========================================
 * IOCTL 命令定義
 * ======================================== */
#define REACTION_IOC_MAGIC  'R'

/* 基本控制命令 */
#define IOCTL_LED_ON        _IO(REACTION_IOC_MAGIC, 1)   /* 開啟 LED */
#define IOCTL_LED_OFF       _IO(REACTION_IOC_MAGIC, 2)   /* 關閉 LED */
#define IOCTL_LED_TOGGLE    _IO(REACTION_IOC_MAGIC, 3)   /* 切換 LED */

/* 遊戲控制命令 */
#define IOCTL_START_GAME    _IO(REACTION_IOC_MAGIC, 10)  /* 開始遊戲 */
#define IOCTL_STOP_GAME     _IO(REACTION_IOC_MAGIC, 11)  /* 停止遊戲 */
#define IOCTL_RESET_GAME    _IO(REACTION_IOC_MAGIC, 12)  /* 重置遊戲 */

/* 資料讀取命令 */
#define IOCTL_GET_REACTION  _IOR(REACTION_IOC_MAGIC, 20, struct reaction_data)  /* 讀取反應時間 */
#define IOCTL_GET_STATS     _IOR(REACTION_IOC_MAGIC, 21, struct reaction_stats) /* 讀取統計資料 */
#define IOCTL_GET_IRQ_PERF  _IOR(REACTION_IOC_MAGIC, 22, struct irq_performance) /* 讀取 IRQ 效能 */

/* PMU 控制命令（整合 LAB 4） */
#define IOCTL_PMU_ENABLE    _IO(REACTION_IOC_MAGIC, 30)  /* 啟用 PMU */
#define IOCTL_PMU_DISABLE   _IO(REACTION_IOC_MAGIC, 31)  /* 停用 PMU */
#define IOCTL_PMU_RESET     _IO(REACTION_IOC_MAGIC, 32)  /* 重置 PMU */

/* 除錯命令 */
#define IOCTL_GET_STATE     _IOR(REACTION_IOC_MAGIC, 40, int) /* 讀取當前狀態 */
#define IOCTL_SET_DEBOUNCE  _IOW(REACTION_IOC_MAGIC, 41, int) /* 設定 debounce 時間 */

/* ========================================
 * PMU Event 定義（ARM Cortex-A72）
 * ======================================== */
#define PMU_EVENT_CYCLES           0x11  /* CPU Cycles */
#define PMU_EVENT_INSTRUCTIONS     0x08  /* Instructions */
#define PMU_EVENT_L1D_CACHE        0x04  /* L1 D-Cache Access */
#define PMU_EVENT_L1D_CACHE_REFILL 0x03  /* L1 D-Cache Refill */
#define PMU_EVENT_L2_CACHE         0x16  /* L2 Cache Access */
#define PMU_EVENT_L2_CACHE_REFILL  0x17  /* L2 Cache Refill */

/* ========================================
 * 常數定義
 * ======================================== */
#define DEVICE_NAME     "reaction"       /* 裝置名稱 */
#define CLASS_NAME      "reaction_class" /* 裝置類別名稱 */
#define MAX_HISTORY     100              /* 最大歷史記錄數 */

/* 時間轉換常數 */
#define NS_PER_MS       1000000ULL       /* 奈秒轉毫秒 */
#define NS_PER_US       1000ULL          /* 奈秒轉微秒 */

/* 遊戲參數 */
#define MIN_DELAY_MS    1000             /* 最小延遲時間（毫秒） */
#define MAX_DELAY_MS    5000             /* 最大延遲時間（毫秒） */

#endif /* REACTION_DRIVER_H */

