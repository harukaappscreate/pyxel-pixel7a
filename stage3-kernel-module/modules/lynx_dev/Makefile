obj-m += lynx_dev.o

KDIR ?= $(HOME)/kernel/common
LLVM ?= -17

all:
	$(MAKE) -C $(KDIR) M=$(PWD) ARCH=arm64 LLVM=$(LLVM) LLVM_IAS=1 modules

clean:
	$(MAKE) -C $(KDIR) M=$(PWD) clean
