/**
 * @file encoder_pru.c
 * @brief PRU encoder reading via RPMsg for kernel 5.10
 *
 * Replaces shared memory access with RPMsg communication
 * through /dev/rpmsg_pru30.
 *
 * Protocol (matches pru_firmware/src/main_pru0.c):
 *   - Read:  write a single byte 'r', then read back a 4-byte int32
 *            with the current tick count.
 *   - Write: write 5 bytes: 'w' followed by the new int32_t count
 *            value (little-endian). No response is sent back.
 *            Previously this only sent the single 'w' byte with no
 *            actual value, so the PRU had no way to know what to
 *            reset the count to - fixed as part of the kernel 5.10
 *            port so rc_encoder_pru_write() actually works, matching
 *            rc_encoder_eqep_write()'s behavior for the other 3
 *            channels.
 *
 * rc_encoder_pru_init() now also resets the count to 0 automatically
 * (via rc_encoder_pru_write(0)) every time it's called, matching
 * rc_encoder_eqep_init()'s behavior for channels 1-3. Without this,
 * channel 4 kept accumulating continuously from PRU boot regardless
 * of how many times a calling program started/stopped - confirmed by
 * testing on real hardware.
 */
#include <stdio.h>
#include <stdint.h>
#include <string.h> // for memcpy
#include <unistd.h>
#include <fcntl.h>
#include <rc/time.h>
#include <rc/encoder_pru.h>
#include <rc/model.h>
#include "pru_ai64.h"
#define RPMSG_PRU0  "/dev/rpmsg_pru30"
static int pru_fd    = -1;
static int init_flag = 0;

/* ------------------------------------------------------------------ BeagleBone AI-64
 * The AI-64 has TWO PRU encoders, channels 3 and 4 (channels 1 and 2 use the SoC eQEP counters). The
 * robotics-cape-encoders.fw firmware stores the counts as 32-bit integers in shared RAM (words RC_ENC3_WORD and
 * RC_ENC4_WORD), and the host reads and writes them directly without RPMsg. The existing rc_encoder_pru_*() functions
 * operate on channel 4; the rc_encoder_pru_channel_*() functions select the channel. The Blue code continues unchanged below.
 */
static volatile uint32_t* ai64_shram = NULL;
static int ai64_ch_init[2] = {0, 0};	/* channels 3 and 4 */

static int __ai64_word(int ch)
{
        if(ch == 3) return RC_ENC3_WORD;
        if(ch == 4) return RC_ENC4_WORD;
        return -1;
}

static int __ai64_channel_init(int ch)
{
        if(__ai64_word(ch) < 0){
                fprintf(stderr, "ERROR: rc_encoder_pru_channel_init, channel must be 3 or 4\n");
                return -1;
        }
        if(ai64_ch_init[ch - 3]) return 0;
        if(rc_pru_ai64_open() == -1) return -1;
        if(rc_pru_ai64_encoder_ready() == -1){
                rc_pru_ai64_close();
                return -1;
        }
        ai64_shram = rc_pru_ai64_shram(0);
        ai64_shram[__ai64_word(ch)] = 0;       /* same as rc_encoder_eqep_init(): each init starts the count at 0 */
        ai64_ch_init[ch - 3] = 1;
        return 0;
}

static void __ai64_channel_cleanup(int ch)
{
        if(__ai64_word(ch) < 0 || !ai64_ch_init[ch - 3]) return;
        ai64_ch_init[ch - 3] = 0;
        rc_pru_ai64_close();
        if(!ai64_ch_init[0] && !ai64_ch_init[1]) ai64_shram = NULL;
}

static int __ai64_channel_read(int ch)
{
        if(__ai64_word(ch) < 0 || !ai64_ch_init[ch - 3]) return -1;
        return (int)(int32_t)ai64_shram[__ai64_word(ch)];
}

static int __ai64_channel_write(int ch, int pos)
{
        if(__ai64_word(ch) < 0 || !ai64_ch_init[ch - 3]) return -1;
        ai64_shram[__ai64_word(ch)] = (uint32_t)(int32_t)pos;
        return 0;
}
int rc_encoder_pru_init(void)
{
        if(rc_pru_ai64_is_board()) return __ai64_channel_init(4);
        pru_fd = open(RPMSG_PRU0, O_RDWR);
        if(pru_fd < 0){
                fprintf(stderr, "ERROR: Couldn't open %s\n", RPMSG_PRU0);
                init_flag = 0;
                return -1;
        }
        init_flag = 1;

        /* Reset the PRU's internal tick count to 0 on every init(),
         * matching rc_encoder_eqep_init()'s behavior for channels
         * 1-3 (which explicitly zero their hardware counter each
         * time they're initialized). Without this, channel 4's
         * count keeps accumulating continuously from PRU boot
         * regardless of how many times a program starts/stops,
         * unlike the other three channels - confirmed by testing on
         * real hardware during the kernel 5.10 port. */
        if(rc_encoder_pru_write(0) < 0){
                fprintf(stderr, "WARNING: rc_encoder_pru_init, couldn't reset PRU counter to 0\n");
                /* not fatal - the RPMsg link itself is open and
                 * usable, it just starts from whatever count the
                 * PRU already had accumulated */
        }

        return 0;
}
void rc_encoder_pru_cleanup(void)
{
        if(rc_pru_ai64_is_board()){ __ai64_channel_cleanup(4); return; }
        if(pru_fd >= 0) close(pru_fd);
        init_flag = 0;
}
int rc_encoder_pru_read(void)
{
        if(rc_pru_ai64_is_board()) return __ai64_channel_read(4);
        if(pru_fd < 0 || init_flag == 0) return -1;
        int32_t ticks = 0;
        if(write(pru_fd, "r", 1) < 0) return -1;
        if(read(pru_fd, &ticks, sizeof(int32_t)) == sizeof(int32_t))
                return (int)ticks;
        return -1;
}
int rc_encoder_pru_write(int pos)
{
        if(rc_pru_ai64_is_board()) return __ai64_channel_write(4, pos);
        if(pru_fd < 0 || init_flag == 0) return -1;
        uint8_t msg[5];
        int32_t val = (int32_t)pos;
        msg[0] = 'w';
        memcpy(&msg[1], &val, sizeof(int32_t));
        if(write(pru_fd, msg, sizeof(msg)) < 0) return -1;
        return 0;
}

/* ------------------------------------------------------------------ channels 3 and 4 (AI-64) */
/* On all other boards only channel 4 exists, and these functions wrap it. */
int rc_encoder_pru_channel_init(int ch)
{
        if(rc_pru_ai64_is_board()) return __ai64_channel_init(ch);
        if(ch == 4) return rc_encoder_pru_init();
        fprintf(stderr, "ERROR: rc_encoder_pru_channel_init, only channel 4 is available over PRU on this board\n");
        return -1;
}

void rc_encoder_pru_channel_cleanup(int ch)
{
        if(rc_pru_ai64_is_board()){ __ai64_channel_cleanup(ch); return; }
        if(ch == 4) rc_encoder_pru_cleanup();
}

int rc_encoder_pru_channel_read(int ch)
{
        if(rc_pru_ai64_is_board()) return __ai64_channel_read(ch);
        if(ch == 4) return rc_encoder_pru_read();
        return -1;
}

int rc_encoder_pru_channel_write(int ch, int pos)
{
        if(rc_pru_ai64_is_board()) return __ai64_channel_write(ch, pos);
        if(ch == 4) return rc_encoder_pru_write(pos);
        return -1;
}
