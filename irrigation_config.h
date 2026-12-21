#ifndef IRRIGATION_CONFIG_H
#define IRRIGATION_CONFIG_H

#include <stdbool.h>

struct irrigation_config {
    int wet_raw;
    int water_at_raw;
    int water_seconds;
    int cooldown_seconds;
};

bool load_irrigation_config(const char *path, struct irrigation_config *config);

#endif