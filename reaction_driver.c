/*
 * reaction_driver.c
 * 
 * 反應速度測試系統 - Kernel Driver 主程式
 * 
 * 功能：
 *   1. Character Device 介面 (/dev/reaction0)
 *   2. GPIO 中斷處理（按鈕）
 *   3. 高精度計時（ktime）
 *   4. PMU 效能分析（整合 LAB 4）
 *   5. Debounce 機制
 *   6. 多執行緒安全（spinlock）
 * 
 * 作者：choco (r14525077)
 * 日期：2025
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/fs.h>
#include <linux/device.h>
#include <linux/gpio.h>
#include <linux/interrupt.h>
#include <linux/ktime.h>
#include <linux/spinlock.h>
#include <linux/uaccess.h>
#include <linux/random.h>
#include <linux/timer.h>
#include <linux/workqueue.h>
#include <linux/delay.h>
#include "reaction_driver.h"

/* ========================================
 * 模組資訊
 * ======================================== */
MODULE_LICENSE("GPL");
MODULE_AUTHOR("choco (r14525077)");
MODULE_DESCRIPTION("GPIO-based Reaction Speed Test Driver with PMU Analysis");
MODULE_VERSION("1.0");

/* ========================================
 * 全域變數
 * ======================================== */
static int major_number;                      /* 主設備號 */
static struct class *reaction_class = NULL;   /* 裝置類別 */
static struct device *reaction_device = NULL; /* 裝置結構 */

static int irq_number;                        /* IRQ 編號 */
static bool led_state = false;                /* LED 狀態 */


/* 反應時間資料 */
static struct reaction_data current_data = {
    .state = GAME_STATE_IDLE,
    .valid = false
};

/* 統計資料 */
static struct reaction_stats stats = {0};

/* IRQ 效能資料 */
static struct irq_performance irq_perf = {0};

/* PMU 啟用旗標 */
static bool pmu_enabled = false;

/* 同步機制 */
static DEFINE_SPINLOCK(data_lock);

/* Debounce 相關 */
static ktime_t last_interrupt_time;
static int debounce_ms = DEBOUNCE_TIME_MS;

/* Timer 用於延遲 LED 亮起 */
static struct timer_list game_timer;

/* ========================================
 * PMU 操作函數（整合 LAB 4）
 * ======================================== */

/* 啟用 PMU */
static inline void pmu_enable(void)
{
    u64 val;
    
    pr_info("reaction_driver: Enabling PMU...\n");
    
    /* 1. 啟用所有計數器並重置 */
    val = 0xF;
    asm volatile("msr PMCR_EL0, %0" : : "r" (val));
    
    /* 2. 啟用 cycle counter (bit 31) 和 event counters (bit 0-5) */
    val = 0x8000003F;
    asm volatile("msr PMCNTENSET_EL0, %0" : : "r" (val));
    
    /* 3. 再次啟用並開始計數 */
    val = 0x7;
    asm volatile("msr PMCR_EL0, %0" : : "r" (val));
    
    /* 4. 測試讀取 */
    asm volatile("mrs %0, PMCCNTR_EL0" : "=r" (val));
    pr_info("reaction_driver: PMU cycle counter initial = %llu\n", val);
    
    pmu_enabled = true;
    pr_info("reaction_driver: PMU enabled\n");
}

/* 停用 PMU */
static inline void pmu_disable(void)
{
    /* 停用所有計數器 */
    asm volatile("msr PMCNTENCLR_EL0, %0" : : "r" ((u64)0x8000003F));
    pmu_enabled = false;
}

/* 配置 PMU Event */
static inline void pmu_config_event(int counter, u32 event)
{
    u64 val = event;
    
    switch(counter) {
        case 0:
            asm volatile("msr PMEVTYPER0_EL0, %0" : : "r" (val));
            break;
        case 1:
            asm volatile("msr PMEVTYPER1_EL0, %0" : : "r" (val));
            break;
        case 2:
            asm volatile("msr PMEVTYPER2_EL0, %0" : : "r" (val));
            break;
        case 3:
            asm volatile("msr PMEVTYPER3_EL0, %0" : : "r" (val));
            break;
        case 4:
            asm volatile("msr PMEVTYPER4_EL0, %0" : : "r" (val));
            break;
        case 5:
            asm volatile("msr PMEVTYPER5_EL0, %0" : : "r" (val));
            break;
    }
}

