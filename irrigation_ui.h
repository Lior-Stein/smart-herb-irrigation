#ifndef IRRIGATION_UI_H
#define IRRIGATION_UI_H

#include "button.h"

struct irrigation_sample;

struct irrigation_ui {
    int oled_fd;
    struct button button;
    unsigned int page;
    const char *decision;
    const char *reason;
};

void irrigation_ui_open(struct irrigation_ui *ui);
void irrigation_ui_update(struct irrigation_ui *ui,
                          const struct irrigation_sample *sample,
                          const char *decision, const char *reason);
void irrigation_ui_wait(struct irrigation_ui *ui,
                        const struct irrigation_sample *sample,
                        unsigned int seconds);
void irrigation_ui_close(struct irrigation_ui *ui);

#endif