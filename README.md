# f446-scd41

Small I2C driver for the Sensirion SCD41 CO2 sensor, running on a
NUCLEO-F446RE (STM32F446RE, Cortex-M4) with STM32CubeIDE and the HAL.

Result: the non-blocking driver brings the MCU current from about 17.5 mA (busy-wait blocking driver) to about 8.0 mA,
with the CPU busy about 0.12 % of the time (see Measured current and CPU time below).

There are two drivers:

- `Core/Src/scd41.c`, `Core/Inc/scd41.h`: blocking driver (simple, uses `HAL_Delay`).
- `Core/Src/scd41_async.c`, `Core/Inc/scd41_async.h`: non-blocking driver
  (I2C interrupts and a TIM6 one-shot timer). The CPU sleeps (`__WFI`) between events.

`Core/Src/main.c` is a demo that uses the non-blocking driver and prints the
result over the ST-LINK virtual COM port.

## Features

- Periodic measurement mode (new sample every 5 s)
- CRC-8 check (polynomial 0x31, init 0xFF) on every word read from the sensor
- Every function returns a status code (`OK`, `BUS`, `CRC`, `PARAM`, `INVALID`, `NODATA`)
- Data-ready polling before each read
- Conversion to integers (centi-degrees, centi-percent), so `printf` does not need float support
- Non-blocking driver: every phase is guarded by a timeout (TIM6, 50 ms for TX and RX)
- Warm-up: after every sensor start the first samples within `WARMUP_MS` (60 s, so 12 samples at the 5 s period; the count follows `MEASUREMENT_PERIOD_MS`) are still printed, with `warmup N` at the end of the line, N counts down to 0
  (Sensirion recommends discarding the first readings after a power cycle)
- Firmware version (`Core/Inc/version.h`), printed at boot with the build time and again with the sensor serial
- Status LED (LD2, no timers): blink patterns show the CO2 level, an error or a recovery in progress (see Status LED below)
- Optional UART log (`LOG_ENABLE` in `log.h`); with 0 there is no output, `log.c` is not compiled and USART2 is de-initialised at start (`HAL_UART_DeInit`) to save power

## Failure handling

- Error in an init step (STOP, REINIT, SERIAL, START): wait `INIT_RETRY_MS` (500 ms), then start the init sequence again.
- 5 errors in a row: the I2C peripheral is re-initialised and the sequence starts again.
- The sensor answers but data-ready stays 0 for more than 10 s: `NODATA`, then STOP, REINIT and a new START.
  After `NO_DATA_RESTART_LIMIT` (3) such restarts in a row the demo does `NVIC_SystemReset()`.
- The log stays short while the sensor is stuck: the first error of a streak, then one line
  `stuck: N restart attempts` per `LOG_STUCK_EVERY` (10) attempts, and `recovered after N restart attempts`
  when the sensor comes back.

## Status LED

LD2 is driven from the main loop (`status_led.c`), without timers. Each pattern is a list of on/off times:

| State | Pattern |
|---|---|
| CO2 below 1000 ppm | 1 blink, 50 ms |
| CO2 from 1000 ppm | 2 blinks, 50 ms on, 150 ms off |
| CO2 from 2000 ppm | 3 blinks, 50 ms on, 150 ms off |
| Error | 600 ms on |
| Recovering | 4 blinks, 80 ms on, 80 ms off |

While the bus is held low, new error and recovery events restart the pattern, so the LED is on almost all the time.
It adds about 2 mA when lit. The thresholds are `STATUS_LED_CO2_MID_PPM` and `STATUS_LED_CO2_HIGH_PPM`.

## Measured current and CPU time

MCU current only (NUCLEO jumper JP6 replaced by a 22 ohm shunt), 84 MHz, `__WFI` sleep between events (not Stop mode).
Measured with a logic analyzer analog channel; the sensor module is powered from the 3V3 pin, not through the shunt.

| Build | Level between events | Peak | CPU busy |
|---|---|---|---|
| Blocking, busy wait (`WAIT_SLEEP 0` in `scd41.h`) | about 17.5 mA | about 25.5 mA | about 100 % |
| Blocking, sleep in the wait (`WAIT_SLEEP 1`) | about 9.1 mA | about 26 mA | up to about 11 % (rough) |
| Non-blocking (interrupts + TIM6) | about 8.0 mA | about 17.5 mA | about 0.12 % (6.2 ms of each 5 s cycle, from the bus trace) |

