#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <gpiod.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

enum {
    RELAY_GPIO = 26,
    RELAY_ON = 0,
    RELAY_OFF = 1,
    OPEN_SECONDS = 2
};

int main(void)
{
    sigset_t stop_signals;
    sigemptyset(&stop_signals);
    sigaddset(&stop_signals, SIGINT);
    sigaddset(&stop_signals, SIGTERM);

    /* Handle stop signals before switching the relay off. */
    if (sigprocmask(SIG_BLOCK, &stop_signals, NULL) == -1) {
        perror("Block stop signals");
        return EXIT_FAILURE;
    }

    struct gpiod_chip *chip = gpiod_chip_open("/dev/gpiochip0");
    if (chip == NULL) {
        perror("Open /dev/gpiochip0");
        return EXIT_FAILURE;
    }

    struct gpiod_line *relay = gpiod_chip_get_line(chip, RELAY_GPIO);
    if (relay == NULL) {
        perror("Get GPIO 26");
        gpiod_chip_close(chip);
        return EXIT_FAILURE;
    }

    if (gpiod_line_request_output(relay, "valve-test", RELAY_OFF) == -1) {
        perror("Request GPIO 26 as output");
        gpiod_chip_close(chip);
        return EXIT_FAILURE;
    }

    int result = EXIT_FAILURE;
    if (gpiod_line_set_value(relay, RELAY_ON) == -1) {
        perror("Switch relay on");
    } else {
        printf("Relay ON for up to %d seconds\n", OPEN_SECONDS);
        fflush(stdout);

        const struct timespec duration = { .tv_sec = OPEN_SECONDS };

        /* EAGAIN means the two-second interval elapsed. */
        if (sigtimedwait(&stop_signals, NULL, &duration) == -1 && errno != EAGAIN) {
            perror("Wait for timeout or stop signal");
        } else {
            result = EXIT_SUCCESS;
        }
    }

    if (gpiod_line_set_value(relay, RELAY_OFF) == -1) {
        perror("Switch relay off");
        result = EXIT_FAILURE;
    } else {
        puts("Relay OFF");
    }

    gpiod_line_release(relay);
    gpiod_chip_close(chip);
    return result;
}