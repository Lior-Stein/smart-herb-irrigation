#ifndef ADS1115_H
#define ADS1115_H
#include <stdint.h>

/* Returns a file descriptor owned by the caller, or -1 on failure. */
int ads1115_open(void);

/* Stores one conversion in raw and returns 0, or returns -1 on failure. */
int ads1115_read_raw(int fd, int *raw);

/* Reads the current configuration and returns 0, or returns -1 on failure. */
int ads1115_read_config(int fd, uint16_t *config);

#endif