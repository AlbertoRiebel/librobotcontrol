/**
 * @file rc_pru_hal.h
 * PRU hardware access: cycle counter, pins, and shared RAM. On the board these map to real registers; when
 * RC_PRU_HOST_TEST is defined they are replaced by a PC simulator (see tests/).
 * Each firmware defines RC_PRU_CTRL_BASE before including this file: 0x22000 for PRU0 and 0x24000 for PRU1.
 */
#ifndef RC_PRU_HAL_H
#define RC_PRU_HAL_H
#include <stdint.h>
#include "rc_pru_layout.h"

#ifdef RC_PRU_HOST_TEST
extern uint32_t sim_cycles(void);
extern uint32_t sim_gpi(void);
extern void sim_gpo(uint32_t value);
extern volatile uint32_t sim_shram[RC_SHRAM_SIZE/4];
#define HAL_CYCLES()		sim_cycles()
#define HAL_GPI()		sim_gpi()
#define HAL_GPO_WRITE(v)	sim_gpo(v)
#define HAL_SHRAM		(sim_shram)
#define HAL_CTR_ENABLE()	do{}while(0)
extern void sim_clock_restart(void);
#define HAL_CLOCK_RESTART()	sim_clock_restart()
#else
#ifdef __TI_COMPILER_VERSION__
volatile register uint32_t __R30;
volatile register uint32_t __R31;
#else
#include <pru/io.h>		/* on GCC 12 or newer, __R30 and __R31 are provided by the compiler */
#endif
#ifndef RC_PRU_CTRL_BASE
#error "define RC_PRU_CTRL_BASE (0x22000 for PRU0, 0x24000 for PRU1) before including rc_pru_hal.h"
#endif
#define HAL_CYCLES()		(*(volatile uint32_t *)(RC_PRU_CTRL_BASE + 0x0C))
#define HAL_GPI()		(__R31)
#define HAL_GPO_WRITE(v)	(__R30 = (v))
#define HAL_SHRAM		((volatile uint32_t *)0x00010000)
/* the kernel does not enable the cycle counter: enable it manually (CONTROL bit 3) */
#define HAL_CTR_ENABLE()	(*(volatile uint32_t *)(RC_PRU_CTRL_BASE) |= (1u << 3))
/* restart the counter: stop it, zero it while stopped, and re-enable it */
#define HAL_CLOCK_RESTART()	do{ \
	(*(volatile uint32_t *)(RC_PRU_CTRL_BASE)) &= ~(1u << 3); \
	(*(volatile uint32_t *)(RC_PRU_CTRL_BASE + 0x0C)) = 0; \
	(*(volatile uint32_t *)(RC_PRU_CTRL_BASE)) |= (1u << 3); }while(0)
#endif

/* 32-bit wrap-safe time comparison: true if 'now' has reached or passed 't' */
#define HAL_TIME_REACHED(now, t)	((int32_t)((uint32_t)(now) - (uint32_t)(t)) >= 0)
#endif
