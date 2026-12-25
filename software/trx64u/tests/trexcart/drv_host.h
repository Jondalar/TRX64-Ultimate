// The registers cart_base.c takes from the driver table (drvtab.h on the target), for the host test: the pins come from the cartridge model.
#include <stdint.h>
uint8_t model_pins(void);
#define DRV_u64_sys_cart_detect_RD()    model_pins()
#define DRV_c64_bus_bridge_RD()         0
#define DRV_c64_bus_internal_RD()       0
#define DRV_c64_bus_external_RD()       0
#define DRV_c64_dma_mode_memonly_RD()   0
#define DRV_c64_bus_bridge_WR(v)        ((void)(v))
#define DRV_c64_bus_internal_WR(v)      ((void)(v))
#define DRV_c64_bus_external_WR(v)      ((void)(v))
#define DRV_cart_regs_ADDR              0
#define DRV_cart_regs_mode_ADDR         0
