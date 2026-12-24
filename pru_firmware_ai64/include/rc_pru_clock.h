/**
 * @file rc_pru_clock.h
 * Firmware clock based on the PRU cycle counter.
 *
 * The CYCLE counter does not wrap around: upon reaching 0xFFFFFFFF it stops and clears its own enable bit (17.18 s at 250 MHz;
 * verified on hardware and documented by TI). Firmware using it as a free-running clock freezes after 17 s: timers
 * stop expiring and, for example, an active servo pulse never ends.
 *
 * Solution: whenever the counter passes RC_CLOCK_RESTART_AT (2^30 cycles = 4.29 s) it is restarted, and the firmware subtracts
 * the counter's previous value from all saved timestamps (rc_clock_now returns that value in *shift). It is also restarted if
 * the counter stalls (the same value is read on consecutive iterations), in case it stopped for another reason.
 * Each restart loses a few cycles (tens of nanoseconds): negligible for servo pulses or UART bits.
 * Intervals measured with signed comparisons must be shorter than 2^31 cycles (8.6 s).
 */
#ifndef RC_PRU_CLOCK_H
#define RC_PRU_CLOCK_H
#include "rc_pru_hal.h"

#define RC_CLOCK_RESTART_AT	0x40000000u
#define RC_CLOCK_STUCK_STEPS	16u

struct rc_clock {
	uint32_t prev;		/* last reading */
	uint32_t same;		/* consecutive identical readings (counter is stalled) */
	uint32_t restarts;	/* number of restarts performed */
};

static inline void rc_clock_init(struct rc_clock *c)
{
	c->prev = HAL_CYCLES();
	c->same = 0;
	c->restarts = 0;
}

/* Returns the current timestamp. If the clock had to be restarted, *shift holds the counter value just before the restart and
 * the firmware must subtract it from all saved timestamps; otherwise *shift is 0. */
static inline uint32_t rc_clock_now(struct rc_clock *c, uint32_t *shift)
{
	uint32_t now = HAL_CYCLES();

	if(now == c->prev) c->same++;
	else c->same = 0;
	*shift = 0;
	if(now >= RC_CLOCK_RESTART_AT || c->same >= RC_CLOCK_STUCK_STEPS){
		*shift = now;
		HAL_CLOCK_RESTART();
		now = HAL_CYCLES();
		c->same = 0;
		c->restarts++;
	}
	c->prev = now;
	return now;
}
#endif