/* 讀取 PMU 計數器 */
static inline u64 pmu_read_counter(int counter)
{
    u64 val;
    
    if (counter == -1) {
        /* Cycle counter */
        asm volatile("mrs %0, PMCCNTR_EL0" : "=r" (val));
    } else {
        /* Event counter */
        asm volatile("msr PMSELR_EL0, %0" : : "r" ((u64)counter));
        asm volatile("mrs %0, PMXEVCNTR_EL0" : "=r" (val));
    }
    
    return val;
}

/* 重置 PMU 計數器 */
static void pmu_reset_counters(void)
{
    /* 重置所有計數器 */
    asm volatile("msr PMCR_EL0, %0" : : "r" ((u64)0xF));
}

/* 初始化 PMU */
static void pmu_init(void)
{
    pr_info("reaction_driver: Configuring PMU events...\n");
    
    /* 配置 event counter 0 = Instructions */
    pmu_config_event(0, PMU_EVENT_INSTRUCTIONS);
    
    /* 配置其他 counters (可選) */
    pmu_config_event(1, PMU_EVENT_L1D_CACHE);
    pmu_config_event(2, PMU_EVENT_L1D_CACHE_REFILL);
    pmu_config_event(3, PMU_EVENT_L2_CACHE);
    pmu_config_event(4, PMU_EVENT_L2_CACHE_REFILL);
    
    pr_info("reaction_driver: PMU initialized\n");
}

/* 快照 PMU 計數器 */
static void pmu_snapshot(struct pmu_counters *pmu)
{
    if (!pmu_enabled)
        return;
    
    pmu->cycles = pmu_read_counter(-1);
    pmu->instructions = pmu_read_counter(0);
    pmu->l1d_cache_access = pmu_read_counter(1);
    pmu->l1d_cache_refill = pmu_read_counter(2);
    pmu->l2_cache_access = pmu_read_counter(3);
    pmu->l2_cache_refill = pmu_read_counter(4);
    pr_info("reaction_driver: PMU snapshot - cycles=%llu, inst=%llu\n",
            pmu->cycles, pmu->instructions);
}

/* ========================================
 * GPIO 控制函數
 * ======================================== */

/* 開啟 LED */
static void led_on(void)
{
    gpio_set_value(KERNEL_LED_GPIO, 1);
    led_state = true;
    
    /* 驗證是否設定成功 */
    pr_info("reaction_driver: LED ON (gpio_get_value=%d)\n", 
            gpio_get_value(KERNEL_LED_GPIO));
}

/* 關閉 LED */
static void led_off(void)
{
    gpio_set_value(KERNEL_LED_GPIO, 0);
    led_state = false;
    
    /* 驗證是否設定成功 */
    pr_info("reaction_driver: LED OFF (gpio_get_value=%d)\n", 
            gpio_get_value(KERNEL_LED_GPIO));
}

/* 切換 LED */
static void led_toggle(void)
{
    led_state = !led_state;
    gpio_set_value(KERNEL_LED_GPIO, led_state);
    pr_info("reaction_driver: LED Toggle to %d (gpio_get_value=%d)\n", 
            led_state, gpio_get_value(KERNEL_LED_GPIO));
}

/* ========================================
 * 遊戲邏輯函數
 * ======================================== */

/* Timer callback：延遲後亮起 LED */
static void game_timer_callback(struct timer_list *t)
{
    unsigned long flags;
    
    spin_lock_irqsave(&data_lock, flags);
    
    if (current_data.state == GAME_STATE_READY) {
        /* 亮起 LED，記錄開始時間 */
        led_on();
        current_data.start_time_ns = ktime_get_ns();
        current_data.state = GAME_STATE_WAITING;
        
        pr_info("reaction_driver: LED ON, waiting for button press\n");
    }
    
    spin_unlock_irqrestore(&data_lock, flags);
}

