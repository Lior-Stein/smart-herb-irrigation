#include <fcntl.h>
#include <i2c/smbus.h>
#include <linux/i2c-dev.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/ioctl.h>
#include <unistd.h>

int main(void)
{
    int fd = open("/dev/i2c-1", O_RDWR);
    if (fd < 0) {
        perror("open /dev/i2c-1");
        return 1;
    }

    if (ioctl(fd, I2C_SLAVE, 0x48) < 0) {
        perror("select ADS1115");
        close(fd);
        return 1;
    }

    /* Same configuration as the manual test: AIN1, single-shot, 128 SPS. */
    const uint8_t config[] = {0xd3, 0x83};

    for (;;) {
        if (i2c_smbus_write_i2c_block_data(fd, 0x01, sizeof config, config) < 0) {
            perror("start ADS1115 conversion");
            break;
        }

        if (usleep(20000) < 0) {
            perror("wait for ADS1115 conversion");
            break;
        }

        uint8_t data[2];
        int count = i2c_smbus_read_i2c_block_data(fd, 0x00, sizeof data, data);

        if (count < 0) {
            perror("read ADS1115 conversion");
            break;
        }

        if (count != (int)sizeof data) {
            fprintf(stderr, "Incomplete ADS1115 conversion read\n");
            break;
        }

        int raw = (data[0] << 8) | data[1];
        if (raw >= 0x8000)
            raw -= 0x10000;

        printf("Soil moisture raw: %d\n", raw);
        fflush(stdout);
        sleep(2);
    }

    close(fd);
    return 1;
}