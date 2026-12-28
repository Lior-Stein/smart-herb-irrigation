#include "ads1115.h"

#include <fcntl.h>
#include <i2c/smbus.h>
#include <linux/i2c-dev.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/ioctl.h>
#include <unistd.h>

enum {
    ADS1115_REG_CONVERSION = 0x00,
    ADS1115_REG_CONFIG = 0x01
};

static int read_register(int fd, uint8_t reg, uint16_t *value)
{
    uint8_t data[2];
    int count = i2c_smbus_read_i2c_block_data(fd, reg, sizeof data, data);
    if (count == (int)sizeof data)
        *value = ((uint16_t)data[0] << 8) | data[1];

    return count;
}

int ads1115_open(void)
{
    int fd = open("/dev/i2c-1", O_RDWR);
    if (fd < 0) {
        perror("open /dev/i2c-1");
        return -1;
    }

    if (ioctl(fd, I2C_SLAVE, 0x48) < 0) {
        perror("select ADS1115");
        close(fd);
        return -1;
    }

    return fd;
}

int ads1115_read_raw(int fd, int *raw)
{
    /* AIN1, single-shot, 128 SPS. */
    const uint8_t adc_config[] = {0xd3, 0x83};
    if (i2c_smbus_write_i2c_block_data(fd, ADS1115_REG_CONFIG,
                                      sizeof adc_config, adc_config) < 0) {
        perror("start ADS1115 conversion");
        return -1;
    }

    if (usleep(20000) < 0) {
        perror("wait for ADS1115 conversion");
        return -1;
    }

    uint16_t conversion;
    int count = read_register(fd, ADS1115_REG_CONVERSION, &conversion);
    if (count < 0) {
        perror("read ADS1115 conversion");
        return -1;
    }
    if (count != (int)sizeof conversion) {
        fputs("Incomplete ADS1115 conversion read\n", stderr);
        return -1;
    }

    int value = conversion;
    if (value >= 0x8000)
        value -= 0x10000;

    *raw = value;
    return 0;
}

int ads1115_read_config(int fd, uint16_t *config)
{
    int count = read_register(fd, ADS1115_REG_CONFIG, config);
    return count == (int)sizeof *config ? 0 : -1;
}