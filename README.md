# Smart Herb Irrigation

An automated watering system for a potted banana plant, running on a Raspberry Pi 5 with Buildroot. It measures soil moisture, air temperature, and humidity, shows readings and decisions on an OLED, and uses a live forecast when deciding whether to water.

## Hardware

- Raspberry Pi 5 with an RTC backup battery
- Soil moisture probe connected through an ADS1115 ADC
- BME280 temperature and humidity sensor
- I²C OLED display and push button
- Relay-controlled water pump

## How it works

The main loop reads the sensors and updates the OLED. The button cycles through the **Measurements**, **Forecast**, and **Decision** pages. A background thread fetches the next 24 hours of forecast data from Open-Meteo over HTTPS using libcurl, parses it with cJSON, and shares the summary with the main loop. The worker refreshes the forecast every 10 minutes after a successful download and retries after 30 seconds following a failure.

Automatic watering requires three consecutive dry readings. A current forecast delays watering when the maximum precipitation probability is at least **60%** and the total predicted precipitation is at least **2 mm**. If a usable forecast is unavailable, the application can still make a decision from the soil reading.

| Mode | Behavior |
| --- | --- |
| `--monitor` | Display and log sensor readings. |
| `--dry-run CONFIG_PATH` | Evaluate and log irrigation decisions with the relay inactive. |
| `--auto CONFIG_PATH` | Evaluate irrigation and control the pump. |

The Buildroot package installs `/usr/bin/irrigation`, the calibration file at `/etc/irrigation.conf`, and the startup script at `/etc/init.d/S99irrigation`. At boot the script runs `/usr/bin/irrigation --auto /etc/irrigation.conf`. Measurements and decisions are appended to `/var/lib/irrigation/irrigation.csv`. Startup service output goes to `/tmp/irrigation.log`.

## Configuration

The demonstration settings were calibrated in the pot before and after watering.

```ini
wet_raw=12900
water_at_raw=16000
water_seconds=2
cooldown_seconds=30
```

## Test matrix

| ID | Test | Pass criterion | Observed result |
| --- | --- | --- | --- |
| H1 | ADS1115 and soil moisture | The program reads the ADC configuration and the raw value changes as the soil moistens. | Pass. The pot read about `16100` before watering and `12900` after drainage. |
| H2 | BME280 | The standalone program reports air temperature and relative humidity. | Pass. Both values appeared. |
| H3 | Button | Each physical press produces one event. | Pass. Each press was detected once. |
| H4 | OLED and page switching | The OLED responds at `0x3c`, shows `OLED OK`, and switches between `PAGE 1` and `PAGE 2` on button presses. | Pass. The message appeared and the button switched between the two pages. |
| H5 | Relay and pump | The relay switches on for about two seconds and then switches off. With the pump connected, water reaches the outlet. | Pass. The relay transitions and pump flow were observed. |
| F1 | Saved forecast | The program summarizes 24 hourly entries. | Pass. The saved forecast gave `93%` maximum probability and `5.80 mm` total. |
| F2 | Live forecast | The standalone utility fetches and summarizes a live 24-hour forecast. | Pass. The utility printed numeric forecast values. |
| S1 | Integrated measurements | The sensor readings update on the OLED. | Pass on the demonstration card. |
| S2 | Moist soil | The display shows `WAIT` and the CSV records `WAIT,soil_moist`. | Pass in dry-run and automatic mode. |
| S3 | Rain delay | A qualifying forecast produces `WAIT,rain_expected` and the relay remains off in automatic mode. | Pass in the controlled rain test. It logged zero `RELAY_ON` events. |
| S4 | Watering cycle and cooldown | The CSV records `RELAY_ON`, then `RELAY_OFF`, followed by cooldown. | Pass with a temporary test configuration. |
| S5 | RTC and startup | Time survives a power disconnect, the service starts in automatic mode, and the forecast appears when Wi-Fi is available. | Pass on the demonstration card. |
| B1 | Buildroot integration | The patch check passes on a fresh course tree and Buildroot produces `sdcard.img`. | Pass. The patch check and full build completed. |
| B2 | Boot the newly built image | The new card starts in automatic mode with the saved calibration and displays a live forecast. | Pending hardware verification. |

## Reproduce the tests

### 1. VM — clone both repositories and build the image (B1)

Clone both repositories into your home directory on the VM. If a repository is already cloned there, skip its clone command.

```sh
git clone https://github.com/Lior-Stein/smart-herb-irrigation.git \
  "$HOME/smart-herb-irrigation"
git clone https://github.com/Lior-Stein/smart-herb-irrigation-buildroot-patch.git \
  "$HOME/smart-herb-irrigation-buildroot-patch"
```

Use the original course archive. The example assumes it is in `~/Downloads`. Adjust the paths below if you saved the archive or cloned the patch repository elsewhere.

