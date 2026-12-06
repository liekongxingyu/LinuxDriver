# Out-of-Tree Device Tree Compiler Makefile

KDIR ?= /home/Lekong/LinuxDriver/qemu/linux
DTS_SRC := $(CURDIR)/vexpress-v2p-ca9-custom.dts
BUILD_DIR ?= $(CURDIR)/build
DTC := $(KDIR)/scripts/dtc/dtc
CPP := arm-linux-gnueabihf-gcc

DTS_INC := -I$(KDIR)/include -I$(KDIR)/arch/arm/boot/dts/arm -I$(KDIR)/scripts/dtc/include-prefixes

.PHONY: all clean

all:
	@mkdir -p $(BUILD_DIR)
	$(CPP) -E -nostdinc $(DTS_INC) -undef -D__DTS__ -x assembler-with-cpp \
		-o $(BUILD_DIR)/vexpress-v2p-ca9-custom.dts.tmp $(DTS_SRC)
	$(DTC) -I dts -O dtb -b 0 -i $(KDIR)/arch/arm/boot/dts/arm \
		-o $(BUILD_DIR)/vexpress-v2p-ca9-custom.dtb \
		$(BUILD_DIR)/vexpress-v2p-ca9-custom.dts.tmp
	@rm -f $(BUILD_DIR)/vexpress-v2p-ca9-custom.dts.tmp
	@echo ""
	@echo "=========================================================="
	@echo " [SUCCESS] 自定义设备树编译完成！"
	@echo " DTB 文件路径: $(BUILD_DIR)/vexpress-v2p-ca9-custom.dtb"
	@echo "=========================================================="

clean:
	@rm -rf $(BUILD_DIR)
	@echo "DTB build artifacts removed."
