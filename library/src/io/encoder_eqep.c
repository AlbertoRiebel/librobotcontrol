/**
 * @file encoder_eqep.c
 *
 * @author     James Strawson
 * @date       1/29/2018
 *
 * --- Port to kernel 5.10 (BeagleBone Blue, Debian 11) ---
 *
 * rc_encoder_eqep_init() now also configures the 'ceiling' attribute
 * of each channel. The kernel 5.10 ti-eqep driver (Linux 'counter'
 * subsystem ABI) leaves 'ceiling' at 0 by default, unlike whatever
 * the kernel 4.14 driver did internally. With ceiling=0 the hardware
 * position register never accumulates past a single step, so every
 * channel would silently read back 0 forever without this fix -
 * confirmed on real hardware across all three channels (eqep0/1/2)
 * during the 5.10 port.
 *
 * The per-channel setup was factored into init_channel() so the
 * disable -> ceiling -> zero -> enable sequence lives in exactly one
 * place instead of being tripled (which is how the original file was
 * structured, and how a copy-paste bug had crept into channel 2's
 * comment in the upstream source).
 */

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h> // for atoi
#include <string.h> // for strlen
#include <errno.h>
#include <fcntl.h> // for open
#include <dirent.h> // for opendir (lookup of AI-64 counters)
#include <unistd.h> // for close, write

#include <rc/model.h>
#include <rc/encoder_eqep.h>

// preposessor macros
#define unlikely(x)     __builtin_expect (!!(x), 0)

#define MAX_BUF 64

#define EQEP_BASE0 "/sys/bus/platform/devices/48300000.epwmss/48300180.counter/counter0"
#define EQEP_BASE1 "/sys/bus/platform/devices/48302000.epwmss/48302180.counter/counter1"
#define EQEP_BASE2 "/sys/bus/platform/devices/48304000.epwmss/48304180.counter/counter2"

/*
 * Max value for the 'ceiling' attribute (32-bit unsigned register on
 * the AM335x eQEP hardware). Setting it this high means the counter
 * will not wrap around during any realistic amount of encoder use,
 * matching how the old kernel 4.14 driver behaved (no user-visible
 * ceiling concept at all - the raw 32-bit register just counted).
 */
#define EQEP_CEILING_STR "4294967295"

static int fd[3]; //store file descriptors for 3 position files
static int init_flag = 0; // boolean to check if mem mapped


/**
 * Opens a single sysfs attribute file, writes one string to it, and
 * closes it again. Used for the one-shot writes (enable, ceiling)
 * that don't need to stay open, unlike the 'count' fd which is kept
 * open for the lifetime of the driver so rc_encoder_eqep_read/write
 * can lseek+read/write it repeatedly without re-opening each time.
 *
 * Returns 0 on success, -1 on failure (message already printed).
 */
static int write_sysfs_attr(const char* path, const char* value)
{
        int attr_fd = open(path, O_WRONLY);
        if(unlikely(attr_fd<0)){
                fprintf(stderr, "ERROR in rc_encoder_eqep_init, failed to open %s\n", path);
                perror("  reason");
                fprintf(stderr, "Perhaps kernel or device tree is too old\n");
                return -1;
        }
        if(unlikely(write(attr_fd, value, strlen(value))==-1)){
                fprintf(stderr, "ERROR in rc_encoder_eqep_init, failed to write '%s' to %s\n", value, path);
                perror("  reason");
                close(attr_fd);
                return -1;
        }
        close(attr_fd);
        return 0;
}


/**
 * Configures one eQEP channel: disable, set ceiling to max, zero the
 * position, then re-enable. Returns an open fd to that channel's
 * 'count' attribute (left open for the caller to store in fd[]), or
 * -1 on any error.
 *
 * base_path is one of EQEP_BASE0/1/2.
 */
static int init_channel(const char* base_path)
{
        char path[256];
        int count_fd;

        // disable first so ceiling/count changes apply to a channel
        // that isn't actively latching hardware transitions mid-write
        snprintf(path, sizeof(path), "%s/count0/enable", base_path);
        if(unlikely(write_sysfs_attr(path, "0")==-1)) return -1;

        // this is the actual fix: without raising ceiling above 0,
        // the position never accumulates past a single step
        snprintf(path, sizeof(path), "%s/count0/ceiling", base_path);
        if(unlikely(write_sysfs_attr(path, EQEP_CEILING_STR)==-1)) return -1;

        snprintf(path, sizeof(path), "%s/count0/count", base_path);
        count_fd = open(path, O_RDWR);
        if(unlikely(count_fd<0)){
                fprintf(stderr, "ERROR in rc_encoder_eqep_init, failed to open %s\n", path);
                perror("  reason");
                fprintf(stderr, "Perhaps kernel or device tree is too old\n");
                return -1;
        }
        if(unlikely(write(count_fd,"0",2)==-1)){
                perror("ERROR in rc_encoder_eqep_init, failed to zero out position");
                close(count_fd);
                return -1;
        }

        snprintf(path, sizeof(path), "%s/count0/enable", base_path);
        if(unlikely(write_sysfs_attr(path, "1")==-1)){
                close(count_fd);
                return -1;
        }

        return count_fd;
}


