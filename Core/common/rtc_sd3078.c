/* Driver I2C para el RTC SD3078. */
#include "rtc_sd3078.h"

#include <stddef.h>

#include "i2c_bus.h"
#include "stm32f4xx_hal.h"

#define RTC_ADDRESS_7BIT  0x32U
#define RTC_ADDRESS_HAL   (RTC_ADDRESS_7BIT << 1U)
#define RTC_TIMEOUT_MS    100U
#define RTC_REG_SECONDS   0x00U
#define RTC_REG_CONTROL1  0x0FU
#define RTC_REG_CONTROL2  0x10U
#define RTC_REG_CONTROL5  0x1AU
#define RTC_WRTC1_BIT     0x80U
#define RTC_WRTC2_BIT     0x04U
#define RTC_WRTC3_BIT     0x80U
#define RTC_OSF_BIT       0x40U
#define RTC_BLF_BIT       0x08U
#define RTC_RTCF_BIT      0x01U
#define RTC_OSC_RDY_BIT   0x20U

static I2C_HandleTypeDef *i2c_bus;
static uint8_t rtc_present;

/* Convierte un byte decimal codificado en BCD a un entero normal. */
static uint8_t bcd_to_binary(uint8_t bcd)
{
    return (uint8_t)(((bcd >> 4U) * 10U) + (bcd & 0x0FU));
}

/* Convierte un entero de dos cifras al formato BCD del reloj. */
static uint8_t binary_to_bcd(uint8_t value)
{
    return (uint8_t)(((value / 10U) << 4U) | (value % 10U));
}

static uint8_t read_register(uint8_t address, uint8_t *value)
{
    return (uint8_t)(HAL_I2C_Mem_Read(i2c_bus, RTC_ADDRESS_HAL, address,
                                      I2C_MEMADD_SIZE_8BIT, value, 1U,
                                      RTC_TIMEOUT_MS) == HAL_OK);
}

static uint8_t update_register_bits(uint8_t address, uint8_t mask, uint8_t set_bits)
{
    uint8_t value;
    if (!read_register(address, &value)) return 0U;
    value = (uint8_t)((value & (uint8_t)~mask) | (set_bits & mask));
    return (uint8_t)(HAL_I2C_Mem_Write(i2c_bus, RTC_ADDRESS_HAL, address,
                                       I2C_MEMADD_SIZE_8BIT, &value, 1U,
                                       RTC_TIMEOUT_MS) == HAL_OK);
}

/* SD3078 desbloquea la escritura en orden WRTC1, WRTC2, WRTC3. */
static uint8_t enable_time_register_writes(void)
{
    if (!update_register_bits(RTC_REG_CONTROL2, RTC_WRTC1_BIT, RTC_WRTC1_BIT)) {
        return 0U;
    }
    if (!update_register_bits(RTC_REG_CONTROL1, RTC_WRTC2_BIT, RTC_WRTC2_BIT)) {
        (void)update_register_bits(RTC_REG_CONTROL2, RTC_WRTC1_BIT, 0U);
        return 0U;
    }
    if (!update_register_bits(RTC_REG_CONTROL1, RTC_WRTC3_BIT, RTC_WRTC3_BIT)) {
        (void)update_register_bits(RTC_REG_CONTROL1, RTC_WRTC2_BIT, 0U);
        (void)update_register_bits(RTC_REG_CONTROL2, RTC_WRTC1_BIT, 0U);
        return 0U;
    }
    return 1U;
}

/* Vuelve a bloquear en el orden inverso recomendado por el fabricante. */
static uint8_t disable_time_register_writes(void)
{
    uint8_t success = 1U;
    if (!update_register_bits(RTC_REG_CONTROL1, RTC_WRTC2_BIT, 0U)) success = 0U;
    if (!update_register_bits(RTC_REG_CONTROL1, RTC_WRTC3_BIT, 0U)) success = 0U;
    if (!update_register_bits(RTC_REG_CONTROL2, RTC_WRTC1_BIT, 0U)) success = 0U;
    return success;
}

static uint8_t is_leap_year(uint16_t year)
{
    return (uint8_t)(((year % 4U) == 0U) &&
                     (((year % 100U) != 0U) || ((year % 400U) == 0U)));
}

static uint8_t days_in_month(uint16_t year, uint8_t month)
{
    static const uint8_t days[] = {31U,28U,31U,30U,31U,30U,
                                   31U,31U,30U,31U,30U,31U};
    if ((month < 1U) || (month > 12U)) return 0U;
    if ((month == 2U) && (is_leap_year(year) != 0U)) return 29U;
    return days[month - 1U];
}

/* SD3078 weekday is 0=Sunday through 6=Saturday. */
static uint8_t weekday_from_date(uint16_t year, uint8_t month, uint8_t day)
{
    static const uint8_t offsets[] = {0U,3U,2U,5U,0U,3U,5U,1U,4U,6U,2U,4U};
    uint32_t adjusted_year = year;
    if (month < 3U) adjusted_year--;
    return (uint8_t)((adjusted_year + adjusted_year / 4U - adjusted_year / 100U +
                      adjusted_year / 400U + offsets[month - 1U] + day) % 7U);
}

