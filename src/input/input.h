/* SPDX-License-Identifier: GPL-3.0-or-later */
/* input: the unified input layer (MASTER-PLAN.md §3). Three first-class
 * device families — mouse+keyboard (reference input, AGENTS.md rule 2c),
 * controller and touch (the D-003a/b additions) — feed one normalized
 * command stream. A multi-device seat registry implements active-player
 * authority as the hotseat foundation (AGENTS.md rule 3): during a player's
 * turn only devices adopted by that player pass; in neutral mode (shared
 * menus, active player 0) every device passes. This header stays SDL-free;
 * src/input/sdl.c adapts SDL2 events onto it. */
#ifndef SMAC_INPUT_H
#define SMAC_INPUT_H

#include <stdint.h>

/* Module id as listed in MASTER-PLAN.md §3 / smac_components(). */
const char *smac_input_component(void);

/* ---- commands: one vocabulary for every device -----------------------------
 * Positions and deltas are window pixels: x/y absolute, dx/dy relative.
 * ZOOM carries a factor (> 1 zooms in, < 1 out) around (x, y). Directional
 * step commands (CURSOR_UP…) carry no geometry; the UI resolves the step. */
typedef enum {
  SMAC_CMD_NONE = 0,
  SMAC_CMD_CURSOR,      /* free move: dx, dy (mouse, pad left stick)        */
  SMAC_CMD_CURSOR_UP,   /* step move (pad d-pad, kb arrows)                 */
  SMAC_CMD_CURSOR_DOWN,
  SMAC_CMD_CURSOR_LEFT,
  SMAC_CMD_CURSOR_RIGHT,
  SMAC_CMD_SELECT,      /* primary activate at x, y                        */
  SMAC_CMD_CANCEL,      /* back out one level                              */
  SMAC_CMD_CONTEXT,     /* secondary activate at x, y (info / inspect)     */
  SMAC_CMD_MENU,        /* open the game menu                              */
  SMAC_CMD_NAV_BACK,    /* leave the current screen                        */
  SMAC_CMD_MAP_TOGGLE,  /* world/planet map overlay on-off                 */
  SMAC_CMD_PAN,         /* map pan: dx, dy (touch drag, pad right stick)   */
  SMAC_CMD_ZOOM,        /* continuous zoom: factor around x, y (pinch)     */
  SMAC_CMD_ZOOM_IN,     /* discrete zoom in (wheel up, pad trigger)        */
  SMAC_CMD_ZOOM_OUT     /* discrete zoom out (wheel down, pad trigger)     */
} smac_command;

/* Stable lowercase names for the data-driven binding files ("select",
 * "cursor_up", …). from_name yields SMAC_CMD_NONE for unknown input. */
const char *smac_command_name(smac_command cmd);
smac_command smac_command_from_name(const char *name);

/* One queued command with its seat origin. Positions/deltas see the command
 * enum above. */
typedef struct {
  smac_command cmd;
  int device;      /* seat registry index (-1 = none)                      */
  unsigned player; /* originating adopted player (0 = unowned/neutral)     */
  uint64_t epoch;  /* handover epoch at enqueue — commands never cross a
                      turn handover: dequeue drops entries of another epoch */
  int32_t instance; /* seat instance id at enqueue — catches slot recycling
                       onto a different device of the same player           */
  unsigned generation; /* seat generation at enqueue — catches adoption
                          round-trips that leave epoch/owner/instance equal */
  float x, y;      /* window px position (cursor for step commands)        */
  float dx, dy;    /* relative move (CURSOR / PAN)                         */
  float zoom;      /* ZOOM factor (> 1 in, < 1 out)                        */
} smac_input_event;

/* ---- seat registry (seats.c): hotseat foundation ---------------------------
 * Fixed-slot registry, no allocation (VIM1S budget): indices stay stable
 * between register/unregister. The handover epoch bumps on every active
 * player change so replay verification (L0-5) can bracket turn handovers. */
enum { SMAC_INPUT_MAX_DEVICES = 12, SMAC_INPUT_MAX_PLAYERS = 6 };

typedef enum {
  SMAC_DEV_MOUSE_KB, /* one shared mouse+keyboard seat device              */
  SMAC_DEV_CONTROLLER,
  SMAC_DEV_TOUCH
} smac_device_kind;

typedef struct {
  int in_use;
  smac_device_kind kind;
  char name[32];    /* human label (controller name from SDL)             */
  int32_t instance; /* source device id (SDL joystick id; sentinels below) */
  unsigned player;  /* adopting player, 0 = unowned                        */
  int shared;       /* 0 = dedicated to owner, 1 = shared pass-the-device */
  unsigned generation; /* bumped on every adoption — an owner round-trip
                          (p1 -> p2 -> p1) still invalidates held state and
                          queued commands stamped with an older generation */
} smac_device;

