#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <i2c/smbus.h>
#include <linux/i2c-dev.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

static bool parse_raw(const char *text, int *raw)
{
    char *end;
    long value = strtol(text, &end, 10);

    if (end == text || *end != '\0' || value < INT16_MIN || value > INT16_MAX)
        return false;

    *raw = (int)value;
    return true;
}

static bool basil_needs_water(int current_raw, int wet_raw, int water_at_raw)
{
    if (water_at_raw > wet_raw)
        return current_raw >= water_at_raw;

    return current_raw <= water_at_raw;
}

static int monitor_soil(bool relay_test, int wet_raw, int water_at_raw)
{
    int fd = open("/dev/i2c-1", O_RDWR);
    if (fd < 0) {
        perror("open /dev/i2c-1");
        return EXIT_FAILURE;
    }

    if (ioctl(fd, I2C_SLAVE, 0x48) < 0) {
        perror("select ADS1115");
        close(fd);
        return EXIT_FAILURE;
    }

    /* Same ADS1115 configuration as soil_moisture.c: AIN1, single-shot. */
    const uint8_t config[] = { 0xd3, 0x83 };

    int samples = 0;
    int dry_samples = 0;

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
            fputs("Incomplete ADS1115 conversion read\n", stderr);
            break;
        }

        int raw = (data[0] << 8) | data[1];
        if (raw >= 0x8000)
            raw -= 0x10000;

        printf("Soil moisture raw: %d\n", raw);
        fflush(stdout);
        if (relay_test) {
            ++samples;

            if (samples > 1 && raw > 0 &&
                    basil_needs_water(raw, wet_raw, water_at_raw))
                    ++dry_samples;

            if (samples == 4) {
                    close(fd);

            if (dry_samples != 3) {
                    puts("WAIT - three valid dry readings were not confirmed");
                    return EXIT_SUCCESS;
            }

            puts("DRY - running the two-second relay test");
            fflush(stdout);
            execl("/tmp/valve_test", "valve_test", (char *)NULL);
            perror("run /tmp/valve_test");
            return EXIT_FAILURE;
            }
        }
        sleep(2);
    }

    close(fd);
    return EXIT_FAILURE;
}

int main(int argc, char **argv)
{

    if (argc == 2 && strcmp(argv[1], "--monitor") == 0)
        return monitor_soil(false, 0, 0);

    if (argc == 4 && strcmp(argv[1], "--relay-test") == 0) {
        int wet_raw;
        int water_at_raw;

        if (!parse_raw(argv[2], &wet_raw) ||
            !parse_raw(argv[3], &water_at_raw) ||
            wet_raw <= 0 || water_at_raw <= 0 || wet_raw == water_at_raw) {
            fputs("WAIT - use two different positive calibration readings\n", stderr);
            return EXIT_FAILURE;
        }

        return monitor_soil(true, wet_raw, water_at_raw);
    }

    if (argc != 4) {
        fprintf(stderr, "Usage: %s CURRENT_RAW WET_RAW WATER_AT_RAW\n", argv[0]);
        return EXIT_FAILURE;
    }

    int current_raw;
    int wet_raw;
    int water_at_raw;

    if (!parse_raw(argv[1], &current_raw) ||
        !parse_raw(argv[2], &wet_raw) ||
        !parse_raw(argv[3], &water_at_raw)) {
        fputs("WAIT - invalid ADS1115 reading\n", stderr);
        return EXIT_FAILURE;
    }

    if (wet_raw == water_at_raw) {
        fputs("WAIT - calibration readings must differ\n", stderr);
        return EXIT_FAILURE;
    }

    printf("Basil | soil raw: %d | watering threshold: %d\n",
           current_raw, water_at_raw);

    if (basil_needs_water(current_raw, wet_raw, water_at_raw))
        puts("WOULD WATER - soil reached the basil watering threshold");
    else
        puts("WAIT - soil is still moist enough for basil");

    return EXIT_SUCCESS;
}