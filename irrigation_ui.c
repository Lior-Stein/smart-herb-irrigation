#define _POSIX_C_SOURCE 200809L

#include "irrigation_ui.h"
#include "irrigation_csv.h"
#include "oled.h"
#include "forecast_worker.h"
#include <stdbool.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>
#include <ctype.h>

enum { SCREEN_MEASUREMENTS, SCREEN_FORECAST, SCREEN_DECISION, SCREEN_COUNT };
enum { POLLS_PER_SECOND = 100 };

static bool show_lines(int fd, const char *first,
                       const char *second, const char *third)
{
    return oled_show_line(fd, 0, first) == 0 &&
           oled_show_line(fd, 1, second) == 0 &&
           oled_show_line(fd, 2, third) == 0;
}

static bool show_measurements(int fd, const struct irrigation_sample *sample)
{
    char soil[OLED_TEXT_COLUMNS + 1];
    char temperature[OLED_TEXT_COLUMNS + 1] = "TEMP --";
    char humidity[OLED_TEXT_COLUMNS + 1] = "HUM --";

    snprintf(soil, sizeof soil, "SOIL %d", sample->soil_raw);

    if (sample->air_valid) {
        snprintf(temperature, sizeof temperature, "TEMP %.1f C",
                 sample->air_temperature);
        snprintf(humidity, sizeof humidity, "HUM %.0f%%",
                 sample->air_humidity);
    }

    return show_lines(fd, soil, temperature, humidity);
}

static bool show_forecast(int fd)
{
    struct forecast_snapshot snapshot = forecast_worker_read();

    if (snapshot.status == FORECAST_LOADING)
        return show_lines(fd, "FORECAST 24H", "LOADING", "");

    if (snapshot.status == FORECAST_UNAVAILABLE)
        return show_lines(fd, "FORECAST 24H", "NO DATA", "");

    char probability[OLED_TEXT_COLUMNS + 1];
    char total[OLED_TEXT_COLUMNS + 1];

    snprintf(probability, sizeof probability, "RAIN MAX %.0f%%",
             snapshot.summary.max_probability);
    snprintf(total, sizeof total, "TOTAL %.2f MM",
             snapshot.summary.total_precipitation);

    const char *title = snapshot.status == FORECAST_OLD
                          ? "OLD FORECAST 24H"
                          : "FORECAST 24H";

    return show_lines(fd, title, probability, total);
}

static void format_decision_label(char *label, const char *text)
{
    snprintf(label, OLED_TEXT_COLUMNS + 1, "%s", text);
    for (char *ch = label; *ch != '\0'; ++ch) {
        if (*ch == '_')
            *ch = ' ';
        else
            *ch = (char)toupper((unsigned char)*ch);
    }
}

static bool show_decision(const struct irrigation_ui *ui)
{
    if (ui->decision == NULL || ui->reason == NULL)
        return show_lines(ui->oled_fd, "DECISION", "MONITOR ONLY", "");

    char action[OLED_TEXT_COLUMNS + 1];
    char reason[OLED_TEXT_COLUMNS + 1];

    format_decision_label(action, ui->decision);
    format_decision_label(reason, ui->reason);

    return show_lines(ui->oled_fd, "DECISION", action, reason);
}

static void draw_screen(struct irrigation_ui *ui,
                        const struct irrigation_sample *sample)
{
    if (ui->oled_fd < 0)
        return;

    bool ok;
    switch (ui->page) {
    case SCREEN_FORECAST:
        ok = show_forecast(ui->oled_fd);
        break;
    case SCREEN_DECISION:
        ok = show_decision(ui);
        break;
    default:
        ok = show_measurements(ui->oled_fd, sample);
        break;
    }

    if (!ok) {
        perror("update OLED");
        irrigation_ui_close(ui);
    }
}

void irrigation_ui_open(struct irrigation_ui *ui)
{
    *ui = (struct irrigation_ui){.oled_fd = oled_open()};
    if (ui->oled_fd < 0) {
        perror("open OLED");
        return;
    }

    if (button_open(&ui->button) < 0)
        perror("open display button");
}

void irrigation_ui_update(struct irrigation_ui *ui,
                          const struct irrigation_sample *sample,
                          const char *decision, const char *reason)
{
    ui->decision = decision;
    ui->reason = reason;
    draw_screen(ui, sample);
}

void irrigation_ui_wait(struct irrigation_ui *ui,
                        const struct irrigation_sample *sample,
                        unsigned int seconds)
{
    if (ui->button.line == NULL) {
        sleep(seconds);
        return;
    }

    const struct timespec delay = {
        .tv_nsec = 1000000000L / POLLS_PER_SECOND
    };

    for (unsigned int i = 0; i < seconds * POLLS_PER_SECOND; ++i) {
        if (ui->button.line != NULL) {
            int pressed = button_poll_press(&ui->button);
            if (pressed < 0) {
                perror("read display button");
                button_close(&ui->button);
            } else if (pressed == 1) {
                ui->page = (ui->page + 1) % SCREEN_COUNT;
                draw_screen(ui, sample);
            }
        }

        nanosleep(&delay, NULL);
    }
}

void irrigation_ui_close(struct irrigation_ui *ui)
{
    button_close(&ui->button);
    if (ui->oled_fd >= 0) {
        close(ui->oled_fd);
        ui->oled_fd = -1;
    }
}