#include <fcntl.h>
#include <i2c/smbus.h>
#include <linux/i2c-dev.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include "bme280_air.h"

/* Humidity calibration values H4 and H5 are signed 12-bit values. */
static int signed_12bit(int value)
{
    return (value & 0x800) ? value - 0x1000 : value;
}

int bme280_read_air(double *temperature_c, double *humidity_percent)
{
    int result = 1;
    int fd = open("/dev/i2c-1", O_RDWR);
    if (fd < 0) {
        perror("open /dev/i2c-1");
        return 1;
    }

    if (ioctl(fd, I2C_SLAVE, 0x76) < 0) {
        perror("select BME280");
        goto done;
    }

    int chip_id = i2c_smbus_read_byte_data(fd, 0xd0);
    if (chip_id < 0) {
        perror("read BME280 chip ID");
        goto done;
    }
    if (chip_id != 0x60) {
        fprintf(stderr, "Expected BME280 chip ID 0x60, got 0x%02x\n",
                (unsigned int)chip_id);
        goto done;
    }

    /* Set humidity oversampling before starting the forced measurement. */
    if (i2c_smbus_write_byte_data(fd, 0xf2, 0x01) < 0) {
        perror("enable humidity measurement");
        goto done;
    }
    if (i2c_smbus_write_byte_data(fd, 0xf4, 0x21) < 0) {
        perror("start temperature and humidity measurement");
        goto done;
    }
    if (usleep(10000) < 0) {
        perror("wait for BME280 measurement");
        goto done;
    }

    /* Three temperature bytes (0xFA-0xFC) and two humidity bytes (0xFD-0xFE). */
    uint8_t data[5];
    if (i2c_smbus_read_i2c_block_data(fd, 0xfa, sizeof data, data) != (int)sizeof data) {
        fprintf(stderr, "Failed to read BME280 measurement\n");
        goto done;
    }
    int adc_T = (data[0] << 12) | (data[1] << 4) | (data[2] >> 4);
    int adc_H = (data[3] << 8) | data[4];

    uint8_t cal_T[6];
    if (i2c_smbus_read_i2c_block_data(fd, 0x88, sizeof cal_T, cal_T) != (int)sizeof cal_T) {
        fprintf(stderr, "Failed to read temperature calibration\n");
        goto done;
    }
    uint16_t dig_T1 = (uint16_t)(cal_T[0] | (cal_T[1] << 8));
    int16_t dig_T2 = (int16_t)(cal_T[2] | (cal_T[3] << 8));
    int16_t dig_T3 = (int16_t)(cal_T[4] | (cal_T[5] << 8));

    int dig_H1 = i2c_smbus_read_byte_data(fd, 0xa1);
    if (dig_H1 < 0) {
        perror("read humidity calibration H1");
        goto done;
    }
    uint8_t cal_H[7];
    if (i2c_smbus_read_i2c_block_data(fd, 0xe1, sizeof cal_H, cal_H) != (int)sizeof cal_H) {
        fprintf(stderr, "Failed to read humidity calibration H2-H6\n");
        goto done;
    }
    int16_t dig_H2 = (int16_t)(cal_H[0] | (cal_H[1] << 8));
    uint8_t dig_H3 = cal_H[2];
    int dig_H4 = signed_12bit((cal_H[3] << 4) | (cal_H[4] & 0x0f));
    int dig_H5 = signed_12bit((cal_H[5] << 4) | (cal_H[4] >> 4));
    int8_t dig_H6 = (int8_t)cal_H[6];

    /* Bosch BME280 datasheet, Appendix A: temperature and humidity compensation. */
    double var1 = (adc_T / 16384.0 - dig_T1 / 1024.0) * dig_T2;
    double diff = adc_T / 131072.0 - dig_T1 / 8192.0;
    double var2 = diff * diff * dig_T3;
    int32_t t_fine = (int32_t)(var1 + var2);
    double temperature = (var1 + var2) / 5120.0;

    double temp_term = t_fine - 76800.0;
    double humidity_offset = dig_H4 * 64.0 + dig_H5 * temp_term / 16384.0;
    double humidity_gain = dig_H2 / 65536.0 *
        (1.0 + dig_H6 * temp_term / 67108864.0 *
        (1.0 + dig_H3 * temp_term / 67108864.0));
    double humidity = (adc_H - humidity_offset) * humidity_gain;
    humidity *= 1.0 - dig_H1 * humidity / 524288.0;
    if (humidity < 0.0)
        humidity = 0.0;
    else if (humidity > 100.0)
        humidity = 100.0;

    *temperature_c = temperature;
    *humidity_percent = humidity;
    result = 0;

done:
    close(fd);
    return result;
}

#ifndef BME280_LIBRARY
int main(void)
{
    double temperature;
    double humidity;

    if (bme280_read_air(&temperature, &humidity) != 0)
        return 1;

    printf("Temperature: %.2f C\n", temperature);
    printf("Air humidity: %.2f %%RH\n", humidity);
    return 0;
}
#endif