/* 開始遊戲 */
static int start_game(void)
{
    unsigned long flags;
    unsigned int delay_ms;
    
    spin_lock_irqsave(&data_lock, flags);
    
    /* 檢查當前狀態 */
    if (current_data.state != GAME_STATE_IDLE) {
        spin_unlock_irqrestore(&data_lock, flags);
        pr_warn("reaction_driver: Game already in progress\n");
        return -EBUSY;
    }
    
    /* 重置資料 */
    current_data.start_time_ns = 0;
    current_data.end_time_ns = 0;
    current_data.reaction_time_ns = 0;
    current_data.valid = false;
    current_data.state = GAME_STATE_READY;
    
    /* 關閉 LED */
    led_off();
    
    /* 產生隨機延遲時間（1-5 秒） */
    get_random_bytes(&delay_ms, sizeof(delay_ms));
    delay_ms = MIN_DELAY_MS + (delay_ms % (MAX_DELAY_MS - MIN_DELAY_MS));
    
    pr_info("reaction_driver: Game started, LED will turn on after %u ms\n", delay_ms);
    
    /* 設定 timer */
    mod_timer(&game_timer, jiffies + msecs_to_jiffies(delay_ms));
    
    stats.total_attempts++;
    
    spin_unlock_irqrestore(&data_lock, flags);
    
    return 0;
}

/* 停止遊戲 */
static void stop_game(void)
{
    unsigned long flags;
    
    spin_lock_irqsave(&data_lock, flags);
    
    /* 取消 timer */
    del_timer(&game_timer);
    
    /* 關閉 LED */
    led_off();
    
    /* 重置狀態 */
    current_data.state = GAME_STATE_IDLE;
    
    spin_unlock_irqrestore(&data_lock, flags);
    
    pr_info("reaction_driver: Game stopped\n");
}

/* 重置統計資料 */
static void reset_stats(void)
{
    unsigned long flags;
    
    spin_lock_irqsave(&data_lock, flags);
    
    memset(&stats, 0, sizeof(stats));
    
    spin_unlock_irqrestore(&data_lock, flags);
    
    pr_info("reaction_driver: Statistics reset\n");
}

/* ========================================
 * 中斷處理函數
 * ======================================== */

/* IRQ Handler */
static irqreturn_t button_irq_handler(int irq, void *dev_id)
{
    unsigned long flags;
    ktime_t current_time;
    ktime_t time_diff;
    bool button_state;
    u64 pmu_cycles_start = 0, pmu_cycles_end = 0;
    bool should_record_pmu = false;
    
    /* 記錄進入時間 */
    irq_perf.handler_entry_time = ktime_get_ns();
    
    /* 讀取按鈕狀態 */
    button_state = gpio_get_value(KERNEL_BUTTON_GPIO);
    
    /* Debounce 檢查 */
    current_time = ktime_get();
    time_diff = ktime_sub(current_time, last_interrupt_time);
    
    if (ktime_to_ms(time_diff) < debounce_ms) {
        goto exit;
    }
    
    last_interrupt_time = current_time;
    
    /* 只處理按下事件 */
    if (button_state != 0) {
        goto exit;
    }
    
    /* 這裡才開始記錄 PMU - 確定是有效按鈕按下 */
    if (pmu_enabled) {
        asm volatile("mrs %0, PMCCNTR_EL0" : "=r" (pmu_cycles_start));
        should_record_pmu = true;
        pr_info("reaction_driver: PMU start reading, cycles_start=%llu\n", pmu_cycles_start);
    }
    
    spin_lock_irqsave(&data_lock, flags);
    
    /* 記錄按下時間 */
    current_data.end_time_ns = ktime_get_ns();
    
    /* 根據遊戲狀態處理 */
    switch (current_data.state) {
        case GAME_STATE_WAITING:
            /* 正確時機：計算反應時間 */
            current_data.reaction_time_ns = 
                current_data.end_time_ns - current_data.start_time_ns;
            current_data.valid = true;
            current_data.state = GAME_STATE_FINISHED;
            
            /* 更新統計 */
            stats.valid_attempts++;
            stats.total_time_ns += current_data.reaction_time_ns;
            
            if (stats.best_time_ns == 0 || 
                current_data.reaction_time_ns < stats.best_time_ns) {
                stats.best_time_ns = current_data.reaction_time_ns;
            }
            
            if (current_data.reaction_time_ns > stats.worst_time_ns) {
                stats.worst_time_ns = current_data.reaction_time_ns;
            }
            
            /* 關閉 LED */
            led_off();
            
            pr_info("reaction_driver: Reaction time = %llu ns (%llu ms)\n",
                    current_data.reaction_time_ns,
                    current_data.reaction_time_ns / NS_PER_MS);
            break;
            
        case GAME_STATE_READY:
            /* 搶跑 */
            current_data.valid = false;
            current_data.state = GAME_STATE_FINISHED;
            stats.false_starts++;
            del_timer(&game_timer);
            pr_warn("reaction_driver: False start!\n");
            break;
            
        case GAME_STATE_IDLE:
        case GAME_STATE_FINISHED:
            break;
    }
    
    spin_unlock_irqrestore(&data_lock, flags);
    
    /* PMU 快照 - 結束（只在有效時） */
    if (should_record_pmu && pmu_enabled) {
        asm volatile("mrs %0, PMCCNTR_EL0" : "=r" (pmu_cycles_end));
        
        /* 計算差值 */
        irq_perf.pmu.cycles = pmu_cycles_end - pmu_cycles_start;
        irq_perf.pmu.instructions = 0;
        irq_perf.pmu.l1d_cache_access = 0;
        irq_perf.pmu.l1d_cache_refill = 0;
        irq_perf.pmu.l2_cache_access = 0;
        irq_perf.pmu.l2_cache_refill = 0;
        
        pr_info("reaction_driver: PMU cycles: start=%llu, end=%llu, delta=%llu\n",
                pmu_cycles_start, pmu_cycles_end, irq_perf.pmu.cycles);
    }
    
exit:
    /* 記錄離開時間 */
    irq_perf.handler_exit_time = ktime_get_ns();
    irq_perf.handler_duration_ns = 
        irq_perf.handler_exit_time - irq_perf.handler_entry_time;
    
    return IRQ_HANDLED;
}

