#include "relay.h"
#include <errno.h>
#include <gpiod.h>
#include <stdio.h>

enum {
    RELAY_GPIO = 26,
    RELAY_ON = 0,
    RELAY_OFF = 1
};

int relay_open(struct relay *relay, const char *consumer)
{
    struct gpiod_chip *chip = gpiod_chip_open("/dev/gpiochip0");
    if (chip == NULL) {
        perror("open /dev/gpiochip0");
        return -1;
    }

    struct gpiod_line *line = gpiod_chip_get_line(chip, RELAY_GPIO);
    if (line == NULL || gpiod_line_request_output(line, consumer, RELAY_OFF) < 0) {
        perror("configure relay GPIO 26");
        gpiod_chip_close(chip);
        return -1;
    }

    *relay = (struct relay){ .chip = chip, .line = line };
    return 0;
}

int relay_set(struct relay *relay, bool enabled)
{
    return gpiod_line_set_value(relay->line, enabled ? RELAY_ON : RELAY_OFF);
}

int relay_close(struct relay *relay)
{
    if (relay->line == NULL)
        return 0;

    int result = relay_set(relay, false);
    int saved_errno = errno;

    gpiod_line_release(relay->line);
    gpiod_chip_close(relay->chip);
    *relay = (struct relay){0};

    if (result < 0)
        errno = saved_errno;
    return result;
}