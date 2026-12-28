#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "relay.h"

enum { OPEN_SECONDS = 2 };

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

    struct relay relay = {0};
    if (relay_open(&relay, "valve-test") < 0)
        return EXIT_FAILURE;

    int result = EXIT_FAILURE;
    if (relay_set(&relay, true) < 0) {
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

    if (relay_close(&relay) < 0) {
        perror("Switch relay off");
        result = EXIT_FAILURE;
    } else {
        puts("Relay OFF");
    }

    return result;
}