static uint8_t date_time_is_valid(const rtc_datetime_t *date_time)
{
    return (uint8_t)((date_time->year >= 2000U) && (date_time->year <= 2099U) &&
                     (date_time->day >= 1U) &&
                     (date_time->day <= days_in_month(date_time->year, date_time->month)) &&
                     (date_time->hour <= 23U) && (date_time->minute <= 59U) &&
                     (date_time->second <= 59U));
}

uint8_t rtc_sd3078_datetime_is_valid(const rtc_datetime_t *date_time)
{
    return (uint8_t)((date_time != NULL) && date_time_is_valid(date_time));
}

uint8_t rtc_sd3078_init(void)
{
    rtc_present = 0U;
    i2c_bus = i2c_bus_handle();
    if (i2c_bus == NULL) return 0U;
    rtc_present = (uint8_t)(HAL_I2C_IsDeviceReady(i2c_bus, RTC_ADDRESS_HAL,
                                                  2U, RTC_TIMEOUT_MS) == HAL_OK);
    return rtc_present;
}

uint8_t rtc_sd3078_read_status(rtc_sd3078_status_t *status)
{
    uint8_t control1;
    uint8_t control5;
    if ((rtc_present == 0U) || (status == NULL)) return 0U;
    if (!read_register(RTC_REG_CONTROL1, &control1) ||
        !read_register(RTC_REG_CONTROL5, &control5)) return 0U;

    status->oscillator_ready = (uint8_t)((control5 & RTC_OSC_RDY_BIT) != 0U);
    status->oscillator_stop_flag = (uint8_t)((control1 & RTC_OSF_BIT) != 0U);
    status->battery_low = (uint8_t)((control1 & RTC_BLF_BIT) != 0U);
    status->power_on_reset = (uint8_t)((control1 & RTC_RTCF_BIT) != 0U);
    return 1U;
}

uint8_t rtc_sd3078_read(rtc_datetime_t *date_time, rtc_sd3078_status_t *status)
{
    uint8_t registers[7];
    uint8_t hour_register;

    if ((rtc_present == 0U) || (date_time == NULL) || (status == NULL)) return 0U;
    if (HAL_I2C_Mem_Read(i2c_bus, RTC_ADDRESS_HAL, RTC_REG_SECONDS,
                         I2C_MEMADD_SIZE_8BIT, registers, (uint16_t)sizeof(registers),
                         RTC_TIMEOUT_MS) != HAL_OK) return 0U;
    if (!rtc_sd3078_read_status(status)) return 0U;

    date_time->second = bcd_to_binary(registers[0] & 0x7FU);
    date_time->minute = bcd_to_binary(registers[1] & 0x7FU);
    hour_register = registers[2];
    if ((hour_register & 0x80U) != 0U) { /* SD3078: bit 7=1 significa 24 horas. */
        date_time->hour = bcd_to_binary(hour_register & 0x3FU);
    } else {
        uint8_t hour12 = bcd_to_binary(hour_register & 0x1FU);
        uint8_t is_pm = (uint8_t)((hour_register & 0x20U) != 0U);
        date_time->hour = (uint8_t)((hour12 % 12U) + (is_pm != 0U ? 12U : 0U));
    }
    date_time->weekday = (uint8_t)(registers[3] & 0x07U);
    date_time->day = bcd_to_binary(registers[4] & 0x3FU);
    date_time->month = bcd_to_binary(registers[5] & 0x1FU);
    date_time->year = (uint16_t)(2000U + bcd_to_binary(registers[6]));
    return 1U;
}

uint8_t rtc_sd3078_set(const rtc_datetime_t *date_time)
{
    uint8_t registers[7];
    uint8_t write_ok;
    uint8_t lock_ok;

    if ((rtc_present == 0U) || (date_time == NULL) ||
        !date_time_is_valid(date_time)) return 0U;

    registers[0] = binary_to_bcd(date_time->second);
    registers[1] = binary_to_bcd(date_time->minute);
    registers[2] = (uint8_t)(binary_to_bcd(date_time->hour) | 0x80U); /* Modo 24 h. */
    registers[3] = weekday_from_date(date_time->year, date_time->month, date_time->day);
    registers[4] = binary_to_bcd(date_time->day);
    registers[5] = binary_to_bcd(date_time->month);
    registers[6] = binary_to_bcd((uint8_t)(date_time->year - 2000U));

    if (!enable_time_register_writes()) return 0U;
    write_ok = (uint8_t)(HAL_I2C_Mem_Write(i2c_bus, RTC_ADDRESS_HAL, RTC_REG_SECONDS,
                                           I2C_MEMADD_SIZE_8BIT, registers,
                                           (uint16_t)sizeof(registers),
                                           RTC_TIMEOUT_MS) == HAL_OK);
    lock_ok = disable_time_register_writes();
    return (uint8_t)(write_ok && lock_ok);
}
