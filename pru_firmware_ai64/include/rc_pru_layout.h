/**
 * @file rc_pru_layout.h
 *
 * Shared RAM (SHRAM) layout for each AI-64 ICSSG, common to the PRU firmware and host code.
 *
 *   ICSSG0 (PRU0 and PRU1 cores):  physical SHRAM 0x0B010000, seen by the PRUs at 0x00010000
 *     PRU1 -> robotics-cape-servos.fw    (words 0..7, 32..33, 37..38)
 *     PRU0 -> robotics-cape-encoders.fw  (words 16..17, 34..36)
 *   ICSSG1 (PRU0 and PRU1 cores):  physical SHRAM 0x0B110000, seen by the PRUs at 0x00010000
 *     PRU0 -> robotics-cape-dsm.fw       (struct rc_pru_uart_shm at byte offset 0x0000)
 *     PRU1 -> robotics-cape-gps.fw       (struct rc_pru_uart_shm at byte offset 0x0800)
 *
 * All cores run at 250 MHz (measured on the AI-64).
 * Words are 32-bit. Everything is stored in PRU CPU byte order (little-endian).
 */
#ifndef RC_PRU_LAYOUT_H
#define RC_PRU_LAYOUT_H
#include <stdint.h>

/* IMPORTANT: the PRU cycle counter (CYCLE) does NOT wrap around: upon reaching 0xFFFFFFFF it stops and clears its own
 * enable bit (17.18 s at 250 MHz). Because of this, the firmwares do not use it as a free-running clock: they restart it
 * every 2^30 cycles (4.29 s) and adjust their saved timestamps (see rc_pru_clock.h). The "clock_restarts" counters below
 * track those restarts. */
#define RC_PRU_CLOCK_HZ		250000000u
#define RC_PRU_CYCLES_PER_US	250u

/* physical addresses of each ICSSG's shared RAM (for the host, via uio_pdrv_genirq) */
#define RC_ICSSG0_SHRAM_PHYS	0x0B010000u
#define RC_ICSSG1_SHRAM_PHYS	0x0B110000u
#define RC_SHRAM_SIZE		0x10000u

/* ---------------------------------------------------------------- ICSSG0: servos */
#define RC_SERVO_CHANNELS	8
/* Word (channel-1) = pulse width in MICROSECONDS (1 to RC_SERVO_MAX_US); 0 = channel off.
 * Two modes, selected by word RC_SERVO_PERIOD_WORD:
 *  - Persistent PWM (period > 0, default mode): the PRU repeats each channel's pulse at the start of every frame,
 *    every 'period' microseconds (20000 = 50 Hz by default), until the host sets the width to 0. Widths are not
 *    cleared. A width change takes effect on the next frame (never alters a pulse in progress). All channels
 *    start together at the beginning of the frame. Same behavior as the Blue firmware.
 *  - One-shot (period = 0): when the host writes a width, the PRU reads it, resets the word to 0, and generates a
 *    single pulse. If the word remains non-zero, the channel was busy. The host must repeat the pulse. Useful for
 *    testing and high-frequency short-pulse ESCs. */
#define RC_SERVO_WORD(ch)	(ch)
#define RC_SERVO_MAX_US		10000u
#define RC_SERVO_PERIOD_WORD	37	/* frame period in us (0 = one-shot); set to 20000 by firmware at startup */
#define RC_SERVO_DEFAULT_PERIOD_US	20000u
#define RC_SERVO_MIN_PERIOD_US	100u	/* a smaller non-zero period is clamped to this value */
#define RC_SERVO_MAX_PERIOD_US	1000000u	/* a larger period is clamped to this value */
#define RC_SERVO_CLOCK_RESTARTS_WORD	38	/* firmware clock restarts: increments once every ~4.3 s */
#define RC_SERVO_MAGIC_WORD	32	/* RC_SERVO_MAGIC once firmware has started */
#define RC_SERVO_HEARTBEAT_WORD	33	/* increments while firmware is running (every 256 iterations) */
#define RC_SERVO_MAGIC		0x31565253u	/* 'SRV1' */

/* ---------------------------------------------------------------- ICSSG0: encoders */
#define RC_ENC4_WORD		16	/* encoder 4 count (int32), same word used by the AM335x firmware */
#define RC_ENC3_WORD		17	/* encoder 3 count (int32) */
#define RC_ENC_MAGIC_WORD	34
#define RC_ENC_HEARTBEAT_WORD	35	/* increments while firmware is running (every 4096 iterations) */
#define RC_ENC_BAD_WORD		36	/* invalid transitions seen (missed edges) */
#define RC_ENC_MAGIC		0x31434E45u	/* 'ENC1' */
/* Convention: the count increments when A leads B (AB sequence: 00 -> 10 -> 11 -> 01 -> 00), like the original
 * firmware. The host can write a position into the word and the PRU continues counting from it. At startup the
 * firmware zeroes both counts (the original host uses this as confirmation that the PRU is alive). */

/* ---------------------------------------------------------------- ICSSG1: software UART */
#define RC_UART_RX_SIZE		512	/* 16-bit entries; power of 2 */
#define RC_UART_TX_SIZE		256	/* bytes; power of 2 */
#define RC_UART_RX_FIRST_AFTER_GAP	0x0100	/* flag in bit 8 of entry: first byte after a silence > gap_cycles */
#define RC_UART_RX_FRAMING_ERROR	0x0200	/* flag in bit 9: stop bit was not 1 (data may be garbage) */
#define RC_DSM_SHM_OFFSET	0x0000u
#define RC_GPS_SHM_OFFSET	0x0800u
#define RC_DSM_MAGIC		0x314D5344u	/* 'DSM1' */
#define RC_GPS_MAGIC		0x31535047u	/* 'GPS1' */

struct rc_pru_uart_shm {
 	uint32_t magic;			/* 0x00 identifies the firmware once it has started */
 	uint32_t heartbeat;		/* 0x04 increments while the firmware is running */
 	uint32_t bit_cycles;		/* 0x08 cycles per bit = 250e6/baud. The host may change it while the line is idle */
 	uint32_t gap_cycles;		/* 0x0C silence threshold that flags "first byte after gap" (0 = do not flag) */
 	uint32_t rx_head;		/* 0x10 count of entries written by the PRU (does not reset; index = head & (RX_SIZE-1)) */
 	uint32_t rx_tail;		/* 0x14 count of entries read by the host */
 	uint32_t tx_head;		/* 0x18 count of bytes written by the host */
 	uint32_t tx_tail;		/* 0x1C count of bytes sent by the PRU */
 	uint32_t rx_bytes;		/* 0x20 total bytes received */
 	uint32_t rx_framing_errors;	/* 0x24 */
 	uint32_t rx_overruns;		/* 0x28 bytes lost because the host did not read in time */
 	uint32_t tx_bytes;		/* 0x2C total bytes sent */
 	uint32_t clock_restarts;	/* 0x30 firmware clock restarts: increments once every ~4.3 s */
 	uint32_t reserved[3];		/* 0x34 */
 	uint16_t rx[RC_UART_RX_SIZE];	/* 0x40 bits 7:0 data, bits 9:8 flags */
 	uint8_t  tx[RC_UART_TX_SIZE];	/* 0x440 */
 };
 /* To read: n = rx_head - rx_tail; if n > 0, read rx[rx_tail & (RX_SIZE-1)] and then increment rx_tail.
  * To write: if tx_head - tx_tail < TX_SIZE, store in tx[tx_head & (TX_SIZE-1)] and then increment tx_head.
  * On the host, use memory barriers between reading the counter and accessing the data. */
#endif
