/**
 * robotics-cape-servos.fw   (ICSSG0 PRU1 core, remoteproc b038000.pru)
 *
 * Generates pulses for the cape's 8 servos/ESCs using the cycle counter as the time base (250 cycles = 1 us).
 * Two modes, selected via RC_SERVO_PERIOD_WORD (see include/rc_pru_layout.h):
 *   - Persistent PWM (default, 50 Hz): repeats each channel's pulse every frame until the host sets its width
 *     to 0. Same behavior as the Blue firmware, but timed in actual microseconds.
 *   - One-shot (period 0): one pulse per request.
 *
 * Outputs (from the overlay, bits of R30 = PRG0_PRU1_GPOn):
 *   channel 1..4 -> GPO8..GPO11 (P8_27..P8_30)    channel 5..6 -> GPO6..GPO7 (P8_39, P8_40)    channel 7..8 -> GPO4..GPO5 (P8_41, P8_42)
 *
 * Clock: the cycle counter stops at 17 s, so it is restarted periodically (rc_pru_clock.h).
 *
 * Precision: each pulse ends the first time a loop iteration sees that its deadline has passed, so the error is up to
 * one loop iteration (tens of cycles). In persistent PWM mode the loop is shorter because shared RAM is only checked
 * at the start of each frame.
 */
#define RC_PRU_CTRL_BASE 0x24000u
#include "rc_pru_hal.h"
#include "rc_pru_clock.h"
#ifndef RC_PRU_HOST_TEST
#include "resource_table_empty.h"
#endif

static const uint8_t servo_pin[RC_SERVO_CHANNELS] = {8, 9, 10, 11, 6, 7, 4, 5};

static uint32_t end_time[RC_SERVO_CHANNELS];
static uint32_t active;			/* bit i = channel i has a pulse in progress */
static uint32_t gpo;			/* shadow copy of the value written to R30 */
static uint32_t next_frame;		/* timestamp of the next frame (persistent PWM) */
static uint32_t frame_armed;	/* 1 if the frame timer is already running */
static uint32_t steps;
static struct rc_clock clk;

static inline void start_pulse(uint32_t i, uint32_t width)
{
	gpo |= 1u << servo_pin[i];
	HAL_GPO_WRITE(gpo);
	end_time[i] = HAL_CYCLES() + width * RC_PRU_CYCLES_PER_US;
	active |= 1u << i;
}

static void fw_init(void)
{
	uint32_t i;

	HAL_CTR_ENABLE();
	rc_clock_init(&clk);
	HAL_SHRAM[RC_SERVO_CLOCK_RESTARTS_WORD] = 0;
	for(i=0;i<RC_SERVO_CHANNELS;i++) HAL_SHRAM[RC_SERVO_WORD(i)] = 0;
	HAL_SHRAM[RC_SERVO_HEARTBEAT_WORD] = 0;
	HAL_SHRAM[RC_SERVO_PERIOD_WORD] = RC_SERVO_DEFAULT_PERIOD_US;
	active = 0;
	frame_armed = 0;
	steps = 0;
	gpo = 0;
	HAL_GPO_WRITE(gpo);
	HAL_SHRAM[RC_SERVO_MAGIC_WORD] = RC_SERVO_MAGIC;
}

static void fw_step(void)
{
	uint32_t i, now, width, period, shift;

	now = rc_clock_now(&clk, &shift);
	if(shift){		/* clock restarted: adjust saved timestamps */
		for(i=0;i<RC_SERVO_CHANNELS;i++) end_time[i] -= shift;
		next_frame -= shift;
		HAL_SHRAM[RC_SERVO_CLOCK_RESTARTS_WORD] = clk.restarts;
	}
	if(active){
#ifdef __GNUC__
#pragma GCC unroll 8
#endif
		for(i=0;i<RC_SERVO_CHANNELS;i++){
			if((active & (1u << i)) && HAL_TIME_REACHED(now, end_time[i])){
				gpo &= ~(1u << servo_pin[i]);
				HAL_GPO_WRITE(gpo);
				active &= ~(1u << i);
			}
		}
	}
	period = HAL_SHRAM[RC_SERVO_PERIOD_WORD];
	if(period == 0u){
		/* one-shot: each non-zero request triggers one pulse and is cleared when accepted */
		frame_armed = 0;
#ifdef __GNUC__
#pragma GCC unroll 8
#endif
		for(i=0;i<RC_SERVO_CHANNELS;i++){
			if(active & (1u << i)) continue;
			width = HAL_SHRAM[RC_SERVO_WORD(i)];
			if(width == 0u) continue;
			HAL_SHRAM[RC_SERVO_WORD(i)] = 0;			/* request accepted */
			if(width > RC_SERVO_MAX_US) continue;		/* invalid request: discard */
			start_pulse(i, width);
		}
	}
	else{
		/* persistent PWM: at the start of each frame, start the pulse for every channel with a valid width */
		if(period < RC_SERVO_MIN_PERIOD_US) period = RC_SERVO_MIN_PERIOD_US;
		if(period > RC_SERVO_MAX_PERIOD_US) period = RC_SERVO_MAX_PERIOD_US;
		if(!frame_armed){
			next_frame = now;				/* upon entering this mode, the first frame starts immediately */
			frame_armed = 1;
		}
		if(HAL_TIME_REACHED(now, next_frame)){
			next_frame += period * RC_PRU_CYCLES_PER_US;
			if(HAL_TIME_REACHED(now, next_frame)) next_frame = now + period * RC_PRU_CYCLES_PER_US;	/* fell behind (e.g., period was shortened): avoid bursts */
#ifdef __GNUC__
#pragma GCC unroll 8
#endif
			for(i=0;i<RC_SERVO_CHANNELS;i++){
				if(active & (1u << i)) continue;
				width = HAL_SHRAM[RC_SERVO_WORD(i)];
				if(width == 0u || width > RC_SERVO_MAX_US) continue;
				start_pulse(i, width);
			}
		}
	}
	steps++;
	if((steps & 0xFFu) == 0u) HAL_SHRAM[RC_SERVO_HEARTBEAT_WORD] = steps;
}

#ifndef RC_PRU_HOST_TEST
int main(void)
{
	fw_init();
	for(;;) fw_step();
	return 0;
}
#endif
