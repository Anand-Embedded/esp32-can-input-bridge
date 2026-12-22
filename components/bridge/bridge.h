/* Switch inputs and a resistive level sender packed into one CAN frame.
   Plain C99, no ESP-IDF. */
#ifndef BRIDGE_H
#define BRIDGE_H

#include <stdbool.h>
#include <stdint.h>

#define BRIDGE_CAN_ID        0x500u
#define BRIDGE_DLC           8u
#define BRIDGE_INPUTS        8u
#define BRIDGE_DEBOUNCE_MS   30u
#define BRIDGE_LEVEL_INVALID 0xFFu

/* ---- Switch inputs ------------------------------------------------------ */

typedef struct {
  uint8_t  stable;                      /* one bit per input, 1 = active */
  uint16_t pending_ms[BRIDGE_INPUTS];   /* time spent different from stable */
} debounce_t;

/* raw: bit set = active. Returns the debounced bits. */
uint8_t debounce_step(debounce_t *d, uint8_t raw, uint16_t dt_ms);

/* ---- Level sender ------------------------------------------------------- */

typedef enum { LEVEL_OK, LEVEL_SHORT, LEVEL_OPEN } level_fault_t;

typedef struct {
  uint32_t pullup_mohm;
  uint32_t full_mohm;                   /* below empty_mohm */
  uint32_t empty_mohm;
  uint32_t margin_mohm;                 /* past either end by this much = fault */
  uint32_t tau_ms;                      /* smoothing time constant */
} level_cfg_t;

typedef struct {
  bool     seeded;
  uint32_t x1000;                       /* smoothed percent x 1000 */
} level_t;

/* Sender resistance from the divider. UINT32_MAX when the pin is at the supply. */
uint32_t level_mohm(uint32_t pullup_mohm, uint32_t pin_mv, uint32_t supply_mv);

/* One sample. pct is 0-100, or BRIDGE_LEVEL_INVALID on a fault. */
level_fault_t level_step(level_t *l, const level_cfg_t *c, uint32_t mohm,
                         uint32_t dt_ms, uint8_t *pct);

/* ---- Frame -------------------------------------------------------------- */
/* 0: inputs, 1: level faults (bit 0 short, bit 1 open), 2: level %,
   3-6: zero, 7: rolling counter */
void frame_pack(uint8_t out[BRIDGE_DLC], uint8_t inputs, level_fault_t fault,
                uint8_t pct, uint8_t counter);

#endif
