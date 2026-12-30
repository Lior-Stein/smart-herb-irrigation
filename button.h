#ifndef BUTTON_H
#define BUTTON_H

struct gpiod_chip;
struct gpiod_line;

struct button {
    struct gpiod_chip *chip;
    struct gpiod_line *line;
    int stable;
    unsigned int count;
};

int button_open(struct button *button);
int button_poll_press(struct button *button);
void button_close(struct button *button);

#endif