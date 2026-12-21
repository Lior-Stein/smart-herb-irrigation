#include "irrigation_config.h"

#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool load_irrigation_config(const char *path, struct irrigation_config *config)
{
    FILE *file = fopen(path, "r");
    if (file == NULL) {
        perror(path);
        return false;
    }

    struct irrigation_config loaded = {0};
    const struct {
        const char *name;
        int *value;
        int maximum;
    } settings[] = {
        { "wet_raw", &loaded.wet_raw, INT16_MAX },
        { "water_at_raw", &loaded.water_at_raw, INT16_MAX },
        { "water_seconds", &loaded.water_seconds, INT_MAX },
        { "cooldown_seconds", &loaded.cooldown_seconds, INT_MAX }
    };
    const size_t setting_count = sizeof settings / sizeof settings[0];

    char line[128];
    unsigned int line_number = 0;
    bool valid = true;

    while (fgets(line, sizeof line, file) != NULL) {
        ++line_number;
        const char *start = line + strspn(line, " \t\r\n");
        if (*start == '\0' || *start == '#')
            continue;

        char name[32];
        char number[64];
        char extra;
        if (sscanf(start, "%31[a-z_] = %63s %c", name, number, &extra) != 2) {
            valid = false;
            break;
        }

        size_t index = 0;
        while (index < setting_count && strcmp(name, settings[index].name) != 0)
            ++index;

        char *end;
        errno = 0;
        long value = strtol(number, &end, 10);
        if (index == setting_count || *settings[index].value != 0 ||
            end == number || *end != '\0' || errno == ERANGE ||
            value <= 0 || value > settings[index].maximum) {
            valid = false;
            break;
        }

        *settings[index].value = (int)value;
    }

    if (!valid) {
        fprintf(stderr, "%s:%u: invalid or duplicate setting\n", path, line_number);
    } else if (ferror(file)) {
        perror(path);
        valid = false;
    } else if (loaded.wet_raw == 0 || loaded.water_at_raw == 0 ||
               loaded.water_seconds == 0 || loaded.cooldown_seconds == 0 ||
               loaded.wet_raw == loaded.water_at_raw) {
        fprintf(stderr, "%s: missing setting or identical calibration readings\n", path);
        valid = false;
    }

    fclose(file);
    if (valid)
        *config = loaded;

    return valid;
}