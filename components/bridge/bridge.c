#include "bridge.h"

#include <string.h>

uint8_t debounce_step(debounce_t *d, uint8_t raw, uint16_t dt_ms)
{
  for (unsigned i = 0; i < BRIDGE_INPUTS; i++)
  {
    const uint8_t bit = (uint8_t)(1u << i);
    if (((raw ^ d->stable) & bit) == 0u) { d->pending_ms[i] = 0; continue; }
    d->pending_ms[i] = (uint16_t)(d->pending_ms[i] + dt_ms);
    if (d->pending_ms[i] >= BRIDGE_DEBOUNCE_MS)
    {
      d->stable ^= bit;
      d->pending_ms[i] = 0;
    }
  }
  return d->stable;
}

uint32_t level_mohm(uint32_t pullup_mohm, uint32_t pin_mv, uint32_t supply_mv)
{
  if (pin_mv >= supply_mv) return UINT32_MAX;
  const uint64_t r = (uint64_t)pullup_mohm * pin_mv / (supply_mv - pin_mv);
  return r > UINT32_MAX ? UINT32_MAX : (uint32_t)r;
}

level_fault_t level_step(level_t *l, const level_cfg_t *c, uint32_t mohm,
                         uint32_t dt_ms, uint8_t *pct)
{
  level_fault_t f = LEVEL_OK;
  if (mohm > c->empty_mohm + c->margin_mohm) f = LEVEL_OPEN;
  else if (mohm + c->margin_mohm < c->full_mohm) f = LEVEL_SHORT;
  if (f != LEVEL_OK)
  {
    l->seeded = false;      /* start fresh from the first good sample */
    *pct = BRIDGE_LEVEL_INVALID;
    return f;
  }

  if (mohm < c->full_mohm)  mohm = c->full_mohm;
  if (mohm > c->empty_mohm) mohm = c->empty_mohm;
  const uint32_t now = (uint32_t)((uint64_t)(c->empty_mohm - mohm) * 100000u /
                                  (c->empty_mohm - c->full_mohm));
  if (!l->seeded)
  {
    l->seeded = true;
    l->x1000 = now;
  }
  else
  {
    const int64_t diff = (int64_t)now - l->x1000;
    l->x1000 = (uint32_t)(l->x1000 + diff * dt_ms / (int64_t)(c->tau_ms + dt_ms));
  }
  *pct = (uint8_t)((l->x1000 + 500u) / 1000u);
  return LEVEL_OK;
}

void frame_pack(uint8_t out[BRIDGE_DLC], uint8_t inputs, level_fault_t fault,
                uint8_t pct, uint8_t counter)
{
  memset(out, 0, BRIDGE_DLC);
  out[0] = inputs;
  out[1] = (uint8_t)((fault == LEVEL_SHORT ? 1u : 0u) | (fault == LEVEL_OPEN ? 2u : 0u));
  out[2] = pct;
  out[7] = counter;
}