/* ------------------------------------------------------------------ BeagleBone AI-64
 * The AI-64 has TWO eQEP counters, encoders 1 and 2 (encoders 3 and 4 are counted by the PRUs, see encoder_pru.c). They are managed by the
 * kernel counter subsystem's ti-eqep driver: they show up as /sys/bus/counter/devices/counterN with the same attributes as on the Blue
 * (count0/enable, count0/ceiling, count0/count). The index N can change across boots, so the counter is looked up by its 'name'
 * attribute, which the driver sets to the device name (from the overlay node):
 *    encoder 1 = eQEP0 = 3200000.counter  (P9_42 A, P9_27 B)       encoder 2 = eQEP1 = 3210000.counter  (P8_35 A, P8_33 B)
 * The Blue code continues unchanged below. 
 */
#ifndef RC_EQEP_SYSFS_DIR
#define RC_EQEP_SYSFS_DIR	"/sys/bus/counter/devices"
#endif
#define AI64_EQEP0_NAME		"3200000.counter"
#define AI64_EQEP1_NAME		"3210000.counter"

static int ai64_fd_open[2] = {0, 0};

/* finds the counter whose 'name' attribute matches 'name'; writes its path to out. Returns 0 if found, -1 otherwise */
static int __ai64_find_counter(const char* name, char* out, size_t outlen)
{
        DIR* d = opendir(RC_EQEP_SYSFS_DIR);
        struct dirent* ent;
        char path[320], buf[64];
        int nfd;
        ssize_t n;

        if(d == NULL) return -1;
        while((ent = readdir(d)) != NULL){
                if(strncmp(ent->d_name, "counter", 7) != 0) continue;
                snprintf(path, sizeof(path), "%s/%s/name", RC_EQEP_SYSFS_DIR, ent->d_name);
                nfd = open(path, O_RDONLY);
                if(nfd < 0) continue;
                n = read(nfd, buf, sizeof(buf) - 1);
                close(nfd);
                if(n <= 0) continue;
                buf[n] = '\0';
                while(n > 0 && (buf[n-1] == '\n' || buf[n-1] == '\r' || buf[n-1] == ' ')) buf[--n] = '\0';
                if(strcmp(buf, name) == 0){
                        snprintf(out, outlen, "%s/%.32s", RC_EQEP_SYSFS_DIR, ent->d_name);
                        closedir(d);
                        return 0;
                }
        }
        closedir(d);
        return -1;
}

static int __ai64_eqep_cleanup(void)
{
        int i;
        for(i=0;i<2;i++){
                if(ai64_fd_open[i]) close(fd[i]);
                ai64_fd_open[i] = 0;
        }
        init_flag = 0;
        return 0;
}

static int __ai64_eqep_init(void)
{
        static const char* const names[2] = {AI64_EQEP0_NAME, AI64_EQEP1_NAME};
		char base[200]; /* init_channel appends up to 16 characters and builds 256-byte paths */
        int i;

        if(init_flag) return 0;
        for(i=0;i<2;i++){
                if(__ai64_find_counter(names[i], base, sizeof(base)) == -1){
                        fprintf(stderr, "ERROR in rc_encoder_eqep_init, counter %s (encoder %d) not found in %s\n", names[i], i + 1, RC_EQEP_SYSFS_DIR);
                        fprintf(stderr, "Check that the cape overlay is loaded and that the ti-eqep driver probed successfully (dmesg | grep -i eqep)\n");
                        __ai64_eqep_cleanup();
                        return -1;
                }
                fd[i] = init_channel(base);
                if(unlikely(fd[i] < 0)){
                        __ai64_eqep_cleanup();
                        return -1;
                }
                ai64_fd_open[i] = 1;
        }
        init_flag = 1;
        return 0;
}

int rc_encoder_eqep_init(void)
{
        if(rc_model()==MODEL_BB_AI64) return __ai64_eqep_init();
        if(init_flag) return 0;

        fd[0] = init_channel(EQEP_BASE0);
        if(unlikely(fd[0]<0)) return -1;

        // channel 2 (eqep1) - skipped on the Pocket, which lacks this unit
        if(rc_model()!=MODEL_BB_POCKET){
                fd[1] = init_channel(EQEP_BASE1);
                if(unlikely(fd[1]<0)) return -1;
        }

        fd[2] = init_channel(EQEP_BASE2);
        if(unlikely(fd[2]<0)) return -1;

        init_flag = 1;
        return 0;
}

