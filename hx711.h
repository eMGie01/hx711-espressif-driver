/**
 * @file hx711.h
 * @author Marek Galeczka (marek.galeczka@outlook.com)
 * @brief Low-level ESP-IDF driver for the HX711 24-bit ADC.
 * @version 0.2
 * @date 2026-05-12
 * 
 * @copyright Copyright (c) 2026
 * 
 * This module provides a small handle-based C API for the HX711 load-cell ADC.
 * It configures the GPIO pins, reads raw 24-bit conversion codes and selects
 * the HX711 channel/gain mode for the next conversion.
 *
 * The driver intentionally returns raw ADC codes only. Calibration, tare,
 * filtering, averaging and conversion to physical units should be implemented
 * above this layer.
 */

#ifndef HX711_H
#define HX711_H

#include "driver/gpio.h"
#include "freertos/portmacro.h"

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Channel A with gain 128.
 *
 * This value is the total number of SCK pulses sent during a complete read
 * transaction: 24 data clocks plus 1 mode-selection clock.
 */
#define HX711_MODE_A128 25

/**
 * @brief Channel B with gain 32.
 *
 * This value is the total number of SCK pulses sent during a complete read
 * transaction: 24 data clocks plus 2 mode-selection clocks.
 */
#define HX711_MODE_B32  26

/**
 * @brief Channel A with gain 64.
 *
 * This value is the total number of SCK pulses sent during a complete read
 * transaction: 24 data clocks plus 3 mode-selection clocks.
 */
#define HX711_MODE_A64  27

/**
 * @brief Data-ready callback type.
 *
 * When a callback is provided to hx711_Open(), the driver registers a GPIO
 * interrupt on the HX711 DOUT pin and calls this function from ISR context when
 * a falling edge is detected.
 *
 * The callback must be ISR-safe and should return quickly. Use it to notify a
 * task, set an event or enqueue a lightweight signal. Do not perform the HX711
 * readout directly from the callback.
 *
 * @param arg User argument passed to hx711_Open().
 */
typedef void (*hx711_CallbackTypeDef)(void* arg);

/**
 * @brief Driver status and error codes.
 */
typedef enum hx711_StatusTypeDef
{
    /** Operation completed successfully. */
    HX711_ERR_OK = 0,

    /** Device handle is NULL. */
    HX711_ERR_NODEV = -1,

    /** Invalid argument, request or mode. */
    HX711_ERR_INVAL = -2,

    /** GPIO validation, configuration or pin operation failed. */
    HX711_ERR_HW = -3,

    /** GPIO interrupt setup, removal or control failed. */
    HX711_ERR_ISR = -4,

    /** Timeout expired while waiting for DOUT to indicate data ready. */
	HX711_ERR_TIMEOUT = -5,

    /** Conversion is not ready in non-blocking mode. */
	HX711_ERR_NOT_RDY = -6,

} hx711_StatusTypeDef;

/**
 * @brief Runtime configuration requests for hx711_Ioctl().
 */
typedef enum hx711_IoctlTypeDef 
{
    /** Set read timeout in milliseconds. Argument type: uint32_t*. */
	HX711_IOCTL_SET_TIMEOUT = 1,

    /** Get read timeout in milliseconds. Argument type: uint32_t*. */
	HX711_IOCTL_GET_TIMEOUT = 2,

    /** Set HX711 channel/gain mode. Argument type: uint8_t*. */
	HX711_IOCTL_SET_MODE = 3,

    /** Get HX711 channel/gain mode. Argument type: uint8_t*. */
	HX711_IOCTL_GET_MODE = 4,

    HX711_IOCTL_INTR_EN = 5,
    
    HX711_IOCTL_INTR_DIS = 6,
	
} hx711_IoctlTypeDef;

/**
 * @brief HX711 driver instance state.
 *
 * The application owns the storage for this structure and passes its address to
 * hx711_Open(). The same instance must be used in subsequent hx711_Read(),
 * hx711_Ioctl() and hx711_Close() calls.
 *
 * Treat all fields as driver-owned after hx711_Open() succeeds. Runtime changes
 * should be made through hx711_Ioctl().
 */
typedef struct hx711_TypeDef 
{
    /** SCK GPIO number, configured as output. */
    gpio_num_t ioSck;

    /** DOUT GPIO number, configured as input and optional interrupt source. */
    gpio_num_t ioDout;

    /** Current channel/gain mode. Use HX711_MODE_A128, HX711_MODE_B32 or HX711_MODE_A64. */
    uint8_t mode;

    /** Read timeout in milliseconds. Zero enables non-blocking polling reads. */
    uint32_t timeoutMs;

    /** Optional ISR callback. NULL selects polling-only operation. */
    hx711_CallbackTypeDef callback;

    /** User argument passed to callback. */
    void* callbackArg;

    /** Critical-section lock used to protect bit-banged readout. */
	portMUX_TYPE mux;

} hx711_TypeDef;

