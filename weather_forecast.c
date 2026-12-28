#include "weather_forecast.h"

#include <cjson/cJSON.h>
#include <stdio.h>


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
