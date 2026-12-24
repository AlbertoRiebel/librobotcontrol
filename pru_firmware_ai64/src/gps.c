/**
 * robotics-cape-gps.fw   (ICSSG1 PRU1 core, remoteproc b138000.pru)
 *
 * Full-duplex 8N1 software UART for the cape's GPS:  TX = GPO18 (P9_21)   RX = GPI17 (P9_22).
 * Bytes pass through circular buffers in ICSSG1 shared RAM (struct rc_pru_uart_shm at byte offset
 * RC_GPS_SHM_OFFSET). Default speed is 9600 baud; the host can change it by writing bit_cycles
 * (250e6 / baud) while the line is idle. At speeds up to 115200 baud, the loop timing error is
 * small relative to one bit period.
 */
#define RC_PRU_CTRL_BASE 0x24000u
#include "rc_soft_uart.h"
#include "rc_pru_clock.h"
#ifndef RC_PRU_HOST_TEST
#include "resource_table_empty.h"
#endif

#define GPS_RX_BIT		17u
#define GPS_TX_MASK		(1u << 18)
#define GPS_BIT_CYCLES		26042u		/* 250e6 / 9600 */
#define UART_SHM		((volatile struct rc_pru_uart_shm *)((uintptr_t)HAL_SHRAM + RC_GPS_SHM_OFFSET))

static struct rc_rx rx;
static struct rc_tx tx;
static struct rc_clock clk;
static uint32_t gpo;
static uint32_t steps;

static void fw_init(void)
{
	volatile uint32_t *p = (volatile uint32_t *)UART_SHM;
	volatile struct rc_pru_uart_shm *u = UART_SHM;
	uint32_t i;

	HAL_CTR_ENABLE();
	for(i=0;i<sizeof(struct rc_pru_uart_shm)/4u;i++) p[i] = 0;
	u->bit_cycles = GPS_BIT_CYCLES;
	u->gap_cycles = 0;			/* gaps are not flagged */
	gpo = GPS_TX_MASK;			/* idle line is high */
	HAL_GPO_WRITE(gpo);
	rc_clock_init(&clk);
	rx_init(&rx, HAL_CYCLES(), 0);
	tx.active = 0;
	steps = 0;
	u->magic = RC_GPS_MAGIC;
}

static void fw_step(void)
{
	uint32_t shift, now = rc_clock_now(&clk, &shift);
	uint32_t g = HAL_GPI();
	uint32_t out;

	if(shift){
		rx_rebase(&rx, shift, now, UART_SHM->gap_cycles);
		tx_rebase(&tx, shift);
		UART_SHM->clock_restarts = clk.restarts;
	}

	rx_step(&rx, UART_SHM, now, (g >> GPS_RX_BIT) & 1u);
	if(tx_step(&tx, UART_SHM, now, &out)){
		gpo = out ? (gpo | GPS_TX_MASK) : (gpo & ~GPS_TX_MASK);
		HAL_GPO_WRITE(gpo);
	}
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
