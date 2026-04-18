/*
 * test_app.c
 * 
 * User Space 測試程式
 * 用於測試反應速度測試系統 Driver
 * 
 * 編譯：gcc -o test_app test_app.c -Wall
 * 執行：sudo ./test_app
 */

#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <string.h>
#include <errno.h>
#include "reaction_driver.h"

#define DEVICE_PATH "/dev/reaction0"

/* 顏色輸出 */
#define COLOR_RESET   "\033[0m"
#define COLOR_RED     "\033[31m"
#define COLOR_GREEN   "\033[32m"
#define COLOR_YELLOW  "\033[33m"
#define COLOR_BLUE    "\033[34m"
#define COLOR_MAGENTA "\033[35m"
#define COLOR_CYAN    "\033[36m"
#define COLOR_BOLD    "\033[1m"

/* 清除螢幕 */
void clear_screen(void)
{
    printf("\033[2J\033[H");
}

/* 顯示選單 */
void show_menu(void)
{
    printf("\n");
    printf(COLOR_BOLD COLOR_CYAN);
    printf("╔════════════════════════════════════════════════════════╗\n");
    printf("║     反應速度測試系統 - User Space 控制程式            ║\n");
    printf("╚════════════════════════════════════════════════════════╝\n");
    printf(COLOR_RESET);
    printf("\n");
    printf(COLOR_YELLOW "基本控制：" COLOR_RESET "\n");
    printf("  1. 開始遊戲\n");
    printf("  2. 停止遊戲\n");
    printf("  3. 讀取反應時間\n");
    printf("  4. 顯示統計資料\n");
    printf("  5. 重置統計資料\n");
    printf("\n");
    printf(COLOR_YELLOW "LED 控制：" COLOR_RESET "\n");
    printf("  6. LED ON\n");
    printf("  7. LED OFF\n");
    printf("  8. LED Toggle\n");
    printf("\n");
    printf(COLOR_YELLOW "效能分析：" COLOR_RESET "\n");
    printf("  9. 啟用 PMU\n");
    printf("  a. 停用 PMU\n");
    printf("  b. 讀取 IRQ 效能資料\n");
    printf("\n");
    printf(COLOR_YELLOW "除錯：" COLOR_RESET "\n");
    printf("  c. 讀取當前狀態\n");
    printf("  d. 設定 Debounce 時間\n");
    printf("\n");
    printf("  0. 離開\n");
    printf("\n");
    printf("請選擇功能: ");
}

/* 顯示反應時間 */
void display_reaction(int fd)
{
    struct reaction_data data;
    int ret;
    
    ret = ioctl(fd, IOCTL_GET_REACTION, &data);
    if (ret < 0) {
        perror("Failed to get reaction data");
        return;
    }
    
    printf("\n");
    printf(COLOR_BOLD "===== 反應時間測量結果 =====" COLOR_RESET "\n");
    printf("狀態: ");
    
    switch (data.state) {
        case GAME_STATE_IDLE:
            printf(COLOR_YELLOW "閒置\n" COLOR_RESET);
            break;
        case GAME_STATE_READY:
            printf(COLOR_CYAN "準備中（等待 LED 亮起）\n" COLOR_RESET);
            break;
        case GAME_STATE_WAITING:
            printf(COLOR_GREEN "等待玩家按下按鈕\n" COLOR_RESET);
            break;
        case GAME_STATE_FINISHED:
            printf(COLOR_BLUE "已完成\n" COLOR_RESET);
            break;
        default:
            printf("未知\n");
    }
    
    printf("有效: %s\n", data.valid ? COLOR_GREEN "是" COLOR_RESET : COLOR_RED "否" COLOR_RESET);
    
    if (data.valid) {
        double ms = (double)data.reaction_time_ns / 1000000.0;
        printf("\n");
        printf(COLOR_BOLD COLOR_GREEN "反應時間: %.3f ms (%.0f ns)\n" COLOR_RESET, 
               ms, (double)data.reaction_time_ns);
        
        /* 評級 */
        printf("評級: ");
        if (ms < 150) {
            printf(COLOR_MAGENTA "★★★★★ 超快！\n" COLOR_RESET);
        } else if (ms < 200) {
            printf(COLOR_GREEN "★★★★ 很快\n" COLOR_RESET);
        } else if (ms < 250) {
            printf(COLOR_CYAN "★★★ 快\n" COLOR_RESET);
        } else if (ms < 300) {
            printf(COLOR_YELLOW "★★ 普通\n" COLOR_RESET);
        } else {
            printf(COLOR_RED "★ 加油！\n" COLOR_RESET);
        }
    } else {
        printf(COLOR_RED "\n本次測量無效（可能是搶跑）\n" COLOR_RESET);
    }
    
    printf("\n");
}

