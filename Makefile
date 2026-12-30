CFLAGS ?= -Wall -Wextra

TARGET := irrigation
SOURCES := main.c ads1115.c irrigation_config.c bme280_air_temp.c irrigation_csv.c relay.c oled.c button.c irrigation_ui.c weather_forecast.c forecast_worker.c
HEADERS := ads1115.h irrigation_config.h bme280_air.h irrigation_csv.h relay.h oled.h button.h irrigation_ui.h weather_forecast.h forecast_worker.h

.PHONY: all clean

all: $(TARGET)

$(TARGET): $(SOURCES) $(HEADERS) Makefile
	$(CC) $(CPPFLAGS) -DBME280_LIBRARY $(CFLAGS) -pthread $(LDFLAGS) \
		$(SOURCES) -o $@ -li2c -lgpiod -lcurl -lcjson $(LDLIBS)

clean:
	$(RM) -- $(TARGET)