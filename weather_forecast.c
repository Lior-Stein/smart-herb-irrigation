#include "weather_forecast.h"
#include <cjson/cJSON.h>
#include <stdio.h>
#include <curl/curl.h>
#include <stdlib.h>
#include <string.h>


static bool summarize_precipitation(const cJSON *hourly,
                                    struct forecast_summary *summary)
{
    const cJSON *probabilities =
        cJSON_GetObjectItemCaseSensitive(hourly, "precipitation_probability");
    const cJSON *amounts =
        cJSON_GetObjectItemCaseSensitive(hourly, "precipitation");

    if (!cJSON_IsArray(probabilities) || !cJSON_IsArray(amounts)) {
        fputs("Missing or invalid precipitation arrays\n", stderr);
        return false;
    }

    if (cJSON_GetArraySize(probabilities) != FORECAST_HOURS ||
        cJSON_GetArraySize(amounts) != FORECAST_HOURS) {
        fputs("Expected 24 entries in each precipitation array\n", stderr);
        return false;
    }

    struct forecast_summary result = {0};

    for (int i = 0; i < FORECAST_HOURS; ++i) {
        const cJSON *probability_item = cJSON_GetArrayItem(probabilities, i);
        const cJSON *amount_item = cJSON_GetArrayItem(amounts, i);

        if (!cJSON_IsNumber(probability_item) || !cJSON_IsNumber(amount_item)) {
            fprintf(stderr, "Invalid precipitation values at index %d\n", i);
            return false;
        }

        double probability = cJSON_GetNumberValue(probability_item);
        double amount = cJSON_GetNumberValue(amount_item);

        if (probability > result.max_probability)
            result.max_probability = probability;

        result.total_precipitation += amount;
    }

    *summary = result;
    return true;
}

bool weather_parse_json(const char *json, size_t length,
                        struct forecast_summary *summary)
{
    cJSON *root = cJSON_ParseWithLengthOpts(json, length + 1, NULL, true);
    if (root == NULL) {
        fputs("Invalid forecast JSON\n", stderr);
        return false;
    }

    const cJSON *hourly = cJSON_GetObjectItemCaseSensitive(root, "hourly");
    bool ok = false;

    if (cJSON_IsObject(hourly))
        ok = summarize_precipitation(hourly, summary);
    else
        fputs("Missing or invalid hourly forecast\n", stderr);

    cJSON_Delete(root);
    return ok;
}

enum { JSON_CAPACITY = 8192 };

static FILE *open_live_forecast(void)
{
    const char *url =
        "https://api.open-meteo.com/v1/forecast"
        "?latitude=32.92&longitude=35.30"
        "&hourly=precipitation_probability,precipitation"
        "&forecast_hours=24&timezone=Asia%2FJerusalem";

    const char *ca_bundle = getenv("IRRIGATION_CA_FILE");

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
        curl_easy_setopt(request, CURLOPT_NOSIGNAL, 1L) == CURLE_OK &&
        curl_easy_setopt(request, CURLOPT_CONNECTTIMEOUT_MS, 3000L) == CURLE_OK &&
        curl_easy_setopt(request, CURLOPT_TIMEOUT_MS, 5000L) == CURLE_OK &&
        curl_easy_setopt(request, CURLOPT_WRITEDATA, (void *)response) == CURLE_OK &&
        curl_easy_setopt(request, CURLOPT_TIMEOUT, 20L) == CURLE_OK &&
        curl_easy_setopt(request, CURLOPT_FAILONERROR, 1L) == CURLE_OK &&
        curl_easy_setopt(request, CURLOPT_MAXFILESIZE_LARGE,
                         (curl_off_t)(JSON_CAPACITY - 1)) == CURLE_OK;

    if (configured && ca_bundle != NULL && *ca_bundle != '\0')
        configured = curl_easy_setopt(request, CURLOPT_CAINFO, ca_bundle) == CURLE_OK;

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

static bool read_forecast_stream(FILE *file, struct forecast_summary *summary)
{
    char json[JSON_CAPACITY];
    size_t length = fread(json, 1, sizeof json, file);
    bool read_ok = !ferror(file);

    if (fclose(file) == EOF || !read_ok ||
        length == 0 || length == sizeof json ||
        memchr(json, '\0', length) != NULL) {
        fputs("Could not read a complete forecast JSON\n", stderr);
        return false;
    }

    json[length] = '\0';
    return weather_parse_json(json, length, summary);
}

bool weather_read_file(const char *path, struct forecast_summary *summary)
{
    FILE *file = fopen(path, "r");
    if (file == NULL) {
        perror(path);
        return false;
    }

    return read_forecast_stream(file, summary);
}

bool weather_fetch(struct forecast_summary *summary)
{
    FILE *file = open_live_forecast();
    return file != NULL && read_forecast_stream(file, summary);
}