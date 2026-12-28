#include "ads1115.h"

#include <stdio.h>
#include <unistd.h>

int main(void)
{
    int fd = ads1115_open();
    if (fd < 0)
        return 1;

    uint16_t config;
    int result = ads1115_read_config(fd, &config);
    close(fd);

    if (result < 0) {
        fputs("Could not read ADS1115 config register\n", stderr);
        return 1;
    }

    printf("ADS1115 config: 0x%04X\n", (unsigned int)config);
    return 0;
}