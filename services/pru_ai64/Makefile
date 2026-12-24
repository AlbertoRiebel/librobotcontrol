# Service that starts the cape firmwares on the AI-64 PRUs.
# The FIRST rule (all) installs nothing: running 'make' with no arguments is safe.
DESTDIR ?=
PREFIX  ?= /usr

all:
	@echo "nothing to build; run 'sudo make install'"

install:
	install -d -m 755 $(DESTDIR)$(PREFIX)/bin
	install -d -m 755 $(DESTDIR)/lib/systemd/system
	install -m 755 rc_pru_ai64 $(DESTDIR)$(PREFIX)/bin/
	install -m 644 pru_ai64.service $(DESTDIR)/lib/systemd/system/
	install -d -m 755 $(DESTDIR)/etc/udev/rules.d $(DESTDIR)/etc/modprobe.d $(DESTDIR)/etc/modules-load.d
	install -m 644 uio/99-rc-pru-ai64.rules $(DESTDIR)/etc/udev/rules.d/
	install -m 644 uio/99-rc-eqep-ai64.rules $(DESTDIR)/etc/udev/rules.d/
	install -m 644 uio/rc-pru-uio.modprobe.conf $(DESTDIR)/etc/modprobe.d/rc-pru-uio.conf
	install -m 644 uio/rc-pru-uio.modules-load.conf $(DESTDIR)/etc/modules-load.d/rc-pru-uio.conf
	@if [ -z "$(DESTDIR)" ]; then systemctl daemon-reload 2>/dev/null || true; systemctl enable pru_ai64.service 2>/dev/null || true; \
		udevadm control --reload 2>/dev/null || true; modprobe -r uio_pdrv_genirq 2>/dev/null || true; modprobe uio_pdrv_genirq 2>/dev/null || true; udevadm trigger --subsystem-match=uio 2>/dev/null || true; udevadm trigger --subsystem-match=counter 2>/dev/null || true; fi
	@echo "Devices are assigned to the users group: programs run by members of that group can use them without root."
	@echo "pru_ai64 installed: sudo systemctl start pru_ai64   (/dev/rc_pru_icssg0 and /dev/rc_pru_icssg1 appear once the overlay with the UIO nodes is loaded)"

uninstall:
	@if [ -z "$(DESTDIR)" ]; then systemctl disable pru_ai64.service 2>/dev/null || true; fi
	rm -f $(DESTDIR)$(PREFIX)/bin/rc_pru_ai64 $(DESTDIR)/lib/systemd/system/pru_ai64.service
	rm -f $(DESTDIR)/etc/udev/rules.d/99-rc-pru-ai64.rules $(DESTDIR)/etc/udev/rules.d/99-rc-eqep-ai64.rules $(DESTDIR)/etc/modprobe.d/rc-pru-uio.conf $(DESTDIR)/etc/modules-load.d/rc-pru-uio.conf
	@if [ -z "$(DESTDIR)" ]; then systemctl daemon-reload 2>/dev/null || true; fi

.PHONY: all install uninstall