int rc_encoder_eqep_cleanup(void)
{
        if(rc_model()==MODEL_BB_AI64) return __ai64_eqep_cleanup();
        int i;
        for(i=0;i<3;i++){
                close(fd[i]);
        }
        init_flag = 0;
        return 0;
}


int rc_encoder_eqep_read(int ch)
{
        char buf[12];

        //sanity checks
        if(unlikely(rc_model()==MODEL_BB_AI64 && (ch<1 || ch>2))){
                fprintf(stderr,"ERROR in rc_encoder_eqep_read, on the AI-64 channels 1-2 are eQEP and channels 3-4 are counted by the PRU\n");
                return -1;
        }
        if(unlikely(!init_flag)){
                fprintf(stderr,"ERROR in rc_encoder_eqep_read, please initialize with rc_encoder_eqep_init() first\n");
                return -1;
        }
        if(unlikely(ch==4)){
                fprintf(stderr,"ERROR in rc_encoder_eqep_read, channel 4 is read by the PRU, use rc_encoder_pru_read instead\n");
                return -1;
        }
        if(unlikely(ch<1 || ch>3)){
                fprintf(stderr,"ERROR: in rc_encoder_eqep_read, encoder channel must be between 1 & 3 inclusive\n");
                return -1;
        }
        if(rc_model()==MODEL_BB_AI64){
                /* the count attribute is an UNSIGNED integer (the 32-bit eQEP register): a negative count is read back as a large number
                 * (for example, -5 is 4294967291). Cast it to a signed 32-bit integer. */
                ssize_t nread;
                if(unlikely(lseek(fd[ch-1],0,SEEK_SET)<0)){
                        perror("ERROR: in rc_encoder_eqep_read, failed to seek to beginning of fd");
                        return -1;
                }
                nread = read(fd[ch-1], buf, sizeof(buf) - 1);
                if(unlikely(nread<0)){
                        perror("ERROR in rc_encoder_eqep_read, can't read position fd");
                        return -1;
                }
                buf[nread] = '\0';
                return (int)(int32_t)(uint32_t)strtoul(buf, NULL, 10);
        }
        // seek to beginning of file and read
        if(unlikely(lseek(fd[ch-1],0,SEEK_SET)<0)){
                perror("ERROR: in rc_encoder_eqep_read, failed to seek to beginning of fd");
                return -1;
        }
        if(unlikely(read(fd[ch-1], buf, sizeof(buf))==-1)){
                perror("ERROR in rc_encoder_eqep_read, can't read position fd");
                return -1;
        }
        return atoi(buf);
}



int rc_encoder_eqep_write(int ch, int pos)
{
        char buf[12];
        //sanity checks
        if(unlikely(rc_model()==MODEL_BB_AI64 && (ch<1 || ch>2))){
                fprintf(stderr,"ERROR in rc_encoder_eqep_write, on the AI-64 channels 1-2 are eQEP and channels 3-4 are counted by the PRU\n");
                return -1;
        }
        if(unlikely(!init_flag)){
                fprintf(stderr,"ERROR in rc_encoder_eqep_write, please initialize with rc_encoder_eqep_init() first\n");
                return -1;
        }
        if(unlikely(ch==4)){
                fprintf(stderr,"ERROR in rc_encoder_eqep_write, channel 4 is read by the PRU, use rc_encoder_pru_write instead\n");
                return -1;
        }
        if(unlikely(ch<1 || ch>3)){
                fprintf(stderr,"ERROR: in rc_encoder_eqep_write, encoder channel must be between 1 & 3 inclusive\n");
                return -1;
        }
        if(unlikely(lseek(fd[ch-1],0,SEEK_SET)<0)){
                perror("ERROR: in rc_encoder_eqep_write, failed to seek to beginning of fd");
                return -1;
        }
        if(rc_model()==MODEL_BB_AI64){
                /* the count attribute is an UNSIGNED integer: the kernel rejects "-5" with EINVAL. A negative position is written as its
                 * unsigned 32-bit value (-5 is 4294967291), which is what the counter actually stores. */
                snprintf(buf, sizeof(buf), "%u", (unsigned int)pos);
                if(unlikely(write(fd[ch-1], buf, strlen(buf)+1)==-1)){
                        perror("ERROR in rc_encoder_eqep_write, can't write position fd");
                        return -1;
                }
                return 0;
        }
        sprintf(buf,"%d",pos);
        if(unlikely(write(fd[ch-1], buf, sizeof(buf))==-1)){
                perror("ERROR in rc_encoder_eqep_write, can't write position fd");
                return -1;
        }
        return 0;
}
