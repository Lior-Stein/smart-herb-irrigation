#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <gpiod.h>
#include <signal.h>
#include <time.h>
#include "irrigation_config.h"
#include "bme280_air.h"
#include "irrigation_csv.h"
#include "ads1115.h"
#include "relay.h"

static bool parse_raw(const char *text, int *raw)
{
    char *end;
    long value = strtol(text, &end, 10);

    if (end == text || *end != '\0' || value < INT16_MIN || value > INT16_MAX)
        return false;

    *raw = (int)value;
    return true;
}

static bool soil_needs_water(int current_raw, int wet_raw, int water_at_raw)
{
    if (water_at_raw > wet_raw)
        return current_raw >= water_at_raw;

    return current_raw <= water_at_raw;
}

enum monitor_mode {
    MONITOR_RAW,
    MONITOR_DRY_RUN,
    MONITOR_RELAY_TEST,
    MONITOR_AUTO
};

enum {
    REQUIRED_DRY_SAMPLES = 3,
    WATER_SECONDS = 2,
    COOLDOWN_SECONDS = 30
};

static volatile sig_atomic_t stop_requested;

static void request_stop(int signal_number)
{
    (void)signal_number;
    stop_requested = 1;
}

static bool open_auto_relay(struct relay *relay)
{
    struct sigaction action = { .sa_handler = request_stop };
    sigemptyset(&action.sa_mask);

    if (sigaction(SIGINT, &action, NULL) < 0 ||
        sigaction(SIGTERM, &action, NULL) < 0) {
        perror("install stop signal handlers");
        return false;
    }

    return relay_open(relay, "irrigation") == 0;
}

static void print_decision(int raw, bool dry, int dry_samples,
                           const struct irrigation_sample *sample)
{
    const char *decision = "WAIT";
    const char *reason;

    if (raw <= 0) {
        puts("WAIT - invalid soil reading");
        reason = "invalid_soil_reading";
    } else if (!dry) {
        puts("WAIT - soil is moist");
        reason = "soil_moist";
    } else if (dry_samples < REQUIRED_DRY_SAMPLES) {
        printf("WAIT - confirming dry soil (%d/%d)\n",
               dry_samples, REQUIRED_DRY_SAMPLES);
        reason = "confirming_dry_soil";
    } else {
        puts("WOULD WATER - dry soil confirmed");
        decision = "WOULD_WATER";
        reason = "dry_confirmed";
    }

    if (sample != NULL)
        irrigation_csv_write(sample, time(NULL), decision, reason);
}

static int run_auto_relay(struct relay *relay,
                          struct timespec *next_watering,
                          const struct irrigation_sample *sample,
                          bool dry, int *dry_samples,
                          const struct irrigation_config *config)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) < 0) {
        perror("read monotonic clock");
        return -1;
    }

    if (now.tv_sec < next_watering->tv_sec ||
        (now.tv_sec == next_watering->tv_sec &&
         now.tv_nsec < next_watering->tv_nsec)) {
        *dry_samples = 0;
        puts("WAIT - cooldown after watering");
        irrigation_csv_write(sample, time(NULL), "WAIT", "cooldown");
        return 0;
    }

    if (*dry_samples < REQUIRED_DRY_SAMPLES) {
        print_decision(sample->soil_raw, dry, *dry_samples, sample);
        return 0;
    }

    if (stop_requested)
        return 0;

    if (relay_set(relay, true) < 0) {
        perror("switch relay on");
        return -1;
    }
    time_t relay_on_at = time(NULL);

    puts("WATERING - relay ON");
    fflush(stdout);
    if (!stop_requested)
        sleep(config->water_seconds);

    if (relay_set(relay, false) < 0) {
        perror("switch relay off");
        return -1;
    }
    time_t relay_off_at = time(NULL);

    printf("Relay OFF - cooldown for %d seconds\n", config->cooldown_seconds);
    *dry_samples = 0;

    if (clock_gettime(CLOCK_MONOTONIC, next_watering) < 0) {
        perror("set cooldown");
        return -1;
    }
    next_watering->tv_sec += config->cooldown_seconds;

    irrigation_csv_write(sample, relay_on_at, "RELAY_ON", "dry_confirmed");
    irrigation_csv_write(sample, relay_off_at, "RELAY_OFF",
                         stop_requested ? "stop_requested" : "watering_finished");
    return 0;
}

