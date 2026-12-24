# Cape firmwares for the AI-64 ICSSG PRUs.
#   make                builds the .fw files (uses pru-elf-gcc or clpru/ti-pru-cgt-v2.3 automatically)
#   sudo make install   copies the compiled .fw files to /lib/firmware
PRU_TOOLCHAIN ?= auto
PRU_CC        ?= pru-elf-gcc
PRU_STRIP     ?= pru-elf-strip
CLPRU         ?= clpru
TI_PRU_INC    ?= /usr/share/ti/cgt-pru/include
TI_PRU_LIBDIR ?= /usr/share/ti/cgt-pru/lib
TI_PRU_RTSLIB ?= rtspruv3_le.lib
TI_PRU_CMD    ?= ti_pru_icssg.cmd

CFLAGS        ?= -O2 -Wall -Wextra
CFLAGS_TI     ?= -v3 --c99 -O3 --opt_for_speed=5 -I$(TI_PRU_INC) -Iinclude
LDFLAGS_TI    ?= -v3 -z --stack_size=0x100 --heap_size=0x0 --rom_model --entry_point=_c_int00
INC           := -Iinclude
DESTDIR       ?=
FWDIR         ?= /lib/firmware
DEPS          := include/rc_pru_layout.h include/rc_pru_hal.h include/rc_pru_clock.h include/rc_soft_uart.h include/resource_table_empty.h
FW            := robotics-cape-encoders.fw robotics-cape-servos.fw robotics-cape-dsm.fw robotics-cape-gps.fw

ifeq ($(PRU_TOOLCHAIN),auto)
  ifneq ($(shell command -v $(PRU_CC) 2>/dev/null),)
    PRU_TOOLCHAIN := gnu
  else ifneq ($(shell command -v $(CLPRU) 2>/dev/null),)
    PRU_TOOLCHAIN := ti
  else
    PRU_TOOLCHAIN := missing
  endif
endif

ifeq ($(PRU_TOOLCHAIN),gnu)
define build_fw
	$(PRU_CC) -mmcu=$(1) $(CFLAGS) $(INC) $(2) -o $(3) && $(PRU_STRIP) --strip-debug $(3)
endef
else ifeq ($(PRU_TOOLCHAIN),ti)
DEPS += $(TI_PRU_CMD)
define build_fw
	$(CLPRU) $(CFLAGS_TI) -c $(2) --output_file=$(basename $(3)).obj && $(CLPRU) $(LDFLAGS_TI) --output_file=$(3) $(basename $(3)).obj $(TI_PRU_CMD) -i$(TI_PRU_LIBDIR) -l$(TI_PRU_RTSLIB)
endef
else
define build_fw
	@echo "Neither $(PRU_CC) nor $(CLPRU) was found. Install ti-pru-cgt-v2.3 (on AI-64) or gnupru."; exit 1
endef
endif

all: $(FW)

robotics-cape-encoders.fw: src/encoders.c $(DEPS)
	$(call build_fw,tda4vm.icssg0.pru0,$<,$@)
robotics-cape-servos.fw: src/servos.c $(DEPS)
	$(call build_fw,tda4vm.icssg0.pru1,$<,$@)
robotics-cape-dsm.fw: src/dsm.c $(DEPS)
	$(call build_fw,tda4vm.icssg1.pru0,$<,$@)
robotics-cape-gps.fw: src/gps.c $(DEPS)
	$(call build_fw,tda4vm.icssg1.pru1,$<,$@)

install:
	@for f in $(FW); do [ -f $$f ] || { echo "missing $$f: build it with 'make'"; exit 1; }; done
	install -d -m 755 $(DESTDIR)$(FWDIR)
	install -m 644 $(FW) $(DESTDIR)$(FWDIR)/

clean:
	rm -f *.fw *.obj *.map

.PHONY: all install clean
