KDIR ?= /lib/modules/$(shell uname -r)/build
SRC_DIR := $(CURDIR)
BUILD_DIR ?= $(CURDIR)/build

.PHONY: all clean

all:
	@mkdir -p $(BUILD_DIR)
	@cp -u $(SRC_DIR)/vnet_napi_driver.c $(BUILD_DIR)/
	@echo "obj-m += vnet_napi_driver.o" > $(BUILD_DIR)/Kbuild
	$(MAKE) -C $(KDIR) M=$(BUILD_DIR) modules

clean:
	@if [ -d "$(BUILD_DIR)" ]; then \
		$(MAKE) -C $(KDIR) M=$(BUILD_DIR) clean 2>/dev/null || true; \
		rm -rf $(BUILD_DIR); \
	fi
