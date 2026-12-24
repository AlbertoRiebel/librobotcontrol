/**
 * robotics-cape-dsm.fw   (ICSSG1 PRU0 core, remoteproc b134000.pru)
 *
 * Software serial receiver for the cape's DSM2/DSMX satellite: 115200 baud, 8N1, non-inverted, on
 * GPI0 (P9_11). Bytes reach the host through a circular buffer in ICSSG1 shared RAM
 * (struct rc_pru_uart_shm at byte offset RC_DSM_SHM_OFFSET). The first byte after a silence longer than 3 ms
 * carries the RC_UART_RX_FIRST_AFTER_GAP flag: DSM frames are 16 bytes every 11 or 22 ms, so the host knows
 * where each frame starts without measuring timing.
 * The host can modify bit_cycles and gap_cycles in the struct (for example, for a different satellite).
 */
#define RC_PRU_CTRL_BASE 0x22000u
#include "rc_soft_uart.h"
#include "rc_pru_clock.h"
#ifndef RC_PRU_HOST_TEST
#include "resource_table_empty.h"
#endif

#define DSM_RX_BIT		0u
#define DSM_BIT_CYCLES		2170u		/* 250e6 / 115200 */
#define DSM_GAP_CYCLES		750000u		/* 3 ms */
#define UART_SHM		((volatile struct rc_pru_uart_shm *)((uintptr_t)HAL_SHRAM + RC_DSM_SHM_OFFSET))

static struct rc_rx rx;
static struct rc_clock clk;
static uint32_t steps;

static void fw_init(void)
{
	volatile uint32_t *p = (volatile uint32_t *)UART_SHM;
	volatile struct rc_pru_uart_shm *u = UART_SHM;
	uint32_t i;

	HAL_CTR_ENABLE();
	for(i=0;i<sizeof(struct rc_pru_uart_shm)/4u;i++) p[i] = 0;
	u->bit_cycles = DSM_BIT_CYCLES;
	u->gap_cycles = DSM_GAP_CYCLES;
	rc_clock_init(&clk);
	rx_init(&rx, HAL_CYCLES(), DSM_GAP_CYCLES);
	steps = 0;
	u->magic = RC_DSM_MAGIC;
}

static void fw_step(void)
{
	uint32_t shift, now = rc_clock_now(&clk, &shift);

	if(shift){
		rx_rebase(&rx, shift, now, UART_SHM->gap_cycles);
		UART_SHM->clock_restarts = clk.restarts;
	}
	rx_step(&rx, UART_SHM, now, (HAL_GPI() >> DSM_RX_BIT) & 1u);
	steps++;
	if((steps & 0xFFFu) == 0u) UART_SHM->heartbeat = steps;
}

#ifndef RC_PRU_HOST_TEST
int main(void)
{
	fw_init();
	for(;;) fw_step();
	return 0;
}
#endif
