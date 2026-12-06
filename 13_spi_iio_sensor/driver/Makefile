# Kbuild Makefile for Project 13 (Out-of-Tree Build)

KDIR ?= /lib/modules/$(shell uname -r)/build
SRC_DIR := $(CURDIR)
BUILD_DIR ?= $(CURDIR)/build

.PHONY: all clean

all:
	@mkdir -p $(BUILD_DIR)
	@cp -u $(SRC_DIR)/vspi_bus.c $(SRC_DIR)/spi_iio_imu.c $(BUILD_DIR)/
	@printf "obj-m += vspi_bus.o\nobj-m += spi_iio_imu.o\n" > $(BUILD_DIR)/Kbuild
	$(MAKE) -C $(KDIR) M=$(BUILD_DIR) modules
	@echo ""
	@echo "=========================================================="
	@echo " [SUCCESS] Project 13 SPI + IIO 双模块编译完成！"
	@echo "=========================================================="

clean:
	@if [ -d "$(BUILD_DIR)" ]; then \
		$(MAKE) -C $(KDIR) M=$(BUILD_DIR) clean 2>/dev/null || true; \
		rm -rf $(BUILD_DIR); \
	fi