/* 顯示統計資料 */
void display_stats(int fd)
{
    struct reaction_stats stats;
    int ret;
    
    ret = ioctl(fd, IOCTL_GET_STATS, &stats);
    if (ret < 0) {
        perror("Failed to get statistics");
        return;
    }
    
    printf("\n");
    printf(COLOR_BOLD "===== 統計資料 =====" COLOR_RESET "\n");
    printf("總嘗試次數: %u\n", stats.total_attempts);
    printf("有效次數: %u\n", stats.valid_attempts);
    printf("搶跑次數: %u\n", stats.false_starts);
    
    if (stats.valid_attempts > 0) {
        double best_ms = (double)stats.best_time_ns / 1000000.0;
        double worst_ms = (double)stats.worst_time_ns / 1000000.0;
        double avg_ms = (double)stats.total_time_ns / stats.valid_attempts / 1000000.0;
        
        printf("\n");
        printf(COLOR_GREEN "最佳時間: %.3f ms\n" COLOR_RESET, best_ms);
        printf("最差時間: %.3f ms\n", worst_ms);
        printf(COLOR_CYAN "平均時間: %.3f ms\n" COLOR_RESET, avg_ms);
        printf("成功率: %.1f%%\n", 
               (double)stats.valid_attempts / stats.total_attempts * 100.0);
    } else {
        printf(COLOR_YELLOW "\n尚無有效測量資料\n" COLOR_RESET);
    }
    
    printf("\n");
}

/* 顯示 IRQ 效能 */
void display_irq_performance(int fd)
{
    struct irq_performance perf;
    int ret;
    
    ret = ioctl(fd, IOCTL_GET_IRQ_PERF, &perf);
    if (ret < 0) {
        perror("Failed to get IRQ performance data");
        return;
    }
    
    printf("\n");
    printf(COLOR_BOLD "===== IRQ Handler 效能分析 =====" COLOR_RESET "\n");
    printf("Handler 執行時間: %llu ns (%.3f us)\n", 
           perf.handler_duration_ns,
           (double)perf.handler_duration_ns / 1000.0);
    
    printf("\n" COLOR_BOLD "PMU 計數器：" COLOR_RESET "\n");
    printf("CPU Cycles:        %llu\n", perf.pmu.cycles);
    printf("Instructions:      %llu\n", perf.pmu.instructions);
    printf("L1D Cache Access:  %llu\n", perf.pmu.l1d_cache_access);
    printf("L1D Cache Refill:  %llu\n", perf.pmu.l1d_cache_refill);
    printf("L2 Cache Access:   %llu\n", perf.pmu.l2_cache_access);
    printf("L2 Cache Refill:   %llu\n", perf.pmu.l2_cache_refill);
    
    if (perf.pmu.instructions > 0) {
        double ipc = (double)perf.pmu.instructions / perf.pmu.cycles;
        printf("\n" COLOR_CYAN "IPC: %.3f\n" COLOR_RESET, ipc);
    }
    
    if (perf.pmu.l1d_cache_access > 0) {
        double l1_miss_rate = (double)perf.pmu.l1d_cache_refill / 
                              perf.pmu.l1d_cache_access * 100.0;
        printf(COLOR_CYAN "L1D Miss Rate: %.3f%%\n" COLOR_RESET, l1_miss_rate);
    }
    
    if (perf.pmu.l2_cache_access > 0) {
        double l2_miss_rate = (double)perf.pmu.l2_cache_refill / 
                              perf.pmu.l2_cache_access * 100.0;
        printf(COLOR_CYAN "L2 Miss Rate: %.3f%%\n" COLOR_RESET, l2_miss_rate);
    }
    
    printf("\n");
}

