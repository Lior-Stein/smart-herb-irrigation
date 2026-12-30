#ifndef WEATHER_FORECAST_H
#define WEATHER_FORECAST_H

#include <stdbool.h>
#include <stddef.h>

enum { FORECAST_HOURS = 24 };

struct forecast_summary {
    double max_probability;
    double total_precipitation;
};

/* json[length] must be '\0'. */
bool weather_parse_json(const char *json, size_t length,
                        struct forecast_summary *summary);

bool weather_read_file(const char *path, struct forecast_summary *summary);
bool weather_fetch(struct forecast_summary *summary);

#endif