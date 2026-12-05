#include <fcntl.h>
#include <linux/i2c-dev.h>
#include <stdio.h>
#include <sys/ioctl.h>
#include <unistd.h>

int main(void)
{
    int fd = open("/dev/i2c-1", O_RDWR);
    if (fd == -1) {
        perror("open /dev/i2c-1");
        return 1;
    }

    if (ioctl(fd, I2C_SLAVE, 0x48) == -1) {
        perror("set ADS1115 address");
        close(fd);
        return 1;
    }

    unsigned char reg = 0x01;
    unsigned char data[2];

    if (write(fd, &reg, 1) != 1 || read(fd, data, 2) != 2) {
        fputs("Could not read ADS1115 config register\n", stderr);
        close(fd);
        return 1;
    }

    unsigned int config = ((unsigned int)data[0] << 8) | data[1];
    printf("ADS1115 config: 0x%04X\n", config);

    close(fd);
    return 0;
}