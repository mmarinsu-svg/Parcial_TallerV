#ifndef PONG_H
#define PONG_H

#include <stdint.h>

void pong_start(void);
void pong_set_paddle_from_adc(uint16_t vertical_axis);
void pong_update(void);

#endif
