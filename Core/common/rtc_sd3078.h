#ifndef RTC_SD3078_H
#define RTC_SD3078_H

#include <stdint.h>

typedef struct {
    uint16_t year;
    uint8_t month;
    uint8_t day;
    uint8_t weekday; /* 0=domingo ... 6=sábado, como lo define SD3078. */
    uint8_t hour;
    uint8_t minute;
    uint8_t second;
} rtc_datetime_t;

typedef struct {
    uint8_t oscillator_ready;      /* OSC_RDY: el oscilador inició y está listo. */
    uint8_t oscillator_stop_flag;  /* OSF: se detectó una detención previa. */
    uint8_t battery_low;           /* BLF: batería de respaldo por debajo del umbral. */
    uint8_t power_on_reset;        /* RTCF: se perdieron todas las fuentes de energía. */
} rtc_sd3078_status_t;

/* Comprueba si un SD3078 responde en la dirección I2C 0x32. */
uint8_t rtc_sd3078_init(void);

/* Lee fecha/hora y los indicadores de estado del SD3078. */
uint8_t rtc_sd3078_read(rtc_datetime_t *date_time, rtc_sd3078_status_t *status);
uint8_t rtc_sd3078_read_status(rtc_sd3078_status_t *status);

/* Ajusta la fecha/hora completa y calcula el día de la semana. */
uint8_t rtc_sd3078_set(const rtc_datetime_t *date_time);
uint8_t rtc_sd3078_datetime_is_valid(const rtc_datetime_t *date_time);

#endif
