/**
 * @file rc_soft_uart.h
 * Software 8N1 UART for a PRU. Each call to *_step() must run much more often than one bit period
 * (at 115200 baud a bit is 2170 cycles; one loop iteration takes tens of cycles).
 * All timing is measured with the cycle counter (with 32-bit wrap), not by counting instructions.
 */
#ifndef RC_SOFT_UART_H
#define RC_SOFT_UART_H
#include <stdint.h>
#include "rc_pru_hal.h"

/* ------------------------------------------------------------------------------------ receiver */
struct rc_rx {
	uint32_t state;		/* 0 idle, 1 verifying start bit, 2 receiving data, 3 waiting for line to go high */
	uint32_t next;		/* timestamp of next sample */
	uint32_t bit;		/* cycles per bit for the current word */
	uint32_t nbits;		/* data bits received so far */
	uint32_t shift;		/* byte being assembled */
	uint32_t flags;		/* flags for the current entry */
	uint32_t last_end;	/* timestamp of the end of the last byte (for gap detection) */
};

static inline void rx_init(struct rc_rx *r, uint32_t now, uint32_t gap)
{
	r->state = 0;
	r->last_end = now - gap - 1u;	/* first byte counts as first after a gap */
}

/* After a clock restart (rc_clock_now returned shift != 0): adjust saved timestamps. gap = u->gap_cycles. If the silence is already
 * longer than gap, clamp it to "gap + 1" so it keeps counting as a long silence without the signed subtraction wrapping around. */
static inline void rx_rebase(struct rc_rx *r, uint32_t shift, uint32_t now, uint32_t gap)
{
	r->next -= shift;
	r->last_end -= shift;
	if(gap && HAL_TIME_REACHED(now, r->last_end + gap + 1u)) r->last_end = now - gap - 1u;
}

/* pin_level: 1 if the line is high. Returns 1 if a byte was stored during this call. */
static inline uint32_t rx_step(struct rc_rx *r, volatile struct rc_pru_uart_shm *u, uint32_t now, uint32_t pin_level)
{
	uint32_t head, entry;

	switch(r->state){
	case 0:
		if(!pin_level){						/* falling edge: start bit */
			r->bit = u->bit_cycles;
			r->next = now + (r->bit >> 1);	/* verify at mid-start bit that it is still low */
			r->flags = (u->gap_cycles && !HAL_TIME_REACHED(r->last_end + u->gap_cycles, now))
					? RC_UART_RX_FIRST_AFTER_GAP : 0;
			r->state = 1;
		}
		return 0;
	case 1:
		if(!HAL_TIME_REACHED(now, r->next)) return 0;
		if(pin_level){ r->state = 0; return 0; }	/* noise glitch, not a start bit */
		r->next += r->bit;							/* center of the first data bit */
		r->nbits = 0;
		r->shift = 0;
		r->state = 2;
		return 0;
	case 2:
		if(!HAL_TIME_REACHED(now, r->next)) return 0;
		if(r->nbits < 8u){			/* data bits, LSB first */
			r->shift |= pin_level << r->nbits;
			r->nbits++;
			r->next += r->bit;
			return 0;
		}
		/* stop bit */
		if(!pin_level) r->flags |= RC_UART_RX_FRAMING_ERROR;
		entry = (r->shift & 0xFFu) | r->flags;
		head = u->rx_head;
		if((uint32_t)(head - u->rx_tail) >= RC_UART_RX_SIZE){
			u->rx_overruns++;		/* host did not read in time: this byte is dropped */
		}
		else{
			u->rx[head & (RC_UART_RX_SIZE - 1u)] = (uint16_t)entry;
			u->rx_head = head + 1u;
			u->rx_bytes++;
		}
		if(r->flags & RC_UART_RX_FRAMING_ERROR){
			u->rx_framing_errors++;
			r->state = 3;			/* wait for the line to return high */
		}
		else r->state = 0;
		r->last_end = now;
		return 1;
	default:					/* 3 */
		if(pin_level) r->state = 0;
		return 0;
	}
}

/* ------------------------------------------------------------------------------------ transmitter */
struct rc_tx {
	uint32_t active;	/* 1 while sending a byte */
	uint32_t next;		/* timestamp of next bit transition */
	uint32_t bit;		/* cycles per bit */
	uint32_t frame;		/* remaining bits to shift out: start, 8 data, stop (bit 0 is next) */
	uint32_t nbits;		/* remaining bit count */
};

static inline void tx_rebase(struct rc_tx *t, uint32_t shift)
{
	t->next -= shift;
}

/* Returns 0 if no change, 1 if the output must switch to 'out' (returned in *out). Idle line is high. */
static inline uint32_t tx_step(struct rc_tx *t, volatile struct rc_pru_uart_shm *u, uint32_t now, uint32_t *out)
{
	uint32_t tail, byte;

	if(!t->active){
		tail = u->tx_tail;
		if(u->tx_head == tail) return 0;
		byte = u->tx[tail & (RC_UART_TX_SIZE - 1u)];
		u->tx_tail = tail + 1u;
		u->tx_bytes++;
		t->bit = u->bit_cycles;
		t->frame = (1u << 9) | (byte << 1);	/* bit 0 = start (0), bits 1..8 = data, bit 9 = stop (1) */
		t->nbits = 10;
		t->active = 1;
		*out = t->frame & 1u;			/* start bit: pull output low now */
		t->frame >>= 1;
		t->nbits--;
		t->next = now + t->bit;
		return 1;
	}
	if(!HAL_TIME_REACHED(now, t->next)) return 0;
	t->next += t->bit;
	if(t->nbits){
		*out = t->frame & 1u;
		t->frame >>= 1;
		t->nbits--;
		return 1;
	}
	t->active = 0;					/* stop bit finished */
	return 0;
}
#endif
