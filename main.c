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
#include "irrigation_ui.h"
#include "forecast_worker.h"

/* Converts text to a signed 16-bit sensor reading. */
static bool parse_raw(const char *text, int *raw)
{
    char *end;
    long value = strtol(text, &end, 10);

    if (end == text || *end != '\0' || value < INT16_MIN || value > INT16_MAX)
        return false;

    *raw = (int)value;
    return true;
}

/* Uses the calibration and threshold to decide if the soil needs water. */
static bool soil_needs_water(int current_raw, int wet_raw, int water_at_raw)
{
    /* Dry readings can be above or below the threshold, depending on calibration. */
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

/* Sets the stop flag when the program receives SIGINT or SIGTERM. */
static void request_stop(int signal_number)
{
    (void)signal_number;
    stop_requested = 1;
}

static bool install_stop_handlers(void)
{
    struct sigaction action = {.sa_handler = request_stop};
    sigemptyset(&action.sa_mask);

    if (sigaction(SIGINT, &action, NULL) < 0 ||
        sigaction(SIGTERM, &action, NULL) < 0) {
        perror("install stop signal handlers");
        return false;
    }

    return true;
}

static bool open_auto_relay(struct relay *relay)
{
    return install_stop_handlers() && relay_open(relay, "irrigation") == 0;
}

static const double RAIN_MIN_PROBABILITY = 60.0;
static const double RAIN_MIN_TOTAL_MM = 2.0;

struct irrigation_decision {
    const char *action;
    const char *reason;
};

static bool forecast_suggests_wait(const struct forecast_snapshot *forecast)
{
    return forecast != NULL &&
           forecast->status == FORECAST_READY &&
           forecast->summary.max_probability >= RAIN_MIN_PROBABILITY &&
           forecast->summary.total_precipitation >= RAIN_MIN_TOTAL_MM;
}

static struct irrigation_decision print_decision(
    int raw, bool dry, int dry_samples,
    const struct irrigation_sample *sample,
    const struct forecast_snapshot *forecast)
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
    } else if (forecast_suggests_wait(forecast)) {
        puts("WAIT - rain expected");
        reason = "rain_expected";
    } else {
        puts("WOULD WATER - dry soil confirmed");
        decision = "WOULD_WATER";
        reason = "dry_confirmed";
    }

    if (sample != NULL)
        irrigation_csv_write(sample, time(NULL), decision, reason);

    return (struct irrigation_decision){.action = decision, .reason = reason};
}

/* Checks whether automatic watering can start and runs a cycle if it can. */
static int run_auto_relay(struct relay *relay,
                          struct timespec *next_watering,
                          const struct irrigation_sample *sample,
                          bool dry, int *dry_samples,
                          const struct irrigation_config *config,
                          struct irrigation_decision *decision)
{
    struct timespec now;
    /* Use a monotonic clock so changes to the system time do not affect the cooldown. */
    if (clock_gettime(CLOCK_MONOTONIC, &now) < 0) {
        perror("read monotonic clock");
        return -1;
    }

    if (now.tv_sec < next_watering->tv_sec ||
        (now.tv_sec == next_watering->tv_sec &&
         now.tv_nsec < next_watering->tv_nsec)) {
        /* Start counting new dry samples after the cooldown. */
        *dry_samples = 0;
        puts("WAIT - cooldown after watering");
        *decision = (struct irrigation_decision){
            .action = "WAIT",
            .reason = "cooldown"
        };
        irrigation_csv_write(sample, time(NULL), decision->action,
                             decision->reason);
        return 0;
    }

    struct forecast_snapshot forecast = forecast_worker_read();

    if (*dry_samples < REQUIRED_DRY_SAMPLES ||
        forecast_suggests_wait(&forecast)) {
        *decision = print_decision(sample->soil_raw, dry, *dry_samples,
                                   sample, &forecast);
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

    /* Turn off the relay even if a stop signal interrupted the wait. */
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

    *decision = (struct irrigation_decision){
        .action = "RELAY_OFF",
        .reason = stop_requested ? "stop_requested" : "watering_finished"
    };

    irrigation_csv_write(sample, relay_on_at, "RELAY_ON", "dry_confirmed");
    irrigation_csv_write(sample, relay_off_at, decision->action,
                         decision->reason);
    return 0;
}


/* Reads the soil and air sensors in a loop and handles each sample by mode. */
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
    
