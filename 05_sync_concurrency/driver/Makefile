# Kbuild Makefile for sync_driver (Out-of-Tree Build)

KDIR ?= /lib/modules/$(shell uname -r)/build
SRC_DIR := $(CURDIR)
BUILD_DIR ?= $(CURDIR)/build

.PHONY: all clean

all:
	@mkdir -p $(BUILD_DIR)
	@cp -u $(SRC_DIR)/sync_driver.c $(SRC_DIR)/sync_driver.h $(BUILD_DIR)/
	@echo "obj-m += sync_driver.o" > $(BUILD_DIR)/Kbuild
	$(MAKE) -C $(KDIR) M=$(BUILD_DIR) modules
	@echo ""
	@echo "=========================================================="
	@echo " [SUCCESS] 并发同步驱动编译完成！"
	@echo " 驱动文件路径: $(BUILD_DIR)/sync_driver.ko"
	@echo "=========================================================="

clean:
	@if [ -d "$(BUILD_DIR)" ]; then \
		$(MAKE) -C $(KDIR) M=$(BUILD_DIR) clean 2>/dev/null || true; \
		rm -rf $(BUILD_DIR); \
	fi
	@echo "Build artifacts removed."
