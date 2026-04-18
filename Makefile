# Makefile for Reaction Speed Test Driver
# Cross-compile for Raspberry Pi 4B

# 模組名稱
obj-m += reaction_driver.o

# Kernel source 路徑（根據你的實際路徑修改）
KDIR = /home/adlink/rpi4-kernel/linux

# 交叉編譯設定
ARCH = arm64
CROSS_COMPILE = aarch64-linux-gnu-

# 樹莓派 IP 或主機名（請修改成你的樹莓派 IP）
RPI_HOST = choco@raspberrypi
RPI_DEST = /home/choco/reaction_game/

# 預設目標
all:
	make -C $(KDIR) M=$(PWD) ARCH=$(ARCH) CROSS_COMPILE=$(CROSS_COMPILE) modules

# 清除編譯產物
clean:
	make -C $(KDIR) M=$(PWD) ARCH=$(ARCH) CROSS_COMPILE=$(CROSS_COMPILE) clean
	rm -f test_app

# 編譯 user space 測試程式（ARM 版本）
test_app: test_app.c reaction_driver.h
	$(CROSS_COMPILE)gcc -o test_app test_app.c -Wall -static

# 傳送到樹莓派
deploy:
	scp reaction_driver.ko $(RPI_HOST):$(RPI_DEST)
	@echo "Driver deployed to Raspberry Pi"

# 編譯並傳送
all-deploy: all deploy

# 完整部署（包含測試程式）
full-deploy: all test_app
	scp reaction_driver.ko test_app $(RPI_HOST):$(RPI_DEST)
	@echo "Driver and test app deployed"

# 顯示幫助
help:
	@echo "Available targets:"
	@echo "  make              - Compile the driver"
	@echo "  make test_app     - Compile test application"
	@echo "  make deploy       - Deploy .ko to Raspberry Pi"
	@echo "  make all-deploy   - Compile and deploy driver"
	@echo "  make full-deploy  - Compile and deploy everything"
	@echo "  make clean        - Clean build files"

.PHONY: all clean deploy all-deploy full-deploy help
