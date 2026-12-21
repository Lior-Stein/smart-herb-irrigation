CFLAGS ?= -Wall -Wextra

TARGET := irrigation
SOURCES := main.c irrigation_config.c bme280_air_temp.c irrigation_csv.c
HEADERS := irrigation_config.h bme280_air.h irrigation_csv.h

.PHONY: all clean

all: $(TARGET)

$(TARGET): $(SOURCES) $(HEADERS) Makefile
	$(CC) $(CPPFLAGS) -DBME280_LIBRARY $(CFLAGS) $(LDFLAGS) \
		$(SOURCES) -o $@ -li2c -lgpiod $(LDLIBS)

clean:
	$(RM) -- $(TARGET)