```sh
archive="$HOME/Downloads/rpi-buildroot-2026.08.tar.gz"
patch_file="$HOME/smart-herb-irrigation-buildroot-patch/0001-add-smart-herb-irrigation.patch"
build_dir=$(mktemp -d "$HOME/irrigation-buildroot.XXXXXX")
buildroot_tree="$build_dir/rpi-buildroot-2026.08"
buildroot_out="$buildroot_tree/output"

tar -xzf "$archive" -C "$build_dir" &&
cd "$buildroot_tree" &&
git apply --check "$patch_file" &&
git apply "$patch_file" &&
make BR2_EXTERNAL= raspberrypi5_irrigation_defconfig &&
make BR2_EXTERNAL= &&
ls -lh "$buildroot_out/images/sdcard.img"
```

Keep this VM terminal open so you can reuse `buildroot_out` in step 3.

### 2. Raspberry Pi — check the RTC and startup (S5, B2)

For B2, write the generated image to a test microSD card using **Use custom** in Raspberry Pi Imager. For S5, use the working demonstration card. Start with moist soil and disconnect the pump's power supply for the startup checks. The relay module can stay powered.

Use Minicom for the power-cycle test. Start with the RTC holding the correct UTC time. If the system clock is already correct and you need to set the RTC first, run `hwclock -w -u -f /dev/rtc0` once. Note the RTC reading, then shut down.

```sh
hwclock -r -u -f /dev/rtc0
poweroff
```

Wait for shutdown, disconnect the Pi's main power, leave the RTC battery connected, then reconnect power. Run these checks after boot, before setting the time or starting the service manually.

```sh
hwclock -r -u -f /dev/rtc0
date -u
dmesg | grep -i 'setting system clock'
ps | grep '[i]rrigation'
ip -4 addr show wlan0
tail -n 10 /tmp/irrigation.log
tail -n 8 /var/lib/irrigation/irrigation.csv
```

Check that time advanced across the power disconnect and that the boot log shows the RTC setting the system clock. Verify that the service is already running in `--auto`. Once Wi-Fi is connected, use the button to open the Forecast page and check for numeric `RAIN MAX` and `TOTAL` values. With moist soil, the Decision page should show `WAIT` and the CSV should record `WAIT,soil_moist`. For B2, also run `cat /etc/irrigation.conf` and compare its four values with the Configuration section above.

### 3. VM — build and copy the standalone tests (H1–H5, F1–F2)

Run this after the power-cycle check because the programs are copied to `/tmp` on the Pi. Use the Buildroot toolchain for the card under test. Reuse `buildroot_out` from step 1 or set it to the output directory of an existing build before running the block. Set `source_dir` to your application checkout and `pi_host` to the address reported by `ip -4 addr show wlan0` on the Pi.

```sh
buildroot_out=${buildroot_out:-"$HOME/buildroot-irrigation-out"}
source_dir="$HOME/smart-herb-irrigation"
pi_host=192.168.31.200  # Replace with the Pi address for this run.

irrigation_cc="$buildroot_out/host/bin/aarch64-linux-gcc"
test_bin=$(mktemp -d)

cd "$source_dir" &&
"$irrigation_cc" -Wall -Wextra ads1115_check.c ads1115.c \
  -o "$test_bin/ads1115_check" -li2c &&
"$irrigation_cc" -Wall -Wextra soil_moisture.c ads1115.c \
  -o "$test_bin/soil_moisture_ads" -li2c &&
"$irrigation_cc" -Wall -Wextra bme280_air_temp.c \
  -o "$test_bin/bme280_air" -li2c &&
"$irrigation_cc" -Wall -Wextra button_test.c \
  -o "$test_bin/button_test" -lgpiod &&
"$irrigation_cc" -Wall -Wextra oled_test.c oled.c button.c \
  -o "$test_bin/oled_test" -lgpiod &&
"$irrigation_cc" -Wall -Wextra valve_test.c relay.c \
  -o "$test_bin/valve_test" -lgpiod &&
"$irrigation_cc" -Wall -Wextra weather_test.c weather_forecast.c \
  -o "$test_bin/weather_test" -lcurl -lcjson &&
ssh "root@$pi_host" 'mkdir -p /tmp/irrigation-tests' &&
scp -p "$test_bin/"* "root@$pi_host:/tmp/irrigation-tests/"
```

### 4. Raspberry Pi — prepare and run the manual tests

Stop the service and wait for the irrigation process to exit so that each test has exclusive access to the hardware.

```sh
/etc/init.d/S99irrigation stop
ps | grep '[i]rrigation'
```

In the same Pi shell, set the paths and define two helpers for checking only the CSV entries written by the current test.

```sh
tests=/tmp/irrigation-tests
csv=/var/lib/irrigation/irrigation.csv
config=/etc/irrigation.conf
export IRRIGATION_CA_FILE=/etc/ssl/certs/ca-certificates.crt

mark_csv() {
    csv_before=0
    if [ -f "$csv" ]; then
        csv_before=$(wc -l < "$csv")
    fi
}

test_csv_rows() {
    tail -n "+$((csv_before + 1))" "$csv"
}
```

