#include "irrigation_csv.h"

#include <stdio.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

static const char csv_path[] = "/var/lib/irrigation/irrigation.csv";

void irrigation_csv_write(const struct irrigation_sample *sample,
                          time_t observed_at, const char *decision,
                          const char *reason)
{
    char timestamp[21] = "";
    struct tm utc;
    if (observed_at != (time_t)-1 && gmtime_r(&observed_at, &utc) != NULL) {
        if (strftime(timestamp, sizeof timestamp, "%Y-%m-%dT%H:%M:%SZ", &utc) == 0)
            timestamp[0] = '\0';
    }

    FILE *file = fopen(csv_path, "a");
    if (file == NULL) {
        perror(csv_path);
        return;
    }

    int fd = fileno(file);
    struct stat info;
    if (flock(fd, LOCK_EX) < 0 || fstat(fd, &info) < 0) {
        perror(csv_path);
        fclose(file);
        return;
    }

    bool ok = true;
    if (info.st_size == 0)
        ok = fputs("timestamp,soil_raw,air_temp_c,air_humidity_rh,decision,reason\n",
                   file) != EOF;

    if (ok && sample->air_valid) {
        ok = fprintf(file, "%s,%d,%.2f,%.2f,%s,%s\n", timestamp,
                     sample->soil_raw, sample->air_temperature,
                     sample->air_humidity, decision, reason) >= 0;
    } else if (ok) {
        ok = fprintf(file, "%s,%d,,,%s,%s\n", timestamp,
                     sample->soil_raw, decision, reason) >= 0;
    }

    if (fclose(file) == EOF || !ok)
        perror(csv_path);
}