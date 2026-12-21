#ifndef IRRIGATION_CSV_H
#define IRRIGATION_CSV_H

#include <stdbool.h>
#include <time.h>

struct irrigation_sample {
    int soil_raw;
    bool air_valid;
    double air_temperature;
    double air_humidity;
};

void irrigation_csv_write(const struct irrigation_sample *sample,
                          time_t observed_at, const char *decision,
                          const char *reason);

#endif