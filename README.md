# Temperature

ESP32 firmware that reads temperature from two sources—a thermistor (ADC) and a DHT11—and shows the results on a serial monitor and an I2C LCD.

## Overview

- **T1**: Temperature from a thermistor on an ADC channel (Steinhart–Hart style conversion), in °F.
- **T2**: Temperature from a DHT11 sensor, in °F.
- **Humidity**: Relative humidity from the DHT11, in %.

Readings are printed over UART every 2 seconds and, if an I2C LCD is present, shown on a 2-line display (e.g. `T1:72.5 T2:68 F` on line 1, `Humidity: 45%` on line 2).

## Hardware

| Component        | Role                                      |
|-----------------|-------------------------------------------|
| **ESP32**       | Main MCU (ESP-IDF)                        |
| **Thermistor**  | Analog temp sensor on ADC pin (voltage divider) |
| **DHT11**       | Digital temp + humidity sensor            |
| **I2C LCD**     | HD44780-compatible 16×2 LCD with PCF8574 I²C backpack (e.g. 0x27) |

## Pinout

| GPIO | Function              | Notes                    |
|------|------------------------|--------------------------|
| 4    | ADC (thermistor)       | Analog input, 0–3.3 V    |
| 13   | DHT11 data             | Single-wire protocol     |
| 21   | I2C SDA (LCD)          | 100 kHz                  |
| 22   | I2C SCL (LCD)          | 100 kHz                  |

UART0 is used for debug output (e.g. 115200 baud).

## Build & Run

Requires [ESP-IDF](https://docs.espressif.com/projects/esp-idf/en/latest/esp32/get-started/).

```bash
# Set up ESP-IDF (e.g. . $IDF_PATH/export.sh)
idf.py set-target esp32
idf.py build
idf.py -p <PORT> flash monitor
```

Replace `<PORT>` with your serial port (e.g. `/dev/cu.usbserial-*` on macOS, `COM3` on Windows).

## Configuration

Defines in `main/main.c`:

- `PIN_ANALOG_IN` (4) – thermistor ADC pin  
- `DHT_PIN` (13) – DHT11 data pin  
- `LCD_SDA_GPIO` / `LCD_SCL_GPIO` (21, 22) – I2C for LCD  
- `LCD_I2C_ADDR` (0x27) – I2C address of the backpack  
- `VREF` (3.3) – ADC reference voltage for thermistor math  

Thermistor math assumes a 10 kΩ NTC and β ≈ 3950 K; adjust the Steinhart–Hart expression if your part differs.

## LCD (4-bit I2C)

The LCD is driven in 4-bit mode over I2C. Each command or data byte is sent as two nibbles (high then low) with Enable pulses so the HD44780 latches the nibbles and reconstructs the full byte. If the LCD is not connected or init fails, the app still runs and only skips the LCD output; UART output is unchanged.

