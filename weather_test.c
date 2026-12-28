#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include "weather_forecast.h"
#include <curl/curl.h>
#include <string.h>

enum { JSON_CAPACITY = 8192 };

static FILE *open_live_forecast(void)
{
    const char *url =
        "https://api.open-meteo.com/v1/forecast"
        "?latitude=32.92&longitude=35.30"
        "&hourly=precipitation_probability,precipitation"
        "&forecast_hours=24&timezone=Asia%2FJerusalem";
    const char *ca_bundle =
        "/tmp/irrigation-weather/irrigation-ca-bundle.crt";

    FILE *response = tmpfile();
    if (response == NULL) {
        perror("Create temporary forecast file");
        return NULL;
    }

    CURL *request = curl_easy_init();
    if (request == NULL) {
        fputs("Could not initialize forecast request\n", stderr);
        goto fail;
    }

    bool configured =
        curl_easy_setopt(request, CURLOPT_URL, url) == CURLE_OK &&
        curl_easy_setopt(request, CURLOPT_CAINFO, ca_bundle) == CURLE_OK &&
        curl_easy_setopt(request, CURLOPT_WRITEDATA, (void *)response) == CURLE_OK &&
        curl_easy_setopt(request, CURLOPT_TIMEOUT, 20L) == CURLE_OK &&
        curl_easy_setopt(request, CURLOPT_FAILONERROR, 1L) == CURLE_OK &&
        curl_easy_setopt(request, CURLOPT_MAXFILESIZE_LARGE,
                         (curl_off_t)(JSON_CAPACITY - 1)) == CURLE_OK;

    if (!configured) {
        fputs("Could not configure forecast request\n", stderr);
        curl_easy_cleanup(request);
        goto fail;
    }

    CURLcode result = curl_easy_perform(request);
    curl_easy_cleanup(request);

    if (result != CURLE_OK) {
        fprintf(stderr, "Download forecast: %s\n", curl_easy_strerror(result));
        goto fail;
    }

    if (fseek(response, 0, SEEK_SET) != 0) {
        perror("Return to start of forecast");
        goto fail;
    }

    return response;

fail:
    fclose(response);
    return NULL;
}

static bool read_forecast_json(const char *source, char json[JSON_CAPACITY],
                               size_t *length)
{
    bool live = strcmp(source, "--live") == 0;
    FILE *file = live ? open_live_forecast() : fopen(source, "r");
    if (file == NULL) {
        if (!live)
            perror(source);
        return false;
    }

    size_t bytes_read = fread(json, 1, JSON_CAPACITY, file);
    bool read_ok = !ferror(file);

    if (fclose(file) == EOF || !read_ok ||
        bytes_read == 0 || bytes_read == JSON_CAPACITY) {
        fputs("Could not read the forecast file\n", stderr);
        return false;
    }

    json[bytes_read] = '\0';
    *length = bytes_read;
    return true;
}


int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "Usage: %s FORECAST_JSON | --live\n", argv[0]);
        return EXIT_FAILURE;
    }

    char json[JSON_CAPACITY];
    size_t length;
    if (!read_forecast_json(argv[1], json, &length))
        return EXIT_FAILURE;

    printf("Read %zu bytes\n", length);

    struct forecast_summary summary;
    if (!weather_parse_json(json, length, &summary))
        return EXIT_FAILURE;

    printf("Hours read: %d\n", FORECAST_HOURS);
    printf("Max precipitation probability: %.0f%%\n", summary.max_probability);
    printf("Total precipitation: %.2f mm\n", summary.total_precipitation);
    return EXIT_SUCCESS;
}