The absolute accuracy is about +-1 mA (22 ohm shunt with 5 % tolerance, 4.88 mV analyzer step). It is a static error:
all builds were measured on the same setup, so the differences between them are more reliable than the absolute values.

SWV statistical profiling (STM32CubeIDE) of the three builds:

| Build | Where the samples are |
|---|---|
| Blocking, busy wait (`WAIT_SLEEP 0`) | `HAL_GetTick` 55.0 %, `HAL_Delay` 44.8 %: the CPU spins in the delay (about 96,700 samples) |
| Blocking, sleep in the wait (`WAIT_SLEEP 1`) | outside any function 80.4 %, UART log wait 8.2 %, `HAL_GetTick` 5.0 %, I2C waits about 5 % (280 samples) |
| Non-blocking (interrupts + TIM6) | outside any function 82.9 %, UART log wait 16.8 %, `HAL_GetTick` 0.3 % (327 samples) |

The percentages are shares of the samples, not of time. The core seems to produce few samples while it sleeps (a few hundred against about 96,700 for the busy-wait build),
and the windows are short and may include the start-up log, so the UART share is probably overstated. One log line (about 45 characters at 115200 baud) takes about 4 ms per cycle.
With `LOG_ENABLE 0` that tail is gone.

![SWV, blocking build, busy wait](docs/img/swv-blocking-busy-wait.png)
![SWV, blocking build, sleep in the wait](docs/img/swv-blocking-sleep-in-wait.png)
![SWV, non-blocking build](docs/img/swv-non-blocking.png)

![Blocking build: MCU current stays high](docs/img/current-blocking.png)
![Non-blocking build: MCU current between events is low](docs/img/current-interrupt.png)

## Hardware

![The bench: NUCLEO-F446RE, SCD41 module, logic analyzer, serial terminal](docs/img/bench-overview.jpg)

![NUCLEO-F446RE with the SCD41 module and the IDD header (JP6) wired to the shunt](docs/img/board-wiring.jpg)

| Signal | NUCLEO-F446RE pin |
|---|---|
| SCL | PB8 (Arduino D15) |
| SDA | PB9 (Arduino D14) |
| VDD | 3V3 |
| GND | GND |

The sensor address is 0x62. The sensor module in my setup has the pull-up
resistors on board. Do not connect the sensor lines to 5 V.

Notes from debugging:

- The sensor draws current peaks of about 175 to 205 mA at 3.3 V during a
  measurement. A poor solder joint or thin wire on VDD or GND can drop the
  supply below the 2.4 V minimum: the sensor then still answers on I2C but
  never gets a measurement (data-ready stays 0).
- Do not remove the sensor supply while SDA and SCL are connected. Reset the
  whole board (unplug USB) instead.

## CubeMX settings (for the non-blocking driver)

- I2C1: 100 kHz, NVIC: enable the I2C1 event and error interrupts.
- TIM6: activated, NVIC: enable the TIM6 global interrupt. Prescaler and period do not matter, the driver sets them.
- Leave SysTick as it is.
- Unused peripherals (ADC1, SPI2, TIM2, USART6) are de-initialised at the start of `main` (user code section), so a new code generation does not undo this.

Serial output: USART2 (ST-LINK virtual COM port), 115200 8N1.

## Build

Open the project folder with STM32CubeIDE (File > Open Projects from File
System) and build the Debug configuration.

## Example output

```
fw 1.2.0  built Dec 12 2026 21:18:58
reset: PIN
init: OK  serial=<12 hex digits>  fw=1.2.0
CO2=541 ppm  T=19.21 C  RH=55.49 %  waited=0
```

## License

The SCD41 drivers and the demo application (`Core/Src/scd41.c`,
`Core/Inc/scd41.h`, `Core/Src/scd41_async.c`, `Core/Inc/scd41_async.h`,
`Core/Src/log.c`, `Core/Inc/log.h`, `Core/Src/main.c`) are released under the MIT license,
see `LICENSE`. The STM32 HAL and CMSIS code in `Drivers/` and the files
generated by STM32CubeMX keep their original licenses (see the
`LICENSE.txt` files next to them).
