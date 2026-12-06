# Kbuild Makefile for Project 04 (Out-of-Tree Build)

KDIR ?= /lib/modules/$(shell uname -r)/build
SRC_DIR := $(CURDIR)
BUILD_DIR ?= $(CURDIR)/build

.PHONY: all clean

all:
	@mkdir -p $(BUILD_DIR)
	@cp -u $(SRC_DIR)/vgpio_ctrl.c $(SRC_DIR)/gpiod_switch.c $(SRC_DIR)/gpiod_switch.h $(BUILD_DIR)/
	@printf "obj-m += vgpio_ctrl.o\nobj-m += gpiod_switch.o\n" > $(BUILD_DIR)/Kbuild
	$(MAKE) -C $(KDIR) M=$(BUILD_DIR) modules
	@echo ""
	@echo "=========================================================="
	@echo " [SUCCESS] Project 04 双驱动编译完成！"
	@echo "  1. $(BUILD_DIR)/vgpio_ctrl.ko"
	@echo "  2. $(BUILD_DIR)/gpiod_switch.ko"
	@echo "=========================================================="

clean:
	@if [ -d "$(BUILD_DIR)" ]; then \
		$(MAKE) -C $(KDIR) M=$(BUILD_DIR) clean 2>/dev/null || true; \
		rm -rf $(BUILD_DIR); \
	fi
	@echo "Build artifacts removed."
