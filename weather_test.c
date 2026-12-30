#include "weather_forecast.h"

#include <curl/curl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "Usage: %s FORECAST_JSON | --live\n", argv[0]);
        return EXIT_FAILURE;
    }

    struct forecast_summary summary;
    bool ok;

    if (strcmp(argv[1], "--live") == 0) {
        if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) {
            fputs("Could not initialize libcurl\n", stderr);
            return EXIT_FAILURE;
        }

        ok = weather_fetch(&summary);
        curl_global_cleanup();
    } else {
        ok = weather_read_file(argv[1], &summary);
    }

    if (!ok)
        return EXIT_FAILURE;

    printf("Hours read: %d\n", FORECAST_HOURS);
    printf("Max precipitation probability: %.0f%%\n", summary.max_probability);
    printf("Total precipitation: %.2f mm\n", summary.total_precipitation);
    return EXIT_SUCCESS;
}