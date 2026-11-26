# TREX CRT on ABI 3 (T104.3). See the SDK's mk/app.mk (make SDK=<the SDK's folder>). An application with screens: lib_register registers what they bind to.
APP_NAME = trex_crt
APP_VERSION = 1.1
APP_RES = transient
APP_REG = 1
APP_NEEDS = base>=4.0 cart_port>=1.0
APP_MENU = app.toml
APP_CSRCS = src/trex_main.c src/ui_shim.c src/cart_base.c src/cart_screen.c src/cart_dumper.c src/cart_writer.c src/cart_inspector.c src/eapi_drivers.c
APP_CCSRCS = glue.cc
APP_INC = -Isrc -I.
include $(SDK)/mk/app.mk

# base>=4.0: the C64's bus and the cartridge port through api->root's io group and the driver table (MultiCore T239.3 P2-6; api->c64 and api->trx are gone).
# The driver table (api.md 6.17): DRV_<block>_<property>_* of c64_basic's TOML A, made by the SDK's descrec.py (GATEWARE: ../../build.sh passes the folder
# of the TOML A); every object waits for it.
GATEWARE ?= ../../gateware
DRV_TOOLS ?= $(SDK_TOOLS)
DRV_MAPS ?= $(SDK)/maps
drvtab.h: $(GATEWARE)/c64_basic.toml
	python3 $(DRV_TOOLS)/descrec.py drivers $< . --maps $(DRV_MAPS)
$(OBJS): drvtab.h
