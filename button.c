#include "button.h"

#include <errno.h>
#include <gpiod.h>
#include <stddef.h>

enum { BUTTON_GPIO = 27, PRESSED = 0, DEBOUNCE_SAMPLES = 4 };

int button_open(struct button *button)
{
    struct gpiod_chip *chip = gpiod_chip_open("/dev/gpiochip0");
    if (chip == NULL)
        return -1;

    struct gpiod_line *line = gpiod_chip_get_line(chip, BUTTON_GPIO);
    if (line == NULL ||
        gpiod_line_request_input_flags(line, "irrigation-button",
                                      GPIOD_LINE_REQUEST_FLAG_BIAS_PULL_UP) < 0) {
        int error = errno;
        gpiod_chip_close(chip);
        errno = error;
        return -1;
    }

    *button = (struct button){.chip = chip, .line = line};
    button->stable = gpiod_line_get_value(line);
    if (button->stable < 0) {
        int error = errno;
        button_close(button);
        errno = error;
        return -1;
    }

    return 0;
}

/* Return 1 once per stable press, 0 otherwise, or -1 on error. */
int button_poll_press(struct button *button)
{
    int value = gpiod_line_get_value(button->line);
    if (value < 0)
        return -1;

    if (value == button->stable) {
        button->count = 0;
        return 0;
    }

    if (++button->count < DEBOUNCE_SAMPLES)
        return 0;

    button->stable = value;
    button->count = 0;
    return value == PRESSED;
}

void button_close(struct button *button)
{
    if (button->line != NULL) {
        gpiod_line_release(button->line);
        gpiod_chip_close(button->chip);
        *button = (struct button){0};
    }
}