static int monitor_soil(enum monitor_mode mode,
                        const struct irrigation_config *config)
{
    int fd = ads1115_open();
    if (fd < 0)
        return EXIT_FAILURE;

    bool first_sample = true;
    int dry_samples = 0;
    int checked_samples = 0;

    struct relay relay = {0};
    struct timespec next_watering = {0};

    if (mode == MONITOR_AUTO && !open_auto_relay(&relay)) {
        close(fd);
        return EXIT_FAILURE;
    }    

    while (!stop_requested) {
        int raw;
        if (ads1115_read_raw(fd, &raw) < 0)
            break;
      
        printf("Soil moisture raw: %d\n", raw);

        struct irrigation_sample sample = { .soil_raw = raw };

        sample.air_valid =
            bme280_read_air(&sample.air_temperature, &sample.air_humidity) == 0;

        if (sample.air_valid) {
            printf("Air temperature: %.2f C | Air humidity: %.2f %%RH\n",
                   sample.air_temperature, sample.air_humidity);
        }

        if (mode == MONITOR_RAW) {
            irrigation_csv_write(&sample, time(NULL), "MEASURE", "raw_monitor");
        } else if (first_sample && mode != MONITOR_RELAY_TEST) {
            irrigation_csv_write(&sample, time(NULL), "WAIT", "startup_sample");
        }

        if (mode != MONITOR_RAW && !first_sample) {
                bool dry = raw > 0 && soil_needs_water(raw, config->wet_raw, config->water_at_raw);

            if (!dry)
                dry_samples = 0;
            else if (dry_samples < REQUIRED_DRY_SAMPLES)
                ++dry_samples;

            if (mode == MONITOR_DRY_RUN) {
                print_decision(raw, dry, dry_samples, &sample);
            } else if (mode == MONITOR_AUTO) {
                if (run_auto_relay(&relay, &next_watering, &sample, dry,
                                   &dry_samples, config) < 0)
                    break;
            } else if (++checked_samples == REQUIRED_DRY_SAMPLES) {
                close(fd);

                if (dry_samples != REQUIRED_DRY_SAMPLES) {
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

        first_sample = false;
        fflush(stdout);
        sleep(2);
    }

    int result = stop_requested ? EXIT_SUCCESS : EXIT_FAILURE;

    if (relay_close(&relay) < 0) {
        perror("switch relay off before exit");
        result = EXIT_FAILURE;
    }   

    close(fd);
    return result;
}

int main(int argc, char **argv)
{
    struct irrigation_config config = {
        .water_seconds = WATER_SECONDS,
        .cooldown_seconds = COOLDOWN_SECONDS
    };

    if (argc == 2 && strcmp(argv[1], "--monitor") == 0)
        return monitor_soil(MONITOR_RAW, &config);

    enum monitor_mode mode = MONITOR_RAW;
    if (argc >= 2) {
        if (strcmp(argv[1], "--dry-run") == 0)
            mode = MONITOR_DRY_RUN;
        else if (strcmp(argv[1], "--relay-test") == 0)
            mode = MONITOR_RELAY_TEST;
        else if (strcmp(argv[1], "--auto") == 0)
            mode = MONITOR_AUTO;
    }

   
    if (argc == 3 && mode != MONITOR_RAW) {
        if (!load_irrigation_config(argv[2], &config))
            return EXIT_FAILURE;

        printf("Config | wet: %d | threshold: %d | water: %ds | cooldown: %ds\n",
               config.wet_raw, config.water_at_raw,
               config.water_seconds, config.cooldown_seconds);
        return monitor_soil(mode, &config);
    }

    if (argc != 4) {
        fprintf(stderr,
                "Usage:\n"
                "  %s --monitor\n"
                "  %s {--dry-run|--relay-test|--auto} CONFIG_PATH\n"
                "  %s {--dry-run|--relay-test|--auto} WET_RAW WATER_AT_RAW\n"
                "  %s CURRENT_RAW WET_RAW WATER_AT_RAW\n",
                argv[0], argv[0], argv[0], argv[0]);
        return EXIT_FAILURE;
    }

    if (!parse_raw(argv[2], &config.wet_raw) ||
        !parse_raw(argv[3], &config.water_at_raw) ||
        config.wet_raw == config.water_at_raw) {
        fputs("WAIT - use two different calibration readings\n", stderr);
        return EXIT_FAILURE;
    }

    if (mode != MONITOR_RAW) {
        if (config.wet_raw <= 0 || config.water_at_raw <= 0) {
            fputs("WAIT - calibration readings must be positive\n", stderr);
            return EXIT_FAILURE;
        }
        return monitor_soil(mode, &config);
    }

    int current_raw;
    if (!parse_raw(argv[1], &current_raw)) {
        fputs("WAIT - invalid ADS1115 reading\n", stderr);
        return EXIT_FAILURE;
    }

    printf("Banana | soil raw: %d | watering threshold: %d\n",
           current_raw, config.water_at_raw);
    bool dry = current_raw > 0 &&
               soil_needs_water(current_raw, config.wet_raw, config.water_at_raw);
    print_decision(current_raw, dry, dry ? REQUIRED_DRY_SAMPLES : 0, NULL);
    return EXIT_SUCCESS;
}