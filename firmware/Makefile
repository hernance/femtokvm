# femtokvm — flash + telemetry loop. Thin wrapper over PlatformIO.
#
#   make test        run host-side native tests (gate before flashing)
#   make flash       flash config + firmware to the dev board (DevKitC-1, auto-reset)
#   make flash-prod  same for the S3-Zero (prompts for manual download-mode first)
#   make watch       run the local UDP syslog receiver (tools/femtokvm-syslog)
#
# The DevKitC-1 exposes TWO serial ports (native USB-JTAG + CH9102 bridge). If pio
# picks the wrong one, pass the bridge explicitly, e.g.:
#   make flash PORT=/dev/cu.usbmodemXXXXXXXX
# (port names are per-unit; list with `pio device list`).

DEV_ENV   := esp32-s3-devkitc-1
PROD_ENV  := esp32-s3-zero
DEV_INSTANCE  := vostro-14-5480-bench-01-s3-dev
PROD_INSTANCE := vostro-14-5480-bench-01
SYSLOG_PORT ?= 1514
RECEIVER    := ../tools/femtokvm-syslog

PORT ?=
ifeq ($(PORT),)
  PORT_ENV :=
else
  PORT_ENV := PLATFORMIO_UPLOAD_PORT=$(PORT)
endif

.PHONY: test flash flash-prod watch

test:
	FEMTOK_INSTANCE=$(PROD_INSTANCE) pio test -e native

flash:
	$(PORT_ENV) FEMTOK_INSTANCE=$(DEV_INSTANCE) pio run -e $(DEV_ENV) -t uploadfs
	$(PORT_ENV) FEMTOK_INSTANCE=$(DEV_INSTANCE) pio run -e $(DEV_ENV) -t upload

flash-prod:
	@echo ">>> S3-Zero: enter DOWNLOAD MODE now (hold BOOT, tap RESET, release BOOT), then press Enter."
	@read _
	$(PORT_ENV) FEMTOK_INSTANCE=$(PROD_INSTANCE) pio run -e $(PROD_ENV) -t uploadfs
	$(PORT_ENV) FEMTOK_INSTANCE=$(PROD_INSTANCE) pio run -e $(PROD_ENV) -t upload

watch:
	python3 $(RECEIVER) --port $(SYSLOG_PORT)
