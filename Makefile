CFLAGS ?= -Wall -Wextra

TARGET := irrigation
SOURCES := main.c ads1115.c irrigation_config.c bme280_air_temp.c irrigation_csv.c relay.c
HEADERS := ads1115.h irrigation_config.h bme280_air.h irrigation_csv.h relay.h

.PHONY: all clean

all: $(TARGET)

$(TARGET): $(SOURCES) $(HEADERS) Makefile
	$(CC) $(CPPFLAGS) -DBME280_LIBRARY $(CFLAGS) $(LDFLAGS) \
		$(SOURCES) -o $@ -li2c -lgpiod $(LDLIBS)

clean:
	$(RM) -- $(TARGET)