/* ========================================
 * Character Device 操作函數
 * ======================================== */

/* Device Open */
static int device_open(struct inode *inodep, struct file *filep)
{
    pr_info("reaction_driver: Device opened\n");
    return 0;
}

/* Device Release */
static int device_release(struct inode *inodep, struct file *filep)
{
    pr_info("reaction_driver: Device closed\n");
    return 0;
}

/* Device Read */
static ssize_t device_read(struct file *filep, char __user *buffer, 
                           size_t len, loff_t *offset)
{
    struct reaction_data data_copy;
    unsigned long flags;
    int ret;
    
    if (len < sizeof(struct reaction_data))
        return -EINVAL;
    
    spin_lock_irqsave(&data_lock, flags);
    data_copy = current_data;
    spin_unlock_irqrestore(&data_lock, flags);
    
    ret = copy_to_user(buffer, &data_copy, sizeof(struct reaction_data));
    if (ret != 0)
        return -EFAULT;
    
    return sizeof(struct reaction_data);
}

/* Device IOCTL */
static long device_ioctl(struct file *filep, unsigned int cmd, unsigned long arg)
{
    int ret = 0;
    unsigned long flags;
    pr_info("reaction_driver: ioctl called! cmd=0x%x\n", cmd);
    pr_info("reaction_driver: IOCTL_LED_ON defined as 0x%x\n", IOCTL_LED_ON);
    pr_info("reaction_driver: IOCTL_LED_OFF defined as 0x%x\n", IOCTL_LED_OFF);
    /* 直接比對數字，避免 macro 問題 */
    if (cmd == 0x5201) {
        pr_info("reaction_driver: Matched 0x5201 (LED_ON)\n");
        led_on();
        return 0;
    }
    
    if (cmd == 0x5202) {
        pr_info("reaction_driver: Matched 0x5202 (LED_OFF)\n");
        led_off();
        return 0;
    }
    switch (cmd) {
        /* LED 控制 */
        case IOCTL_LED_ON:
            led_on();
            pr_info("reaction_driver: LED ON (manual)\n");
            break;
            
        case IOCTL_LED_OFF:
            led_off();
            pr_info("reaction_driver: LED OFF (manual)\n");
            break;
            
        case IOCTL_LED_TOGGLE:
            led_toggle();
            pr_info("reaction_driver: LED toggled\n");
            break;
            
        /* 遊戲控制 */
        case IOCTL_START_GAME:
            ret = start_game();
            break;
            
        case IOCTL_STOP_GAME:
            stop_game();
            break;
            
        case IOCTL_RESET_GAME:
            reset_stats();
            break;
            
        /* 資料讀取 */
        case IOCTL_GET_REACTION:
            spin_lock_irqsave(&data_lock, flags);
            ret = copy_to_user((void __user *)arg, &current_data, 
                              sizeof(struct reaction_data));
            spin_unlock_irqrestore(&data_lock, flags);
            if (ret != 0)
                ret = -EFAULT;
            break;
            
        case IOCTL_GET_STATS:
            spin_lock_irqsave(&data_lock, flags);
            ret = copy_to_user((void __user *)arg, &stats, 
                              sizeof(struct reaction_stats));
            spin_unlock_irqrestore(&data_lock, flags);
            if (ret != 0)
                ret = -EFAULT;
            break;
            
        case IOCTL_GET_IRQ_PERF:
            spin_lock_irqsave(&data_lock, flags);
            ret = copy_to_user((void __user *)arg, &irq_perf, 
                              sizeof(struct irq_performance));
            spin_unlock_irqrestore(&data_lock, flags);
            if (ret != 0)
                ret = -EFAULT;
            break;
            
        /* PMU 控制 */
        case IOCTL_PMU_ENABLE:
            pmu_enable();
            pr_info("reaction_driver: PMU enabled\n");
            break;
            
        case IOCTL_PMU_DISABLE:
            pmu_disable();
            pr_info("reaction_driver: PMU disabled\n");
            break;
            
        case IOCTL_PMU_RESET:
            pmu_reset_counters();
            pr_info("reaction_driver: PMU counters reset\n");
            break;
            
        /* 除錯命令 */
        case IOCTL_GET_STATE:
            spin_lock_irqsave(&data_lock, flags);
            ret = put_user((int)current_data.state, (int __user *)arg);
            spin_unlock_irqrestore(&data_lock, flags);
            break;
            
        case IOCTL_SET_DEBOUNCE:
            if (arg >= 0 && arg <= 100) {
                debounce_ms = arg;
                pr_info("reaction_driver: Debounce set to %d ms\n", debounce_ms);
            } else {
                ret = -EINVAL;
            }
            break;
            
        default:
            ret = -ENOTTY;
            break;
    }
    
    return ret;
}

