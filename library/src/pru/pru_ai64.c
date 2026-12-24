/**
 * @file pru_ai64.c
 * @brief Internal access to the BeagleBone AI-64 ICSSG shared RAM (see pru_ai64.h).
 */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <pthread.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/ioctl.h>
#include <linux/gpio.h>
#include <grp.h>
#include <rc/model.h>
#include "pru_ai64.h"

#ifndef RC_PRU_DEVMEM_PATH
#define RC_PRU_DEVMEM_PATH	"/dev/mem"
#endif
/* UIO devices for each ICSSG's shared RAM (created by the overlay + the udev rule in services/pru_ai64).
 * Opening them does not require root, only membership in the group granted access. */
#ifndef RC_PRU_UIO_PATH0
#define RC_PRU_UIO_PATH0	"/dev/rc_pru_icssg0"
#endif
#ifndef RC_PRU_UIO_PATH1
#define RC_PRU_UIO_PATH1	"/dev/rc_pru_icssg1"
#endif
#define MAP_BYTES		0x1000u		/* 4 KB: covers all words in use (the last one ends at 0xD40) */

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static int fds[2] = {-1, -1};		/* with /dev/mem both entries hold the same file descriptor */
static int users = 0;
static volatile uint32_t* map[2] = {NULL, NULL};
static const off_t phys[2] = {(off_t)RC_ICSSG0_SHRAM_PHYS, (off_t)RC_ICSSG1_SHRAM_PHYS};

int rc_pru_ai64_is_board(void)
{
	return rc_model() == MODEL_BB_AI64;
}

static void unmap_all(void)
{
	int i;
	for(i=0;i<2;i++){
		if(map[i] != NULL) munmap((void*)map[i], MAP_BYTES);
		map[i] = NULL;
	}
	if(fds[0] >= 0) close(fds[0]);
	if(fds[1] >= 0 && fds[1] != fds[0]) close(fds[1]);
	fds[0] = fds[1] = -1;
}

/* Attempts to open the UIO devices (non-root). Returns 0 on success, -1 on failure, and stores the first error's errno in *err. */
static int open_uio(int *err)
{
	static const char* const path[2] = {RC_PRU_UIO_PATH0, RC_PRU_UIO_PATH1};
	int i;
	void* p;

	for(i=0;i<2;i++){
		fds[i] = open(path[i], O_RDWR | O_SYNC);
		if(fds[i] < 0){ *err = errno; unmap_all(); return -1; }
		p = mmap(NULL, MAP_BYTES, PROT_READ | PROT_WRITE, MAP_SHARED, fds[i], 0);	/* UIO map 0 is the shared RAM */
		if(p == MAP_FAILED){ *err = errno; unmap_all(); return -1; }
		map[i] = (volatile uint32_t*)p;
	}
	return 0;
}

/* Fallback: /dev/mem, which only root can open (requires CAP_SYS_RAWIO). */
static int open_devmem(void)
{
	int i, fd;
	void* p;

	fd = open(RC_PRU_DEVMEM_PATH, O_RDWR | O_SYNC);
	if(fd < 0){
		fprintf(stderr, "ERROR: couldn't open %s (%s). That access is root-only.\n", RC_PRU_DEVMEM_PATH, strerror(errno));
		return -1;
	}
	fds[0] = fds[1] = fd;
	for(i=0;i<2;i++){
		p = mmap(NULL, MAP_BYTES, PROT_READ | PROT_WRITE, MAP_SHARED, fd, phys[i]);
		if(p == MAP_FAILED){
			fprintf(stderr, "ERROR: couldn't map ICSSG%d shared RAM (%s)\n", i, strerror(errno));
			unmap_all();
			return -1;
		}
		map[i] = (volatile uint32_t*)p;
	}
	return 0;
}

int rc_pru_ai64_open(void)
{
	int err = 0, ret;

	pthread_mutex_lock(&lock);
	if(users == 0){
		if(open_uio(&err) == 0) ret = 0;
		else if(err == EACCES || err == EPERM){
			/* the device exists but this user lacks permission: do not fall back to /dev/mem (that requires a different privilege) */
			struct stat st;
			struct group* g = NULL;
			if(stat(RC_PRU_UIO_PATH0, &st) == 0) g = getgrgid(st.st_gid);
			fprintf(stderr, "ERROR: permission denied opening %s or %s.\n", RC_PRU_UIO_PATH0, RC_PRU_UIO_PATH1);
			fprintf(stderr, "Add your user to group %s:  sudo usermod -aG %s $USER  and log in again.\n",
				g ? g->gr_name : "(the group granting access to these devices)", g ? g->gr_name : "<group>");
			ret = -1;
		}
		else ret = open_devmem();	/* no UIO devices (overlay not loaded): try /dev/mem */
		if(ret < 0){
			pthread_mutex_unlock(&lock);
			return -1;
		}
	}
	users++;
	pthread_mutex_unlock(&lock);
	return 0;
}

void rc_pru_ai64_close(void)
{
	pthread_mutex_lock(&lock);
	if(users > 0){
		users--;
		if(users == 0) unmap_all();
	}
	pthread_mutex_unlock(&lock);
}

volatile uint32_t* rc_pru_ai64_shram(int icssg)
{
	if(icssg < 0 || icssg > 1) return NULL;
	return map[icssg];
}

static int check_magic(int icssg, uint32_t word, uint32_t magic, const char* what)
{
	volatile uint32_t* m = rc_pru_ai64_shram(icssg);
	if(m == NULL) return -1;
	if(m[word] != magic){
		fprintf(stderr, "ERROR: the %s firmware is not running on the PRU.\n", what);
		fprintf(stderr, "Start it with: sudo systemctl start pru_ai64   (or sudo rc_pru_ai64 start)\n");
		return -1;
	}
	return 0;
}

int rc_pru_ai64_servo_ready(void)
{
	return check_magic(0, RC_SERVO_MAGIC_WORD, RC_SERVO_MAGIC, "servos");
}

int rc_pru_ai64_encoder_ready(void)
{
	return check_magic(0, RC_ENC_MAGIC_WORD, RC_ENC_MAGIC, "encoders");
}

static int ioctl_label(int fd, char* out, size_t n)
{
	struct gpiochip_info info;

	memset(&info, 0, sizeof(info));
	if(ioctl(fd, GPIO_GET_CHIPINFO_IOCTL, &info) != 0) return -1;
	snprintf(out, n, "%s", info.label);
	return 0;
}

int rc_pru_ai64_gpiochip_find(const char* label, const char* path_fmt, int (*get_label)(int fd, char* out, size_t n))
{
	int n, fd;
	char path[64], found[64];

	for(n=0;n<32;n++){
		snprintf(path, sizeof(path), path_fmt, n);
		fd = open(path, O_RDONLY | O_CLOEXEC);
		if(fd < 0) continue;			/* gap in numbering, or no permission */
		found[0] = '\0';
		if(get_label(fd, found, sizeof(found)) == 0 && strcmp(found, label) == 0){
			close(fd);
			return n;
		}
		close(fd);
	}
	return -1;
}

int rc_pru_ai64_gpiochip_by_label(const char* label)
{
	return rc_pru_ai64_gpiochip_find(label, "/dev/gpiochip%d", ioctl_label);
}
