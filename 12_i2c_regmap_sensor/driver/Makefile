# Kbuild Makefile for Project 12 (Out-of-Tree Build)

KDIR ?= /lib/modules/$(shell uname -r)/build
SRC_DIR := $(CURDIR)
BUILD_DIR ?= $(CURDIR)/build

.PHONY: all clean

all:
	@mkdir -p $(BUILD_DIR)
	@cp -u $(SRC_DIR)/vi2c_bus.c $(SRC_DIR)/i2c_regmap_sensor.c $(SRC_DIR)/i2c_sensor_driver.h $(BUILD_DIR)/
	@printf "obj-m += vi2c_bus.o\nobj-m += i2c_regmap_sensor.o\n" > $(BUILD_DIR)/Kbuild
	$(MAKE) -C $(KDIR) M=$(BUILD_DIR) modules
	@echo ""
	@echo "=========================================================="
	@echo " [SUCCESS] Project 12 双模块编译完成！"
	@echo "  1. $(BUILD_DIR)/vi2c_bus.ko"
	@echo "  2. $(BUILD_DIR)/i2c_regmap_sensor.ko"
	@echo "=========================================================="

clean:
	@if [ -d "$(BUILD_DIR)" ]; then \
		$(MAKE) -C $(KDIR) M=$(BUILD_DIR) clean 2>/dev/null || true; \
		rm -rf $(BUILD_DIR); \
	fi
	@echo "Build artifacts removed."
