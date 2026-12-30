#ifndef OLED_H
#define OLED_H

#include <stdint.h>

enum { OLED_TEXT_COLUMNS = 21 };

int oled_open(void);
int oled_show_line(int fd, uint8_t page, const char *text);

#endif