/* Seat device sentinels for the two system devices (SDL has no joystick id
 * for them). Registered by the adapter at create time. */
enum { SMAC_SEAT_MOUSE_INSTANCE = -1, SMAC_SEAT_TOUCH_INSTANCE = -2 };

typedef struct {
  smac_device dev[SMAC_INPUT_MAX_DEVICES];
  unsigned active_player; /* 1..6 during a turn; 0 = neutral (menus)       */
  uint64_t epoch;         /* handover epoch, starts at 1                   */
} smac_seats;

void smac_seats_init(smac_seats *s);
/* Register a device; returns its stable index or -1 when the registry is
 * full. Re-registering a live instance id is refused (-1). */
int smac_seats_register(smac_seats *s, smac_device_kind kind, const char *name,
                        int32_t instance);
int smac_seats_unregister(smac_seats *s, int idx); /* 0 ok, -1 bad idx     */
int smac_seats_find(const smac_seats *s, int32_t instance);   /* idx/-1    */
int smac_seats_find_kind(const smac_seats *s, smac_device_kind k);
const smac_device *smac_seats_device(const smac_seats *s, int idx);
unsigned smac_seats_count(const smac_seats *s);
/* Bind a device to a player (0..SMAC_INPUT_MAX_PLAYERS; 0 releases it). */
int smac_seats_adopt(smac_seats *s, int idx, unsigned player);
int smac_seats_set_shared(smac_seats *s, int idx, int shared);
int smac_seats_has_player_device(const smac_seats *s, unsigned player);
int smac_seats_release_player(smac_seats *s, unsigned player);
/* Set the active player (0..SMAC_INPUT_MAX_PLAYERS); bumps the handover
 * epoch on every actual change. */
int smac_seats_set_active(smac_seats *s, unsigned player);
/* Active-player authority (AGENTS.md rule 3): during a turn (active player
 * != 0) only that player's adopted devices pass; in neutral mode every
 * registered device passes. */
int smac_seats_authoritative(const smac_seats *s, int idx);

/* ---- bindings (bindings.c): data-driven maps ------------------------------
 * Engine-owned stable trigger ids (NOT SDL values) so binding files and
 * replays stay portable across SDL versions. Unbound = SMAC_CMD_NONE. */
typedef enum {
  SMAC_PAD_A = 0, SMAC_PAD_B, SMAC_PAD_X, SMAC_PAD_Y,
  SMAC_PAD_BACK, SMAC_PAD_GUIDE, SMAC_PAD_START,
  SMAC_PAD_LEFTSTICK, SMAC_PAD_RIGHTSTICK,
  SMAC_PAD_LEFTSHOULDER, SMAC_PAD_RIGHTSHOULDER,
  SMAC_PAD_DPUP, SMAC_PAD_DPDOWN, SMAC_PAD_DPLEFT, SMAC_PAD_DPRIGHT,
  SMAC_PAD_COUNT
} smac_pad_button;

typedef enum {
  SMAC_KB_ESCAPE = 0, SMAC_KB_RETURN, SMAC_KB_BACKSPACE, SMAC_KB_SPACE,
  SMAC_KB_M, SMAC_KB_UP, SMAC_KB_DOWN, SMAC_KB_LEFT, SMAC_KB_RIGHT,
  SMAC_KB_COUNT
} smac_kb_key;

typedef struct {
  smac_command pad[SMAC_PAD_COUNT];
  smac_command kb[SMAC_KB_COUNT];
} smac_bindings;

void smac_bindings_defaults(smac_bindings *b);
/* Trigger names for binding files ("a", "dpup", "escape", "return"). */
const char *smac_pad_button_name(smac_pad_button btn); /* NULL if invalid  */
smac_pad_button smac_pad_button_from_name(const char *name);
const char *smac_kb_key_name(smac_kb_key key);         /* NULL if invalid  */
smac_kb_key smac_kb_key_from_name(const char *name);
/* Parse binding text over the current table (settings grammar family):
 * "pad.a = select", "kb.escape = menu"; "[pad]" / "[kb]" sections may wrap
 * bare "a = select" lines. Unknown triggers, commands and malformed lines
 * are skipped with a WARN (forward compatibility). */
void smac_bindings_parse(smac_bindings *b, const char *text);
/* Load + parse a file (<= 64 KiB). 0 = ok (missing file keeps defaults),
 * -1 = unreadable / oversized. */
