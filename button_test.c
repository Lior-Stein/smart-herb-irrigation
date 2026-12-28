#define _POSIX_C_SOURCE 200809L

#include <gpiod.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

enum {
    BUTTON_GPIO = 27,
    BUTTON_PRESSED = 0,
    BUTTON_RELEASED = 1,
    STABLE_SAMPLES = 4,
    SAMPLE_INTERVAL_NS = 10000000
};

int main(void)
{
    struct gpiod_chip *chip = gpiod_chip_open("/dev/gpiochip0");
    if (chip == NULL) {
        perror("open /dev/gpiochip0");
        return EXIT_FAILURE;
    }

    struct gpiod_line *button = gpiod_chip_get_line(chip, BUTTON_GPIO);
    if (button == NULL ||
        gpiod_line_request_input_flags(button, "button-test",
                                       GPIOD_LINE_REQUEST_FLAG_BIAS_PULL_UP) < 0) {
        perror("configure GPIO27 as input with pull-up");
        gpiod_chip_close(chip);
        return EXIT_FAILURE;
    }

    const struct timespec interval = { .tv_nsec = SAMPLE_INTERVAL_NS };
    int stable_value = -1;
    int last_value = -1;
    int same_samples = 0;

    puts("Waiting for button presses on GPIO27. Press Ctrl+C to stop.");
    fflush(stdout);

    for (;;) {
        int value = gpiod_line_get_value(button);
        if (value < 0) {
            perror("read GPIO27");
            break;
        }
        if (value != last_value) {
            last_value = value;
            same_samples = 1;
        } else if (same_samples < STABLE_SAMPLES) {
            ++same_samples;
        }

        if (same_samples == STABLE_SAMPLES && value != stable_value) {
            if (stable_value < 0) {
                printf("Initial GPIO%d: %d\n", BUTTON_GPIO, value);
            } else if (value == BUTTON_PRESSED) {
                puts("Button pressed");
            } else if (value == BUTTON_RELEASED) {
                puts("Button released");
            }

            stable_value = value;
            fflush(stdout);
        }

        if (nanosleep(&interval, NULL) < 0) {
            perror("wait between button samples");
            break;
        }

        
    }

    gpiod_line_release(button);
    gpiod_chip_close(chip);
    return EXIT_FAILURE;
}