    struct irrigation_ui ui = {.oled_fd = -1};
    bool ui_enabled = mode == MONITOR_RAW ||
                      mode == MONITOR_DRY_RUN ||
                      mode == MONITOR_AUTO;

    if (ui_enabled) {
        if (mode != MONITOR_AUTO && !install_stop_handlers()) {
            close(fd);
            return EXIT_FAILURE;
        }

        irrigation_ui_open(&ui);
    }

    bool needs_forecast = mode == MONITOR_AUTO ||
                          mode == MONITOR_DRY_RUN ||
                          ui.oled_fd >= 0;

    if (needs_forecast && forecast_worker_start() < 0)
        perror("start forecast worker");

    while (!stop_requested) {
        int raw;
        if (ads1115_read_raw(fd, &raw) < 0)
            break;
      
        printf("Soil moisture raw: %d\n", raw);

        struct irrigation_sample sample = { .soil_raw = raw };

        struct irrigation_decision decision = {0};

        /* Keep the soil reading and record whether the air readings are valid. */
        sample.air_valid =
            bme280_read_air(&sample.air_temperature, &sample.air_humidity) == 0;

        if (sample.air_valid) {
            printf("Air temperature: %.2f C | Air humidity: %.2f %%RH\n",
                   sample.air_temperature, sample.air_humidity);
        }


        if (mode == MONITOR_RAW) {
            irrigation_csv_write(&sample, time(NULL), "MEASURE", "raw_monitor");
        } else if (first_sample && mode != MONITOR_RELAY_TEST) {
            decision = (struct irrigation_decision){
                .action = "WAIT",
                .reason = "startup_sample"
            };
            irrigation_csv_write(&sample, time(NULL), decision.action,
                                 decision.reason);
        }

        /* Skip the first sample when checking whether the soil needs water. */
        if (mode != MONITOR_RAW && !first_sample) {
                bool dry = raw > 0 && soil_needs_water(raw, config->wet_raw, config->water_at_raw);

            /* Count consecutive dry readings and reset the count on a moist or invalid reading. */
            if (!dry)
                dry_samples = 0;
            else if (dry_samples < REQUIRED_DRY_SAMPLES)
                ++dry_samples;

            if (mode == MONITOR_DRY_RUN) {
                struct forecast_snapshot forecast = forecast_worker_read();
                decision = print_decision(raw, dry, dry_samples, &sample, &forecast);
            } else if (mode == MONITOR_AUTO) {
                if (run_auto_relay(&relay, &next_watering, &sample, dry,
                                   &dry_samples, config, &decision) < 0)
                    break;
            } else if (++checked_samples == REQUIRED_DRY_SAMPLES) {
                close(fd);

                if (dry_samples != REQUIRED_DRY_SAMPLES) {
                    puts("WAIT - three valid dry readings were not confirmed");
                    return EXIT_SUCCESS;
                }

                puts("DRY - running the two-second relay test");
                fflush(stdout);
                /* Replace this process with the relay test after confirming dry soil. */
                execl("/tmp/valve_test", "valve_test", (char *)NULL);
                perror("run /tmp/valve_test");
                return EXIT_FAILURE;
            }
        }

        if (ui_enabled)
            irrigation_ui_update(&ui, &sample, decision.action, decision.reason);

        first_sample = false;
        fflush(stdout);

        if (ui_enabled)
            irrigation_ui_wait(&ui, &sample, 2);
        else
            sleep(2);
    }

    int result = stop_requested ? EXIT_SUCCESS : EXIT_FAILURE;

    if (relay_close(&relay) < 0) {
        perror("switch relay off before exit");
        result = EXIT_FAILURE;
    }
    
    irrigation_ui_close(&ui);
    forecast_worker_stop();

    close(fd);
    return result;
}

/* Reads the command-line arguments and runs the selected mode. */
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

   /* Load the calibration and watering settings from the given config file. */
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

    /* Check a single soil reading supplied on the command line. */
    int current_raw;
    if (!parse_raw(argv[1], &current_raw)) {
        fputs("WAIT - invalid ADS1115 reading\n", stderr);
        return EXIT_FAILURE;
    }

    printf("Banana | soil raw: %d | watering threshold: %d\n",
           current_raw, config.water_at_raw);
    bool dry = current_raw > 0 &&
               soil_needs_water(current_raw, config.wet_raw, config.water_at_raw);
    print_decision(current_raw, dry, dry ? REQUIRED_DRY_SAMPLES : 0, NULL, NULL);
    return EXIT_SUCCESS;
}