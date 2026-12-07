#ifndef HEARTBEAT_H
#define HEARTBEAT_H

#include <stdint.h>

/* Inicializa el LED de estado común y lo conmuta cada toggle_ms milisegundos. */
void heartbeat_init(uint32_t toggle_ms);

#endif /* HEARTBEAT_H */