/* File Operations 結構 */
static struct file_operations fops = {
    .owner = THIS_MODULE,
    .open = device_open,
    .release = device_release,
    .read = device_read,
    .unlocked_ioctl = device_ioctl,
    .compat_ioctl   = device_ioctl,
};

/* ========================================
 * 模組初始化與清除
 * ======================================== */

/* 模組初始化 */
static int __init reaction_driver_init(void)
{
    int ret;
    
    pr_info("reaction_driver: Initializing\n");
    
    /* 註冊 character device */
    major_number = register_chrdev(0, DEVICE_NAME, &fops);
    if (major_number < 0) {
        pr_err("reaction_driver: Failed to register character device\n");
        return major_number;
    }
    pr_info("reaction_driver: Registered with major number %d\n", major_number);
    
    /* 驗證 fops */
    pr_info("reaction_driver: fops.unlocked_ioctl = %p\n", fops.unlocked_ioctl);
    pr_info("reaction_driver: fops.open = %p\n", fops.open);
    
    /* 建立裝置類別 */
    reaction_class = class_create(CLASS_NAME);
    if (IS_ERR(reaction_class)) {
        unregister_chrdev(major_number, DEVICE_NAME);
        pr_err("reaction_driver: Failed to create device class\n");
        return PTR_ERR(reaction_class);
    }
    
    /* 建立裝置 */
    reaction_device = device_create(reaction_class, NULL, 
                                   MKDEV(major_number, 0), NULL, 
                                   DEVICE_NAME "0");
    if (IS_ERR(reaction_device)) {
        class_destroy(reaction_class);
        unregister_chrdev(major_number, DEVICE_NAME);
        pr_err("reaction_driver: Failed to create device\n");
        return PTR_ERR(reaction_device);
    }
    
    /* ========================================
     * GPIO 初始化 - 使用 gpiod API
     * ======================================== */
    
    /* 請求 LED GPIO */
    ret = gpio_request(KERNEL_LED_GPIO, "reaction_led");
    if (ret) {
        pr_err("reaction_driver: Failed to request LED GPIO %d (kernel gpio-%d), error=%d\n", 
               LED_GPIO, KERNEL_LED_GPIO, ret);
        goto error_device;
    }
    pr_info("reaction_driver: LED GPIO %d requested\n", LED_GPIO);
    
    /* 設定 LED 為輸出，初始值為 0 (OFF) */
    ret = gpio_direction_output(KERNEL_LED_GPIO, 0);
    if (ret) {
        pr_err("reaction_driver: Failed to set LED GPIO direction, error=%d\n", ret);
        goto error_gpio_led;
    }
    pr_info("reaction_driver: LED GPIO %d (kernel gpio-%d) initialized as OUTPUT\n", 
            LED_GPIO, KERNEL_LED_GPIO);
    
    /* 請求按鈕 GPIO */
    ret = gpio_request(KERNEL_BUTTON_GPIO, "reaction_button");
    if (ret) {
        pr_err("reaction_driver: Failed to request button GPIO %d (kernel gpio-%d), error=%d\n", 
               BUTTON_GPIO, KERNEL_BUTTON_GPIO, ret);
        goto error_gpio_led;
    }
    pr_info("reaction_driver: Button GPIO %d requested\n", BUTTON_GPIO);
    
    /* 設定按鈕為輸入 */
    ret = gpio_direction_input(KERNEL_BUTTON_GPIO);
    if (ret) {
        pr_err("reaction_driver: Failed to set button GPIO direction, error=%d\n", ret);
        goto error_gpio_button;
    }
    pr_info("reaction_driver: Button GPIO %d (kernel gpio-%d) initialized as INPUT\n", 
            BUTTON_GPIO, KERNEL_BUTTON_GPIO);
    
    /* 取得 IRQ 編號 */
    irq_number = gpio_to_irq(KERNEL_BUTTON_GPIO);
    
    if (irq_number < 0) {
        pr_err("reaction_driver: Failed to get IRQ number\n");
        ret = irq_number;
        goto error_gpio_button;
    }
    
    /* 註冊 IRQ Handler */
    ret = request_irq(irq_number, button_irq_handler,
                     IRQF_TRIGGER_FALLING,
                     "reaction_button_irq", NULL);
    if (ret) {
        pr_err("reaction_driver: Failed to request IRQ %d\n", irq_number);
        goto error_irq;
    }
    
    pr_info("reaction_driver: IRQ %d registered for GPIO %d\n", 
            irq_number, BUTTON_GPIO);
    
    /* 初始化 timer */
    timer_setup(&game_timer, game_timer_callback, 0);
    
    /* 初始化 PMU */
    pmu_init();
    
    /* 初始化 debounce 時間 */
    last_interrupt_time = ktime_get();
    
    pr_info("reaction_driver: Initialization complete\n");
    pr_info("reaction_driver: Device created at /dev/%s0\n", DEVICE_NAME);
    pr_info("reaction_driver: LED GPIO: %d (kernel gpio-%d), Button GPIO: %d (kernel gpio-%d)\n", 
        LED_GPIO, KERNEL_LED_GPIO, BUTTON_GPIO, KERNEL_BUTTON_GPIO);
    
    return 0;
    
error_irq:
    free_irq(irq_number, NULL);
error_gpio_button:
    gpio_free(KERNEL_BUTTON_GPIO);
error_gpio_led:
    gpio_free(KERNEL_LED_GPIO);
error_device:
    device_destroy(reaction_class, MKDEV(major_number, 0));
    class_destroy(reaction_class);
    unregister_chrdev(major_number, DEVICE_NAME);
    return ret;
}

/* 模組清除 */
static void __exit reaction_driver_exit(void)
{
    pr_info("reaction_driver: Cleaning up\n");
    
    /* 停止遊戲 */
    stop_game();
    
    /* 釋放 IRQ */
    free_irq(irq_number, NULL);
    
    /* 關閉 LED */
    led_off();
    
    /* 釋放 GPIO */
    gpio_free(KERNEL_LED_GPIO);
    gpio_free(KERNEL_BUTTON_GPIO);
    
    /* 停用 PMU */
    if (pmu_enabled)
        pmu_disable();
    
    /* 移除裝置 */
    device_destroy(reaction_class, MKDEV(major_number, 0));
    class_destroy(reaction_class);
    unregister_chrdev(major_number, DEVICE_NAME);
    
    pr_info("reaction_driver: Cleanup complete\n");
}

module_init(reaction_driver_init);
module_exit(reaction_driver_exit);

