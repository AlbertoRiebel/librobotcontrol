/**
 * @file pru_ai64.h
 * @brief Internal library access to the BeagleBone AI-64 ICSSG shared RAM.
 *
 * On the AI-64, the cape firmwares (servos, encoders 3 and 4, DSM, and GPS) communicate with the host over each
 * ICSSG's shared RAM instead of RPMsg. The layout of this memory is in rc_pru_layout.h (the same copy used by the firmwares).
 * It is accessed through UIO (/dev/rc_pru_icssg0 and /dev/rc_pru_icssg1, non-root if the user is in the group) or, as a
 * fallback, through /dev/mem (root only).
 */
#ifndef RC_PRU_AI64_H
#define RC_PRU_AI64_H
#include <stddef.h>
#include <stdint.h>
#include "rc_pru_layout.h"

/** 1 if this board is a BeagleBone AI-64, 0 otherwise. */
int rc_pru_ai64_is_board(void);

/** Maps both ICSSGs' shared RAM. May be called multiple times (reference-counted). Returns 0 or -1. */
int rc_pru_ai64_open(void);

/** Releases one reference; the last release unmaps the memory. */
void rc_pru_ai64_close(void);

/** Pointer to shared RAM for ICSSG 0 or 1 (NULL if not open). Use 32-bit accesses only. */
volatile uint32_t* rc_pru_ai64_shram(int icssg);

/** Index N of the /dev/gpiochipN whose label (as shown by gpiodetect) is exactly 'label', e.g. "600000.gpio" (main_gpio0), or -1.
 *  The gpiochip index depends on boot order, so it is looked up by label rather than hardcoded. */
int rc_pru_ai64_gpiochip_by_label(const char* label);

/** Same as above, with the path format and label reader passed as parameters (for testing). get_label fills the descriptor's label and returns 0. */
int rc_pru_ai64_gpiochip_find(const char* label, const char* path_fmt, int (*get_label)(int fd, char* out, size_t n));

/** Check that the corresponding firmware is running (its startup magic word); returns 0, or -1 with an error message. */
int rc_pru_ai64_servo_ready(void);
int rc_pru_ai64_encoder_ready(void);

#endif
