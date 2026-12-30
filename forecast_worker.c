#define _POSIX_C_SOURCE 200809L

#include "forecast_worker.h"

#include <curl/curl.h>
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdbool.h>

enum {
    REFRESH_SECONDS = 600,
    RETRY_SECONDS = 30
};

static pthread_t worker;
static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t wake;
static bool started;
static bool stopping;
static struct forecast_snapshot latest;

static void *forecast_loop(void *arg)
{
    (void)arg;
    pthread_mutex_lock(&mutex);

    while (!stopping) {
        /* Let the main thread read the last forecast during the request. */
        pthread_mutex_unlock(&mutex);
        struct forecast_summary summary;
        bool ok = weather_fetch(&summary);
        struct timespec next;
        bool clock_ok = clock_gettime(CLOCK_MONOTONIC, &next) == 0;
        pthread_mutex_lock(&mutex);

        int wait_seconds = RETRY_SECONDS;

        if (ok && clock_ok) {
            latest = (struct forecast_snapshot){
                .status = FORECAST_READY,
                .summary = summary,
                .received_at = next.tv_sec
            };
        wait_seconds = REFRESH_SECONDS;
        } else if (latest.status == FORECAST_READY ||
                   latest.status == FORECAST_OLD) {
            latest.status = FORECAST_OLD;
        } else {
            latest.status = FORECAST_UNAVAILABLE;
        }

        if (stopping || !clock_ok)
            break;

        next.tv_sec += wait_seconds;
        int error;
        do {
            error = pthread_cond_timedwait(&wake, &mutex, &next);
        } while (error == 0 && !stopping);

        if (error != ETIMEDOUT)
            break;
    }

    pthread_mutex_unlock(&mutex);
    return NULL;
}

int forecast_worker_start(void)
{
    if (started)
        return 0;

    latest = (struct forecast_snapshot){0};
    if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) {
        errno = EIO;
        return -1;
    }

    pthread_condattr_t attr;
    int error = pthread_condattr_init(&attr);
    if (error != 0)
        goto fail_curl;

    error = pthread_condattr_setclock(&attr, CLOCK_MONOTONIC);
    if (error == 0)
        error = pthread_cond_init(&wake, &attr);
    pthread_condattr_destroy(&attr);
    if (error != 0)
        goto fail_curl;

    /* The worker inherits this mask. The main thread handles shutdown. */
    sigset_t blocked, previous;
    sigemptyset(&blocked);
    sigaddset(&blocked, SIGINT);
    sigaddset(&blocked, SIGTERM);
    sigaddset(&blocked, SIGPIPE);

    error = pthread_sigmask(SIG_BLOCK, &blocked, &previous);
    if (error != 0)
        goto fail_cond;

    latest.status = FORECAST_LOADING;
    stopping = false;
    error = pthread_create(&worker, NULL, forecast_loop, NULL);
    pthread_sigmask(SIG_SETMASK, &previous, NULL);
    if (error != 0)
        goto fail_cond;

    started = true;
    return 0;

fail_cond:
    latest.status = FORECAST_UNAVAILABLE;
    pthread_cond_destroy(&wake);
fail_curl:
    curl_global_cleanup();
    errno = error;
    return -1;
}

struct forecast_snapshot forecast_worker_read(void)
{
    pthread_mutex_lock(&mutex);
    struct forecast_snapshot snapshot = latest;
    pthread_mutex_unlock(&mutex);

    struct timespec now;
    if (snapshot.status == FORECAST_READY &&
        clock_gettime(CLOCK_MONOTONIC, &now) == 0 &&
        now.tv_sec - snapshot.received_at > 2 * REFRESH_SECONDS)
        snapshot.status = FORECAST_OLD;

    return snapshot;
}

void forecast_worker_stop(void)
{
    if (!started)
        return;

    pthread_mutex_lock(&mutex);
    stopping = true;
    pthread_cond_signal(&wake);
    pthread_mutex_unlock(&mutex);

    pthread_join(worker, NULL);
    started = false;
    pthread_cond_destroy(&wake);
    curl_global_cleanup();
}