int smac_bindings_load(smac_bindings *b, const char *path);

/* ---- touch recognizer (touch.c): pure, SDL-free ---------------------------
 * Feed finger samples (window px, ms timestamps); emits tap (SELECT),
 * long-press (CONTEXT), drag (PAN) and pinch (ZOOM) commands. Pure function
 * of the sample sequence — deterministic, unit-testable without SDL. */
enum {
  SMAC_TOUCH_TAP_MS = 400,       /* max press duration for a tap           */
  SMAC_TOUCH_LONGPRESS_MS = 550  /* stationary hold before CONTEXT fires   */
};
#define SMAC_TOUCH_SLOP_PX 12.0f /* max drift that still counts as a tap   */

typedef struct {
  int active;
  float x0, y0;      /* down position (tap/long-press anchor)             */
  float x, y;        /* latest position                                   */
  uint32_t t0;       /* down timestamp, ms                                */
  int moved;         /* drift exceeded slop (no tap/long-press after)     */
  int long_fired;    /* CONTEXT already emitted for this finger           */
} smac_touch_finger;

typedef struct {
  smac_touch_finger f[2]; /* fingers 0 and 1                              */
  int pinching;           /* two fingers were down together                */
} smac_touch;

void smac_touch_init(smac_touch *t);
/* finger is 0 or 1 (the adapter maps SDL finger ids onto slots by first
 * touch, so distinct ids never share a slot). */
void smac_touch_down(smac_touch *t, unsigned finger, float x, float y,
                     uint32_t t_ms);
/* Returns 1 and fills *ev when the move produced a PAN (drag) or ZOOM
 * (pinch) command; 0 otherwise. */
int smac_touch_move(smac_touch *t, unsigned finger, float x, float y,
                    uint32_t t_ms, smac_input_event *ev);
/* Time-driven recognition (call once per frame): fires the long-press
 * CONTEXT when a stationary finger passes SMAC_TOUCH_LONGPRESS_MS. */
int smac_touch_poll(smac_touch *t, uint32_t t_ms, smac_input_event *ev);
/* Returns 1 and fills *ev when the release produced a SELECT (tap). */
int smac_touch_up(smac_touch *t, unsigned finger, float x, float y,
                  uint32_t t_ms, smac_input_event *ev);

/* ---- SDL2 adapter (sdl.c) -------------------------------------------------- */
enum { SMAC_INPUT_QUEUE_CAP = 128 };

struct smac_input;

/* Boots controller hotplug (SDL_INIT_GAMECONTROLLER; failure degrades to
 * mouse+kb+touch, never fatal), registers mouse+kb and touch as seat
 * devices adopted by player 1 (single-player default, D-003) and opens any
 * pads already attached. Cursor starts centered. */
struct smac_input *smac_input_create(unsigned w, unsigned h);
void smac_input_destroy(struct smac_input *in);

smac_seats *smac_input_seats(struct smac_input *in);
const smac_bindings *smac_input_bindings(const struct smac_input *in);
unsigned smac_input_device_count(const struct smac_input *in);
unsigned smac_input_dropped(const struct smac_input *in);

/* Load a bindings file over the defaults (see smac_bindings_load). */
int smac_input_load_bindings(struct smac_input *in, const char *path);

void smac_input_set_desktop_smooth(struct smac_input *in, int enable);
void smac_input_set_map_mode(struct smac_input *in, int on_map);
void smac_input_set_edge_scroll(struct smac_input *in, int enable);
void smac_input_set_pan_scale(struct smac_input *in, float scale);
void smac_input_set_viewport(struct smac_input *in, unsigned w, unsigned h);

/* Feed one SDL_Event (opaque const SDL_Event*, keeps callers SDL-free).
 * Translates, runs the seat-authority gate and queues surviving commands.
 * Controller add/remove events drive hotplug here (new pads auto-adopt to
 * the active player while that player owns no controller yet). */
void smac_input_handle_sdl(struct smac_input *in, const void *sdl_event);

/* Time-driven input pass; call once per frame/tick. Fires the touch
 * long-press and resolves held stick deflection into one CURSOR/PAN per
 * authoritative pad (event-rate independent, fixed-tick deterministic). */
void smac_input_poll(struct smac_input *in);

/* Pop the next queued command; 0 when the queue is empty. Commands that
 * lost seat authority while queued (turn handover, seat recycling) are
 * dropped — they belonged to the previous player's turn. */
int smac_input_next(struct smac_input *in, smac_input_event *out);

#endif
