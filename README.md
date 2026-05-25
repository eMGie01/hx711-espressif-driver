# HX711 Driver

Low-level HX711 driver for ESP-IDF, implemented as a small handle-based C module.
It is responsible only for configuring GPIO, detecting conversion readiness, reading
raw 24-bit ADC codes and selecting the next HX711 channel/gain mode.

The driver intentionally does not implement application-level measurement logic:
calibration, tare, filtering, averaging, unit conversion and domain-specific
interpretation should be handled by the application that consumes the raw ADC
codes.

## Features

- Handle-based API suitable for static allocation.
- Raw signed 24-bit ADC readout, sign-extended to `int32_t`.
- Support for HX711 channel/gain selection.
- Non-blocking reads when `timeoutMs` is set to `0`.
- Blocking reads with millisecond timeout when `timeoutMs` is non-zero.
- Optional DOUT negative-edge interrupt callback for data-ready notification.
- Critical-section protected bit-banged transfer.
- Runtime control through a small `ioctl` interface.

## Files

- `hx711.h` - public API, status codes, handle type and configuration constants.
- `hx711.c` - GPIO setup, optional DOUT interrupt callback, raw readout and ioctl
  implementation.

## Requirements

- ESP-IDF GPIO driver.
- ESP timer component.
- FreeRTOS, used for critical sections and timeout waits.
- A project-level build system entry that compiles `hx711.c` and exposes this
  directory as an include path.

## Public API

```c
hx711_StatusTypeDef hx711_Open(
    hx711_HandleTypeDef dev,
    gpio_num_t ioSck,
    gpio_num_t ioDout,
    uint8_t mode,
    uint32_t timeoutMs,
    hx711_CallbackTypeDef callback,
    void* arg
);

hx711_StatusTypeDef hx711_Close(hx711_HandleTypeDef dev);
hx711_StatusTypeDef hx711_Read(hx711_HandleTypeDef dev, int32_t* code);
hx711_StatusTypeDef hx711_Ioctl(hx711_HandleTypeDef dev, hx711_IoctlTypeDef request, void* arg);
```

The API follows an embedded `open` / `read` / `ioctl` / `close` style:

- `hx711_TypeDef` stores the driver instance state.
- `hx711_HandleTypeDef` is a pointer to that instance.
- Functions return `hx711_StatusTypeDef`; no function reports failures through
  global state.
- `hx711_Read()` returns the raw sign-extended 24-bit HX711 code as `int32_t`.

## Modes

The HX711 selects the next conversion channel and gain through extra SCK pulses
after the 24-bit read. The driver exposes those pulse counts directly:

| Constant | Pulses | Next conversion |
| --- | ---: | --- |
| `HX711_MODE_A128` | 25 | Channel A, gain 128 |
| `HX711_MODE_B32` | 26 | Channel B, gain 32 |
| `HX711_MODE_A64` | 27 | Channel A, gain 64 |

The mode is passed to `hx711_Open()` and can be changed later with
`HX711_IOCTL_SET_MODE`.

## Operating Modes

### Polling, Non-Blocking

Pass `timeoutMs = 0` and `callback = NULL` to `hx711_Open()`.

In this mode `hx711_Read()` checks whether DOUT is low. If a conversion is ready,
it reads and returns `HX711_ERR_OK`; otherwise it returns `HX711_ERR_NOT_RDY`.

```c
hx711_TypeDef sensor = {};
int32_t code = 0;

hx711_Open(&sensor, GPIO_NUM_3, GPIO_NUM_2, HX711_MODE_A128, 0, NULL, NULL);

if (hx711_Read(&sensor, &code) == HX711_ERR_OK)
{
    /* use raw code */
}
```

### Polling with Timeout

Pass `timeoutMs > 0` and `callback = NULL`.

In this mode `hx711_Read()` waits until DOUT goes low or the timeout expires.
While waiting it yields with `vTaskDelay(1)`, so it must be called from task
context.

```c
uint32_t timeoutMs = 100;
hx711_Open(&sensor, GPIO_NUM_3, GPIO_NUM_2, HX711_MODE_A128, timeoutMs, NULL, NULL);

hx711_StatusTypeDef res = hx711_Read(&sensor, &code);
```

### Interrupt Notification

Pass a non-NULL callback to `hx711_Open()`.

The driver configures a negative-edge interrupt on DOUT and invokes the callback
from the ISR when the HX711 reports data ready. The callback should stay short and
ISR-safe; typically it posts an event or notifies a task. The actual conversion
readout is still performed by `hx711_Read()` from task context.

```c
static void IRAM_ATTR sensorReadyCb(void* arg)
{
    /* notify user task */
}

hx711_Open(&sensor, GPIO_NUM_3, GPIO_NUM_2, HX711_MODE_A128, 0, sensorReadyCb, app);
```

When interrupt notification is enabled, `hx711_Read()` temporarily disables the
DOUT interrupt around the protected read and enables it again afterwards.

## Configuration Through Ioctl

`hx711_Ioctl()` supports small runtime configuration and inspection operations:

| Request | Argument type | Description |
| --- | --- | --- |
| `HX711_IOCTL_SET_TIMEOUT` | `uint32_t*` | Set read timeout in milliseconds. |
| `HX711_IOCTL_GET_TIMEOUT` | `uint32_t*` | Read current timeout. |
| `HX711_IOCTL_SET_MODE` | `uint8_t*` | Set HX711 channel/gain pulse mode. |
| `HX711_IOCTL_GET_MODE` | `uint8_t*` | Read current mode. |

Example:

```c
uint8_t mode = HX711_MODE_A64;
hx711_Ioctl(&sensor, HX711_IOCTL_SET_MODE, &mode);
```

## Timing and Concurrency

- Raw readout clocks 24 ADC bits and then sends the mode-selection pulses.
- The readout section is protected with `portENTER_CRITICAL()` /
  `portEXIT_CRITICAL()` to prevent corrupted bit-banged transfers.
- SCK is forced low before each read if needed.
- Timeout handling uses `esp_timer_get_time()`.
- Timeout polling uses `vTaskDelay(1)` and therefore expects FreeRTOS task
  context.

## Error Codes

| Code | Meaning |
| --- | --- |
| `HX711_ERR_OK` | Operation completed successfully. |
| `HX711_ERR_NODEV` | Device handle is `NULL`. |
| `HX711_ERR_INVAL` | Invalid argument, request or mode. |
| `HX711_ERR_HW` | GPIO validation, configuration or pin operation failed. |
| `HX711_ERR_ISR` | Interrupt handler registration/removal failed. |
| `HX711_ERR_TIMEOUT` | Data-ready timeout expired. |
| `HX711_ERR_NOT_RDY` | Conversion is not ready in non-blocking mode. |

## Dependencies

- ESP-IDF GPIO driver (`driver/gpio.h`)
- ESP timer (`esp_timer_get_time()`)
- ESP ROM delay (`esp_rom_delay_us()`)
- FreeRTOS critical sections and task delay

## Design Boundaries

This module intentionally does not:

- convert raw codes to physical units,
- store calibration constants,
- perform tare or offset management,
- filter or average samples,
- allocate tasks, queues or application-level events.

Those responsibilities belong to the application or to a higher-level measurement
library built on top of this driver.
