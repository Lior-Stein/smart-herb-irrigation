#ifndef RELAY_H
#define RELAY_H

#include <stdbool.h>

struct gpiod_chip;
struct gpiod_line;

struct relay {
    struct gpiod_chip *chip;
    struct gpiod_line *line;
};

/* Open a zero-initialized relay handle with its output off. */
int relay_open(struct relay *relay, const char *consumer);
int relay_set(struct relay *relay, bool enabled);

/* Try to switch the relay off, then release the GPIO resources. */
int relay_close(struct relay *relay);

#endif