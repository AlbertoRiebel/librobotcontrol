/**
 * robotics-cape-encoders.fw   (ICSSG0 PRU0 core, remoteproc b034000.pru)
 *
 * Decodes the cape's quadrature encoders 3 and 4 in 4x mode (every edge of A or B counts) and stores their counts as
 * signed 32-bit integers in shared RAM. Encoders 1 and 2 use the SoC eQEP counters, not this firmware.
 *
 *   encoder 3: A = GPI16 (P8_12), B = GPI17 (P8_11)         word RC_ENC3_WORD
 *   encoder 4: A = GPI19 (P8_16), B = GPI18 (P8_15)         word RC_ENC4_WORD (same as the AM335x firmware)
 *
 * The count increments when A leads B. Impossible transitions (both channels change at once, meaning an edge was
 * missed) do not change the count and are tallied in RC_ENC_BAD_WORD. The host can write a position into the word
 * and the PRU continues counting from there.
 */
#define RC_PRU_CTRL_BASE 0x22000u
#include "rc_pru_hal.h"
#ifndef RC_PRU_HOST_TEST
#include "resource_table_empty.h"
#endif

/* index = (previous state << 2) | new state, where state = (A << 1) | B.
 * +1 for sequence 00 -> 10 -> 11 -> 01 -> 00 (A leads B), -1 in the reverse direction, 0 if unchanged or invalid */
static const int8_t qtab[16] = {
	 0, -1, +1,  0,
	+1,  0,  0, -1,
	-1,  0,  0, +1,
	 0, +1, -1,  0
};

static uint32_t prev3, prev4, steps;

static inline uint32_t state3(uint32_t g){ return (((g >> 16) & 1u) << 1) | ((g >> 17) & 1u); }
static inline uint32_t state4(uint32_t g){ return (((g >> 19) & 1u) << 1) | ((g >> 18) & 1u); }

static void fw_init(void)
{
	uint32_t g;

	HAL_SHRAM[RC_ENC3_WORD] = 0;
	HAL_SHRAM[RC_ENC4_WORD] = 0;
	HAL_SHRAM[RC_ENC_BAD_WORD] = 0;
	HAL_SHRAM[RC_ENC_HEARTBEAT_WORD] = 0;
	g = HAL_GPI();
	prev3 = state3(g);
	prev4 = state4(g);
	steps = 0;
	HAL_SHRAM[RC_ENC_MAGIC_WORD] = RC_ENC_MAGIC;
}

static void fw_step(void)
{
	uint32_t g, s;
	int32_t d;

	g = HAL_GPI();
	s = state3(g);
	if(s != prev3){
		d = qtab[(prev3 << 2) | s];
		if(d != 0) HAL_SHRAM[RC_ENC3_WORD] = HAL_SHRAM[RC_ENC3_WORD] + (uint32_t)d;
		else HAL_SHRAM[RC_ENC_BAD_WORD] = HAL_SHRAM[RC_ENC_BAD_WORD] + 1u;
		prev3 = s;
	}
	s = state4(g);
	if(s != prev4){
		d = qtab[(prev4 << 2) | s];
		if(d != 0) HAL_SHRAM[RC_ENC4_WORD] = HAL_SHRAM[RC_ENC4_WORD] + (uint32_t)d;
		else HAL_SHRAM[RC_ENC_BAD_WORD] = HAL_SHRAM[RC_ENC_BAD_WORD] + 1u;
		prev4 = s;
	}
	steps++;
	if((steps & 0xFFFu) == 0u) HAL_SHRAM[RC_ENC_HEARTBEAT_WORD] = steps;
}

#ifndef RC_PRU_HOST_TEST
int main(void)
{
	fw_init();
	for(;;) fw_step();
	return 0;
}
#endif
