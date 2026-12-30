#ifndef FORECAST_WORKER_H
#define FORECAST_WORKER_H

#include <time.h>

#include "weather_forecast.h"

enum forecast_status {
    FORECAST_UNAVAILABLE,
    FORECAST_LOADING,
    FORECAST_READY,
    FORECAST_OLD
};

struct forecast_snapshot {
    enum forecast_status status;
    struct forecast_summary summary;
    time_t received_at;
};

int forecast_worker_start(void);
struct forecast_snapshot forecast_worker_read(void);
void forecast_worker_stop(void);

#endif