/* 主程式 */
int main(void)
{
    int fd;
    char choice[10];
    int debounce;
    
    /* 開啟裝置 */
    fd = open(DEVICE_PATH, O_RDWR);
    if (fd < 0) {
        fprintf(stderr, COLOR_RED "Error: Cannot open %s\n" COLOR_RESET, DEVICE_PATH);
        fprintf(stderr, "請確認：\n");
        fprintf(stderr, "1. Driver 是否已載入 (lsmod | grep reaction)\n");
        fprintf(stderr, "2. 裝置檔案是否存在 (ls -l %s)\n", DEVICE_PATH);
        fprintf(stderr, "3. 是否有權限 (sudo chmod 666 %s)\n", DEVICE_PATH);
        return 1;
    }
    
    printf(COLOR_GREEN "成功開啟 %s\n" COLOR_RESET, DEVICE_PATH);
    
    while (1) {
        show_menu();
        
        if (fgets(choice, sizeof(choice), stdin) == NULL)
            break;
        
        /* 移除換行符 */
        choice[strcspn(choice, "\n")] = 0;
        
        switch (choice[0]) {
            case '1':
                printf(COLOR_YELLOW "\n準備開始遊戲...\n" COLOR_RESET);
                printf("請等待 LED 亮起後立即按下按鈕！\n");
                if (ioctl(fd, IOCTL_START_GAME) < 0) {
                    perror("Failed to start game");
                } else {
                    printf(COLOR_GREEN "遊戲已開始！\n" COLOR_RESET);
                }
                sleep(1);
                break;
                
            case '2':
                if (ioctl(fd, IOCTL_STOP_GAME) < 0) {
                    perror("Failed to stop game");
                } else {
                    printf(COLOR_GREEN "遊戲已停止\n" COLOR_RESET);
                }
                break;
                
            case '3':
                display_reaction(fd);
                break;
                
            case '4':
                display_stats(fd);
                break;
                
            case '5':
                if (ioctl(fd, IOCTL_RESET_GAME) < 0) {
                    perror("Failed to reset statistics");
                } else {
                    printf(COLOR_GREEN "統計資料已重置\n" COLOR_RESET);
                }
                break;
                
            case '6':
                if (ioctl(fd, IOCTL_LED_ON) < 0) {
                    perror("Failed to turn on LED");
                } else {
                    printf(COLOR_GREEN "LED ON\n" COLOR_RESET);
                }
                break;
                
            case '7':
                if (ioctl(fd, IOCTL_LED_OFF) < 0) {
                    perror("Failed to turn off LED");
                } else {
                    printf(COLOR_YELLOW "LED OFF\n" COLOR_RESET);
                }
                break;
                
            case '8':
                if (ioctl(fd, IOCTL_LED_TOGGLE) < 0) {
                    perror("Failed to toggle LED");
                } else {
                    printf(COLOR_CYAN "LED Toggled\n" COLOR_RESET);
                }
                break;
                
            case '9':
                if (ioctl(fd, IOCTL_PMU_ENABLE) < 0) {
                    perror("Failed to enable PMU");
                } else {
                    printf(COLOR_GREEN "PMU 已啟用\n" COLOR_RESET);
                }
                break;
                
            case 'a':
            case 'A':
                if (ioctl(fd, IOCTL_PMU_DISABLE) < 0) {
                    perror("Failed to disable PMU");
                } else {
                    printf(COLOR_YELLOW "PMU 已停用\n" COLOR_RESET);
                }
                break;
                
            case 'b':
            case 'B':
                display_irq_performance(fd);
                break;
                
            case 'c':
            case 'C':
                {
                    int state;
                    if (ioctl(fd, IOCTL_GET_STATE, &state) < 0) {
                        perror("Failed to get state");
                    } else {
                        printf("\n當前狀態: %d ", state);
                        switch (state) {
                            case GAME_STATE_IDLE: printf("(IDLE)\n"); break;
                            case GAME_STATE_READY: printf("(READY)\n"); break;
                            case GAME_STATE_WAITING: printf("(WAITING)\n"); break;
                            case GAME_STATE_FINISHED: printf("(FINISHED)\n"); break;
                            default: printf("(UNKNOWN)\n");
                        }
                    }
                }
                break;
                
            case 'd':
            case 'D':
                printf("請輸入 Debounce 時間 (ms, 0-100): ");
                if (scanf("%d", &debounce) == 1) {
                    getchar(); /* 清除換行符 */
                    if (ioctl(fd, IOCTL_SET_DEBOUNCE, debounce) < 0) {
                        perror("Failed to set debounce");
                    } else {
                        printf(COLOR_GREEN "Debounce 設定為 %d ms\n" COLOR_RESET, debounce);
                    }
                }
                break;
                
            case '0':
                printf(COLOR_YELLOW "\n再見！\n" COLOR_RESET);
                close(fd);
                return 0;
                
            default:
                printf(COLOR_RED "無效的選項\n" COLOR_RESET);
        }
        
        printf("\n按 Enter 繼續...");
        getchar();
        clear_screen();
    }
    
    close(fd);
    return 0;
}
