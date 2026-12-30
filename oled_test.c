#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <fcntl.h>
#include <gpiod.h>
#include <linux/i2c-dev.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>
#include "oled.h"
#include "button.h"



static volatile sig_atomic_t stop_requested;



static void request_stop(int signum)
{
    (void)signum;
    stop_requested = 1;
}



static int oled_show(int fd, const char *text)
{
    if (oled_show_line(fd, 1, text) < 0)
        return -1;

    puts(text);
    return 0;
}

static int run_button_test(int fd)
{
    const char *const pages[] = {"PAGE 1", "PAGE 2"};
    const struct timespec delay = {.tv_nsec = 10000000L};
    struct button button = {0};
    unsigned int page = 0;

    if (button_open(&button) < 0) {
        perror("open button");
        return -1;
    }

    int result = oled_show(fd, pages[page]);
    while (result == 0 && !stop_requested) {
        int pressed = button_poll_press(&button);
        if (pressed < 0) {
            result = -1;
            break;
        }

        if (pressed == 1) {
            page = 1 - page;
            result = oled_show(fd, pages[page]);
        }

        nanosleep(&delay, NULL);
    }

    if (result < 0)
        perror("read button or update OLED");

    button_close(&button);
    return result;
}

int main(int argc, char **argv)
{
    bool button_mode = argc == 2 && strcmp(argv[1], "--button") == 0;
    if (argc != 1 && !button_mode) {
        fprintf(stderr, "Usage: %s [--button]\n", argv[0]);
        return EXIT_FAILURE;
    }

    struct sigaction action = {.sa_handler = request_stop, .sa_flags = SA_RESTART};
    sigemptyset(&action.sa_mask);
    if (sigaction(SIGINT, &action, NULL) < 0) {
        perror("set up Ctrl+C");
        return EXIT_FAILURE;
    }

    int fd = oled_open();
    if (fd < 0) {
        perror("open OLED");
        return EXIT_FAILURE;
    }

    int result;
    if (button_mode) {
        result = run_button_test(fd);
    } else {
        result = oled_show(fd, "OLED OK");
        if (result < 0)
            perror("write OLED");
    }

    close(fd);
    return result == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}