On the original demonstration card, use these paths in the same shell.

```sh
config=/root/irrigation-demo/irrigation-calibrated.conf
weather_dir=/root/irrigation-demo/irrigation-weather
export LD_LIBRARY_PATH="$weather_dir:$weather_dir/lib"
export IRRIGATION_CA_FILE="$weather_dir/irrigation-ca-bundle.crt"
```

Run one test at a time. Use `Ctrl+C` to exit a sampling program or a program waiting for button presses.

| ID | Command on the Pi | Action |
| --- | --- | --- |
| H1 | `"$tests/ads1115_check"` followed by `"$tests/soil_moisture_ads"` | Check that the ADC responds, then compare readings at two moisture levels. |
| H2 | `"$tests/bme280_air"` | Read temperature and relative humidity. |
| H3 | `"$tests/button_test"` | Press and release several times, counting one event per press. |
| H4 | `i2cdetect -y 1 0x3c 0x3d`, then `"$tests/oled_test"`, then `"$tests/oled_test" --button` | Check for `0x3c` in the scan and `OLED OK` on the display. Press the button to switch between `PAGE 1` and `PAGE 2`, then press `Ctrl+C`. |
| H5 | `"$tests/valve_test"` | Check the relay pulse with the pump supply disconnected. For the flow test, feed the pump with water, point the outlet into a measuring container, reconnect the pump supply, and repeat. |
| F2 | `"$tests/weather_test" --live` | Use a network connection, valid CA certificates, and a correct system clock. |
| S1 | `/usr/bin/irrigation --monitor` | Open the Measurements page and watch the readings update. |

For F1, create a synthetic fixture on the Pi. Both hourly arrays contain 24 entries. The expected maximum probability is `93%` and the expected total is `5.80 mm`.

```sh
cat > /tmp/forecast-test.json <<'JSON'
{
  "hourly": {
    "precipitation_probability": [
      93, 73, 68, 65, 63, 55, 55, 45, 40, 33, 30, 28,
      30, 20, 15, 20, 30, 33, 40, 70, 63, 48, 58, 53
    ],
    "precipitation": [
      2.0, 1.1, 0.9, 0.7, 0.3, 0.3, 0.3, 0.2, 0, 0, 0, 0,
      0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
    ]
  }
}
JSON

"$tests/weather_test" /tmp/forecast-test.json
```

### 5. Raspberry Pi — check irrigation decisions

**S2 — moist soil.** Place the probe in moist soil. Open the Decision page during the run and check for `WAIT`. Press `Ctrl+C` after observing the result, then inspect the rows from this run.

```sh
mark_csv
/usr/bin/irrigation --dry-run "$config"
```

After exiting, run the following check.

```sh
test_csv_rows | grep ',WAIT,soil_moist$'
```

**S3 — rain delay.** Use a live forecast that meets both rain thresholds. The offline fixture in F1 exercises the standalone parser. Start with moist soil and the pump supply disconnected. For each mode, wait until the Forecast page shows the qualifying values, then present a dry-soil reading. Look for `WAIT / RAIN EXPECTED` on the Decision page. Each mode runs in the foreground. Press `Ctrl+C` after observing the decision. Reset the probe to moist soil before starting the automatic run.

```sh
mark_csv
/usr/bin/irrigation --dry-run "$config"
```

After exiting dry-run mode, check the CSV.

```sh
test_csv_rows | grep ',WAIT,rain_expected$'
```

Start the automatic run.

```sh
mark_csv
/usr/bin/irrigation --auto "$config"
```

After exiting automatic mode, check the rain decision and count relay activations for that run.

```sh
test_csv_rows | grep ',WAIT,rain_expected$'
test_csv_rows | grep -c ',RELAY_ON,'
```

The count should be `0`, and the relay should stay off. If the live forecast does not meet both thresholds, mark this case as pending for that run.

**S4 — one watering cycle.** Use a forecast that allows watering and keep the pump supply disconnected. This temporary configuration treats a raw soil reading of `2` or higher as dry and provides time to observe the relay before the next cycle. Stop the test with `Ctrl+C` after one relay cycle and after observing cooldown on the display.

```sh
test_config=$(mktemp /tmp/irrigation-dry.XXXXXX)
cat > "$test_config" <<'CONFIG'
wet_raw=1
water_at_raw=2
water_seconds=2
cooldown_seconds=120
CONFIG

mark_csv
/usr/bin/irrigation --auto "$test_config"
```

After exiting, check the events and remove the temporary configuration.

```sh
test_csv_rows | grep -E ',RELAY_(ON|OFF),|,WAIT,cooldown'
rm -f "$test_config"
```

Check that `RELAY_ON` precedes `RELAY_OFF` and that a cooldown entry follows. After the tests, restore the normal hardware setup and start the service.

```sh
/etc/init.d/S99irrigation start
```