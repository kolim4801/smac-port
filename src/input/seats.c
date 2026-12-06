/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Multi-device seat registry: fixed slots, active-player authority and the
 * handover epoch (hotseat foundation, AGENTS.md rule 3). Pure C11, no SDL. */
#include "input/input.h"
#include "core/log.h"

#include <string.h>

void smac_seats_init(smac_seats *s)
{
  memset(s, 0, sizeof(*s));
  s->epoch = 1;
}

int smac_seats_register(smac_seats *s, smac_device_kind kind, const char *name,
                        int32_t instance)
{
  int idx = -1;

  if (smac_seats_find(s, instance) >= 0) {
    smac_log(SMAC_LOG_WARN, "input", "device instance %d already registered",
             (int)instance);
    return -1;
  }
  for (int i = 0; i < SMAC_INPUT_MAX_DEVICES; i++) {
    if (!s->dev[i].in_use) {
      idx = i;
      break;
    }
  }
  if (idx < 0) {
    smac_log(SMAC_LOG_WARN, "input",
             "seat registry full (%d devices) — %s dropped",
             SMAC_INPUT_MAX_DEVICES, name != NULL ? name : "?");
    return -1;
  }
  {
    /* Generation stays monotonic across slot reuse: unregister -> register
     * of the same instance id for the same player must still invalidate
     * stamps and held state (never resets to a previous value). */
    unsigned generation = s->dev[idx].generation + 1;

    memset(&s->dev[idx], 0, sizeof(s->dev[idx]));
    s->dev[idx].in_use = 1;
    s->dev[idx].generation = generation;
  }
  s->dev[idx].kind = kind;
  s->dev[idx].instance = instance;
  if (name != NULL) {
    size_t n = strlen(name);
    if (n >= sizeof(s->dev[idx].name))
      n = sizeof(s->dev[idx].name) - 1;
    memcpy(s->dev[idx].name, name, n);
    s->dev[idx].name[n] = '\0';
  }
  return idx;
}

int smac_seats_unregister(smac_seats *s, int idx)
{
  unsigned generation;

  if (idx < 0 || idx >= SMAC_INPUT_MAX_DEVICES || !s->dev[idx].in_use)
    return -1;
  /* The generation counter survives the unregister: re-registering the
   * same slot (even same instance + same player) must yield a NEW
   * generation, so queued commands and held state of the old device
   * identity stay invalidated. */
  generation = s->dev[idx].generation;
  memset(&s->dev[idx], 0, sizeof(s->dev[idx]));
  s->dev[idx].generation = generation;
  return 0;
}

int smac_seats_find(const smac_seats *s, int32_t instance)
{
  for (int i = 0; i < SMAC_INPUT_MAX_DEVICES; i++)
    if (s->dev[i].in_use && s->dev[i].instance == instance)
      return i;
  return -1;
}

int smac_seats_find_kind(const smac_seats *s, smac_device_kind k)
{
  for (int i = 0; i < SMAC_INPUT_MAX_DEVICES; i++)
    if (s->dev[i].in_use && s->dev[i].kind == k)
      return i;
  return -1;
}

const smac_device *smac_seats_device(const smac_seats *s, int idx)
{
  if (idx < 0 || idx >= SMAC_INPUT_MAX_DEVICES || !s->dev[idx].in_use)
    return NULL;
  return &s->dev[idx];
}

unsigned smac_seats_count(const smac_seats *s)
{
  unsigned n = 0;

  for (int i = 0; i < SMAC_INPUT_MAX_DEVICES; i++)
    if (s->dev[i].in_use)
      n++;
  return n;
}

int smac_seats_adopt(smac_seats *s, int idx, unsigned player)
{
  if (idx < 0 || idx >= SMAC_INPUT_MAX_DEVICES || !s->dev[idx].in_use)
    return -1;
  if (player > SMAC_INPUT_MAX_PLAYERS) {
    smac_log(SMAC_LOG_WARN, "input", "adopt: player %u out of range 0..%d",
             player, SMAC_INPUT_MAX_PLAYERS);
    return -1;
  }
  s->dev[idx].player = player;
  s->dev[idx].generation++; /* every adoption is a new device-owner pairing:
                               held state and queued commands stamped with an
                               older generation are invalidated downstream */
  return 0;
}

int smac_seats_set_shared(smac_seats *s, int idx, int shared)
{
  if (!s || idx < 0 || idx >= SMAC_INPUT_MAX_DEVICES || !s->dev[idx].in_use)
    return -1;
  int v = shared ? 1 : 0;
  if (s->dev[idx].shared != v) {
    s->dev[idx].shared = v;
    s->dev[idx].generation++;
  }
  return 0;
}

int smac_seats_has_player_device(const smac_seats *s, unsigned player)
{
  if (!s || player == 0 || player > SMAC_INPUT_MAX_PLAYERS)
    return 0;
  for (int i = 0; i < SMAC_INPUT_MAX_DEVICES; i++)
    if (s->dev[i].in_use && s->dev[i].player == player)
      return 1;
  return 0;
}

int smac_seats_release_player(smac_seats *s, unsigned player)
{
  if (!s || player == 0 || player > SMAC_INPUT_MAX_PLAYERS)
    return 0;
  int released = 0;
  for (int i = 0; i < SMAC_INPUT_MAX_DEVICES; i++) {
    if (s->dev[i].in_use && s->dev[i].player == player) {
      s->dev[i].player = 0;
      s->dev[i].generation++;
      released++;
    }
  }
  return released;
}

int smac_seats_set_active(smac_seats *s, unsigned player)
{
  if (player > SMAC_INPUT_MAX_PLAYERS) {
    smac_log(SMAC_LOG_WARN, "input", "active: player %u out of range 0..%d",
             player, SMAC_INPUT_MAX_PLAYERS);
    return -1;
  }
  if (s->active_player != player) {
    s->active_player = player;
    s->epoch++;
    smac_log(SMAC_LOG_INFO, "input", "active player %u (handover epoch %llu)",
             player, (unsigned long long)s->epoch);
  }
  return 0;
}

int smac_seats_authoritative(const smac_seats *s, int idx)
{
  if (idx < 0 || idx >= SMAC_INPUT_MAX_DEVICES || !s->dev[idx].in_use)
    return 0;
  /* Neutral mode (menus, active player 0): every device may act. During a
   * turn only the active player's adopted devices pass (rule 3). */
  if (s->active_player == 0)
    return 1;
  return s->dev[idx].player == s->active_player;
}