/**
 * @brief Opaque-style handle to an HX711 driver instance.
 */
typedef hx711_TypeDef* hx711_HandleTypeDef;

/**
 * @brief Initialize an HX711 driver instance.
 *
 * Configures SCK as output and DOUT as input. If callback is not NULL, DOUT is
 * also configured as a falling-edge interrupt source and the callback is invoked
 * from ISR context when a conversion becomes ready.
 *
 * @param dev Driver instance storage.
 * @param ioSck GPIO connected to HX711 SCK. Must be output-capable.
 * @param ioDout GPIO connected to HX711 DOUT.
 * @param mode Channel/gain mode: HX711_MODE_A128, HX711_MODE_B32 or HX711_MODE_A64.
 * @param timeoutMs Read timeout in milliseconds. Use 0 for non-blocking reads.
 * @param callback Optional data-ready callback. Pass NULL for polling mode.
 * @param arg User argument passed to callback.
 *
 * @return HX711_ERR_OK on success.
 * @return HX711_ERR_NODEV if dev is NULL.
 * @return HX711_ERR_HW if GPIO validation or configuration fails.
 * @return HX711_ERR_INVAL if mode is invalid.
 * @return HX711_ERR_ISR if interrupt registration fails.
 */
hx711_StatusTypeDef hx711_Open(
    hx711_HandleTypeDef dev,
    gpio_num_t ioSck,
    gpio_num_t ioDout,
    uint8_t mode,
    uint32_t timeoutMs,
    hx711_CallbackTypeDef callback,
    void* arg
);

/**
 * @brief Deinitialize an HX711 driver instance.
 *
 * Removes the optional DOUT ISR handler, resets the configured GPIO pins and
 * clears the driver instance fields.
 *
 * @param dev Driver instance.
 *
 * @return HX711_ERR_OK on success.
 * @return HX711_ERR_INVAL if dev is NULL.
 * @return HX711_ERR_ISR if ISR removal or interrupt disable fails.
 * @return HX711_ERR_HW if GPIO reset fails.
 */
hx711_StatusTypeDef hx711_Close(hx711_HandleTypeDef dev);

/**
 * @brief Read one raw HX711 conversion code.
 *
 * The returned code is the raw signed 24-bit HX711 sample sign-extended to
 * int32_t. After the 24 data clocks, the driver sends additional SCK pulses
 * according to the selected mode, which selects the channel/gain for the next
 * conversion.
 *
 * Behavior depends on the instance configuration:
 * - If callback is NULL and timeoutMs is 0, the call is non-blocking and returns
 *   HX711_ERR_NOT_RDY when DOUT is high.
 * - If callback is NULL and timeoutMs is non-zero, the call waits until DOUT is
 *   low or the timeout expires.
 * - If callback is not NULL, the call expects DOUT to already be low after a
 *   data-ready notification; otherwise it returns HX711_ERR_NOT_RDY.
 *
 * The bit-banged transfer is protected by a critical section. Call this function
 * from task context, not from an ISR.
 *
 * @param dev Driver instance.
 * @param code Output pointer for the sign-extended raw ADC code.
 *
 * @return HX711_ERR_OK on success.
 * @return HX711_ERR_NODEV if dev is NULL.
 * @return HX711_ERR_INVAL if code is NULL.
 * @return HX711_ERR_HW if SCK control fails.
 * @return HX711_ERR_NOT_RDY if no conversion is ready in non-blocking mode.
 * @return HX711_ERR_TIMEOUT if timeoutMs expires before data is ready.
 */
hx711_StatusTypeDef hx711_Read(hx711_HandleTypeDef dev, int32_t* code);

/**
 * @brief Execute a runtime control request.
 *
 * Supported requests:
 * - HX711_IOCTL_SET_TIMEOUT: arg points to uint32_t timeout in milliseconds.
 * - HX711_IOCTL_GET_TIMEOUT: arg points to uint32_t output storage.
 * - HX711_IOCTL_SET_MODE: arg points to uint8_t mode.
 * - HX711_IOCTL_GET_MODE: arg points to uint8_t output storage.
 *
 * @param dev Driver instance.
 * @param request Ioctl request selector.
 * @param arg Request-specific input or output pointer.
 *
 * @return HX711_ERR_OK on success.
 * @return HX711_ERR_NODEV if dev is NULL.
 * @return HX711_ERR_INVAL if request, arg or mode is invalid.
 */
hx711_StatusTypeDef hx711_Ioctl(hx711_HandleTypeDef dev, hx711_IoctlTypeDef request, void* arg);

#ifdef __cplusplus
}
#endif

#endif // HX711_H
