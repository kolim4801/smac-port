/* SPDX-License-Identifier: GPL-3.0-or-later */
/* SDL2 adapter: translates SDL events onto the SDL-free command stream.
 * Owns controller hotplug (open/close + auto-adoption), applies the
 * data-driven binding tables, feeds the pure touch recognizer (SDL finger
 * coordinates are normalized [0,1] — scaled to window px here) and gates
 * every queued command through the seat registry's active-player authority
 * (AGENTS.md rule 3). Mouse events synthesized from touch (SDL_TOUCH_MOUSEID)
 * are dropped so a tap never double-fires. */
#include "input/input.h"
#include "core/log.h"

#include <SDL2/SDL.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

enum { SMAC_PAD_DEADZONE = 8000, SMAC_PAD_TRIGGER = 0x4000 };
#define SMAC_PAD_CURSOR_STEP 12.0f
#define SMAC_PAD_PAN_STEP 16.0f
#define SMAC_KB_CURSOR_STEP 24.0f
#define SMAC_MOUSE_ZOOM_IN 1.25f
#define SMAC_MOUSE_ZOOM_OUT 0.8f

struct smac_input {
  smac_seats seats;
  smac_bindings bindings;
  smac_touch touch;
  struct {
    SDL_GameController *gc;
    int trig_l, trig_r;
    /* Stick deflection is STATE, not events: held sticks resolve into
     * per-tick CURSOR/PAN in smac_input_poll, so movement is independent
     * of the axis-event rate (fixed-tick determinism, AGENTS.md rule 2b). */
    Sint16 ax_lx, ax_ly, ax_rx, ax_ry;
  } pad[SMAC_INPUT_MAX_DEVICES];
  float cursor_x, cursor_y;
  float wheel_y_accum;
  float pan_scale;
  int desktop_smooth;
  int map_mode;
  int edge_scroll;
  int drag_btn;         /* 0 = none, SDL_BUTTON_RIGHT or SDL_BUTTON_MIDDLE */
  int drag_active;      /* 1 once travel >= 5px */
  float drag_x0, drag_y0, drag_lx, drag_ly;
  unsigned held_wasd;   /* bits: 1=W, 2=A, 4=S, 8=D */
  unsigned held_arrow;  /* bits: 1=UP, 2=LEFT, 4=DOWN, 8=RIGHT */
  unsigned arrow_hold_ticks;
  unsigned edge_hold_ticks;
  int pointer_in_window;
  unsigned w, h;
  unsigned win_w, win_h;
  int viewport_locked;
  smac_input_event queue[SMAC_INPUT_QUEUE_CAP];
  unsigned head, count, dropped;
  uint64_t epoch_seen; /* last handover epoch handled by the tick pass */
  unsigned dev_player_seen[SMAC_INPUT_MAX_DEVICES]; /* per-seat owner at the
    last entry point — adoption (no epoch bump) invalidates held state too */
  unsigned dev_gen_seen[SMAC_INPUT_MAX_DEVICES]; /* per-seat generation —
    adoption round-trips invalidate even when the owner returns unchanged */
  /* SDL (touchId, fingerId) -> recognizer slot map (first-touch
   * assignment keeps distinct fingers on distinct slots; ids from
   * different touch devices never collide). */
  SDL_FingerID ttouch_id[2], tfinger_id[2];
  int tfinger_used[2];
  int sdl_inited;
};

static void clear_pointer_state(struct smac_input *in)
{
  in->drag_btn = 0;
  in->drag_active = 0;
  in->pointer_in_window = 0;
  in->edge_hold_ticks = 0u;
}

static void clear_desktop_state(struct smac_input *in)
{
  clear_pointer_state(in);
  in->held_wasd = 0;
  in->held_arrow = 0;
  in->arrow_hold_ticks = 0;
  in->edge_hold_ticks = 0u;
  in->wheel_y_accum = 0.0f;
}

static void clamp_cursor(struct smac_input *in, float x, float y)
{
  if (x < 0.0f)
    x = 0.0f;
  if (y < 0.0f)
    y = 0.0f;
  if (in->w > 0 && x > (float)(in->w - 1))
    x = (float)(in->w - 1);
  if (in->h > 0 && y > (float)(in->h - 1))
    y = (float)(in->h - 1);
  in->cursor_x = x;
  in->cursor_y = y;
}

/* Single funnel: stamps origin, applies the authority gate, queues. */
static void queue_event(struct smac_input *in, int idx, smac_command cmd,
                        float x, float y, float dx, float dy, float zoom)
{
  smac_input_event *e;

  if (idx < 0 || !smac_seats_authoritative(&in->seats, idx))
    return;
  if (in->count >= SMAC_INPUT_QUEUE_CAP) {
    in->dropped++;
    if (in->dropped == 1 || in->dropped % SMAC_INPUT_QUEUE_CAP == 0)
      smac_log(SMAC_LOG_WARN, "input",
               "command queue full (%d) — %u dropped so far",
               SMAC_INPUT_QUEUE_CAP, in->dropped);
    return;
  }
  e = &in->queue[(in->head + in->count) % SMAC_INPUT_QUEUE_CAP];
  memset(e, 0, sizeof(*e));
  e->cmd = cmd;
  e->device = idx;
  e->player = in->seats.dev[idx].player;
  e->epoch = in->seats.epoch;          /* handover domain stamps          */
  e->instance = in->seats.dev[idx].instance;
  e->generation = in->seats.dev[idx].generation;
  e->x = x;
  e->y = y;
  e->dx = dx;
  e->dy = dy;
  e->zoom = zoom;
  in->count++;
}

/* ---- controller hotplug --------------------------------------------------- */

static void pad_added(struct smac_input *in, int device_index)
{
  SDL_GameController *gc = SDL_GameControllerOpen(device_index);
  SDL_JoystickID id;
  const char *name;
  int idx, owns_none;
  unsigned player = 0;

  if (gc == NULL) {
    smac_log(SMAC_LOG_WARN, "input", "controller open failed: %s",
             SDL_GetError());
    return;
  }
  /* instance id via the joystick handle — SDL_GameControllerGetJoystickID
   * only exists from SDL 2.24; this path works on every SDL2, incl. the
   * VIM1S board build */
  id = SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(gc));
  if (smac_seats_find(&in->seats, id) >= 0) {
    SDL_GameControllerClose(gc); /* duplicate add event */
    return;
  }
  name = SDL_GameControllerName(gc);
  idx = smac_seats_register(&in->seats, SMAC_DEV_CONTROLLER,
                            name != NULL ? name : "gamepad", id);
  if (idx < 0) {
    SDL_GameControllerClose(gc);
    return;
  }
  /* Auto-adoption (single-player default): the active player takes the
   * first controller they do not own yet; later pads stay unowned until
   * the hotseat UI adopts them. */
  owns_none = 1;
  for (int i = 0; i < SMAC_INPUT_MAX_DEVICES; i++)
    if (in->seats.dev[i].in_use && in->seats.dev[i].kind == SMAC_DEV_CONTROLLER &&
        in->seats.dev[i].player != 0 && in->seats.active_player != 0 &&
        in->seats.dev[i].player == in->seats.active_player)
      owns_none = 0;
  if (in->seats.active_player != 0 && owns_none)
    player = in->seats.active_player;
  smac_seats_adopt(&in->seats, idx, player);
  memset(&in->pad[idx], 0, sizeof(in->pad[idx]));
  in->pad[idx].gc = gc;
  if (player != 0)
    smac_log(SMAC_LOG_INFO, "input",
             "controller \"%s\" connected (device %d, player %u)",
             in->seats.dev[idx].name, idx, player);
  else
    smac_log(SMAC_LOG_INFO, "input",
             "controller \"%s\" connected (device %d, unowned)",
             in->seats.dev[idx].name, idx);
}

static void pad_removed(struct smac_input *in, SDL_JoystickID id)
{
  int idx = smac_seats_find(&in->seats, id);

  if (idx < 0)
    return;
  smac_log(SMAC_LOG_INFO, "input", "controller \"%s\" disconnected",
           in->seats.dev[idx].name);
  if (in->pad[idx].gc != NULL)
    SDL_GameControllerClose(in->pad[idx].gc);
  memset(&in->pad[idx], 0, sizeof(in->pad[idx]));
  smac_seats_unregister(&in->seats, idx);
}

/* ---- SDL trigger-id mapping ------------------------------------------------ */

static smac_pad_button map_sdl_button(int button)
{
  switch (button) {
  case SDL_CONTROLLER_BUTTON_A: return SMAC_PAD_A;
  case SDL_CONTROLLER_BUTTON_B: return SMAC_PAD_B;
  case SDL_CONTROLLER_BUTTON_X: return SMAC_PAD_X;
  case SDL_CONTROLLER_BUTTON_Y: return SMAC_PAD_Y;
  case SDL_CONTROLLER_BUTTON_BACK: return SMAC_PAD_BACK;
  case SDL_CONTROLLER_BUTTON_GUIDE: return SMAC_PAD_GUIDE;
  case SDL_CONTROLLER_BUTTON_START: return SMAC_PAD_START;
  case SDL_CONTROLLER_BUTTON_LEFTSTICK: return SMAC_PAD_LEFTSTICK;
  case SDL_CONTROLLER_BUTTON_RIGHTSTICK: return SMAC_PAD_RIGHTSTICK;
  case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: return SMAC_PAD_LEFTSHOULDER;
  case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: return SMAC_PAD_RIGHTSHOULDER;
  case SDL_CONTROLLER_BUTTON_DPAD_UP: return SMAC_PAD_DPUP;
  case SDL_CONTROLLER_BUTTON_DPAD_DOWN: return SMAC_PAD_DPDOWN;
  case SDL_CONTROLLER_BUTTON_DPAD_LEFT: return SMAC_PAD_DPLEFT;
  case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return SMAC_PAD_DPRIGHT;
  default: return SMAC_PAD_COUNT;
  }
}

static smac_kb_key map_sdl_key(int scancode)
{
  switch (scancode) {
  case SDL_SCANCODE_ESCAPE: return SMAC_KB_ESCAPE;
  case SDL_SCANCODE_RETURN: return SMAC_KB_RETURN;
  case SDL_SCANCODE_BACKSPACE: return SMAC_KB_BACKSPACE;
  case SDL_SCANCODE_SPACE: return SMAC_KB_SPACE;
  case SDL_SCANCODE_M: return SMAC_KB_M;
  case SDL_SCANCODE_UP: return SMAC_KB_UP;
  case SDL_SCANCODE_DOWN: return SMAC_KB_DOWN;
  case SDL_SCANCODE_LEFT: return SMAC_KB_LEFT;
  case SDL_SCANCODE_RIGHT: return SMAC_KB_RIGHT;
  default: return SMAC_KB_COUNT;
  }
}

/* Held pad state (deflection + trigger edges) of one seat. */
static void pad_state_clear(struct smac_input *in, int i)
{
  in->pad[i].ax_lx = 0;
  in->pad[i].ax_ly = 0;
  in->pad[i].ax_rx = 0;
  in->pad[i].ax_ry = 0;
  in->pad[i].trig_l = 0;
  in->pad[i].trig_r = 0;
}

/* Turn handover bracket: runs at EVERY entry point (event feed + tick
 * pass) — the moment the seat epoch moves, all held device state from the
 * previous authority domain dies with that turn: stick deflection, trigger
 * edges and any touch gesture half-way through. State the next player
 * already built after the bump carries the new epoch and survives. Queued
 * commands are NOT flushed: their epoch/instance stamps are checked at
 * dequeue (AGENTS.md rule 3). A seat changing OWNERS (adoption bumps no
 * epoch) drops its own held state the same way — input accumulated under
 * the previous owner, including a release ignored for lack of authority,
 * must never survive the handover. */
static void handover_sync(struct smac_input *in)
{
  if (in->epoch_seen != in->seats.epoch) {
    in->epoch_seen = in->seats.epoch;
    clear_desktop_state(in);
    for (int i = 0; i < SMAC_INPUT_MAX_DEVICES; i++)
      pad_state_clear(in, i);
    smac_touch_init(&in->touch);
    in->tfinger_used[0] = 0;
    in->tfinger_used[1] = 0;
  }
  for (int i = 0; i < SMAC_INPUT_MAX_DEVICES; i++) {
    unsigned owner = in->seats.dev[i].in_use ? in->seats.dev[i].player : 0u;
    unsigned gen = in->seats.dev[i].in_use ? in->seats.dev[i].generation : 0u;

    if (owner != in->dev_player_seen[i] || gen != in->dev_gen_seen[i]) {
      in->dev_player_seen[i] = owner;
      in->dev_gen_seen[i] = gen;
      pad_state_clear(in, i);
      if (in->seats.dev[i].kind == SMAC_DEV_MOUSE_KB)
        clear_desktop_state(in);
      if (in->seats.dev[i].kind == SMAC_DEV_TOUCH) {
        /* Gestures belong to their owner too: a touch gesture begun under
         * the previous owner must not fire commands for the new one. */
        smac_touch_init(&in->touch);
        in->tfinger_used[0] = 0;
        in->tfinger_used[1] = 0;
      }
    }
  }
}

static void pad_norm_2d(Sint16 ax, Sint16 ay, float *ox, float *oy)
{
  float fx = (float)ax;
  float fy = (float)ay;
  float mag = hypotf(fx, fy);
  if (mag <= (float)SMAC_PAD_DEADZONE) {
    *ox = 0.0f;
    *oy = 0.0f;
    return;
  }
  float t = (mag - (float)SMAC_PAD_DEADZONE) / (32767.0f - (float)SMAC_PAD_DEADZONE);
  if (t > 1.0f)
    t = 1.0f;
  float s = t * (0.4f + 0.6f * t);
  *ox = (fx / mag) * s;
  *oy = (fy / mag) * s;
}

/* ---- per-family translation ------------------------------------------------ */

static void pad_button(struct smac_input *in, SDL_JoystickID id, int button)
{
  int idx = smac_seats_find(&in->seats, id);
  smac_pad_button btn = map_sdl_button(button);
  smac_command cmd;

  if (idx < 0 || btn == SMAC_PAD_COUNT)
    return;
  cmd = in->bindings.pad[btn];
  if (cmd == SMAC_CMD_NONE)
    return;
  /* Positional commands act at the virtual cursor. */
  queue_event(in, idx, cmd, in->cursor_x, in->cursor_y, 0.0f, 0.0f, 0.0f);
}

static void pad_axis(struct smac_input *in, SDL_JoystickID id, int axis,
                     Sint16 value)
{
  int idx = smac_seats_find(&in->seats, id);

  /* Deflection only accumulates INSIDE the authority domain, at the
   * source: input arriving while the device is inactive must never fire
   * when it is adopted later (smac_seats_adopt bumps no epoch). */
  if (idx < 0 || !smac_seats_authoritative(&in->seats, idx))
    return;
  switch (axis) {
  case SDL_CONTROLLER_AXIS_LEFTX:
    in->pad[idx].ax_lx = value; /* deflection state: no direct command — */
    break;                      /* smac_input_poll moves per tick       */
  case SDL_CONTROLLER_AXIS_LEFTY:
    in->pad[idx].ax_ly = value;
    break;
  case SDL_CONTROLLER_AXIS_RIGHTX:
    in->pad[idx].ax_rx = value;
    break;
  case SDL_CONTROLLER_AXIS_RIGHTY:
    in->pad[idx].ax_ry = value;
    break;
  case SDL_CONTROLLER_AXIS_TRIGGERLEFT: {
    int pressed = value > SMAC_PAD_TRIGGER;
    if (pressed && !in->pad[idx].trig_l)
      queue_event(in, idx, SMAC_CMD_ZOOM_OUT, in->cursor_x, in->cursor_y,
                  0.0f, 0.0f, 0.0f);
    in->pad[idx].trig_l = pressed;
    break;
  }
  case SDL_CONTROLLER_AXIS_TRIGGERRIGHT: {
    int pressed = value > SMAC_PAD_TRIGGER;
    if (pressed && !in->pad[idx].trig_r)
      queue_event(in, idx, SMAC_CMD_ZOOM_IN, in->cursor_x, in->cursor_y,
                  0.0f, 0.0f, 0.0f);
    in->pad[idx].trig_r = pressed;
    break;
  }
  default:
    break;
  }
}

static void mouse_move(struct smac_input *in, Sint32 x, Sint32 y)
{
  int idx = smac_seats_find_kind(&in->seats, SMAC_DEV_MOUSE_KB);
  float px, py;

  /* Authority BEFORE any cursor mutation: an inactive player's mouse must
   * not move the shared cursor a later SELECT of the active player acts
   * at (AGENTS.md rule 3). */
  if (idx < 0 || !smac_seats_authoritative(&in->seats, idx))
    return;
  if (in->desktop_smooth)
    in->pointer_in_window = 1;
  px = in->cursor_x;
  py = in->cursor_y;
  clamp_cursor(in, (float)x, (float)y);
  if (in->desktop_smooth && in->map_mode && in->drag_btn != 0) {
    if (!in->drag_active &&
        fabsf(in->cursor_x - in->drag_x0) +
        fabsf(in->cursor_y - in->drag_y0) >= 5.0f) {
      in->drag_active = 1;
      in->drag_lx = in->drag_x0;
      in->drag_ly = in->drag_y0;
    }
    if (in->drag_active) {
      float pdx = -(in->cursor_x - in->drag_lx);
      float pdy = -(in->cursor_y - in->drag_ly);
      smac_input_event *tail = in->count > 0
        ? &in->queue[(in->head + in->count - 1u) % SMAC_INPUT_QUEUE_CAP] : NULL;
      if (tail && tail->cmd == SMAC_CMD_PAN && tail->device == idx &&
          tail->player == in->seats.dev[idx].player &&
          tail->epoch == in->seats.epoch &&
          tail->instance == in->seats.dev[idx].instance &&
          tail->generation == in->seats.dev[idx].generation) {
        tail->x = in->cursor_x;
        tail->y = in->cursor_y;
        tail->dx += pdx;
        tail->dy += pdy;
      } else {
        queue_event(in, idx, SMAC_CMD_PAN, in->cursor_x, in->cursor_y,
                    pdx, pdy, 0.0f);
      }
      in->drag_lx = in->cursor_x;
      in->drag_ly = in->cursor_y;
    }
    return;
  }
  if (in->desktop_smooth && in->count > 0) {
    smac_input_event *tail =
      &in->queue[(in->head + in->count - 1u) % SMAC_INPUT_QUEUE_CAP];
    if (tail->cmd == SMAC_CMD_CURSOR && tail->device == idx &&
        tail->player == in->seats.dev[idx].player &&
        tail->epoch == in->seats.epoch &&
        tail->instance == in->seats.dev[idx].instance &&
        tail->generation == in->seats.dev[idx].generation) {
      tail->x = in->cursor_x;
      tail->y = in->cursor_y;
      tail->dx += in->cursor_x - px;
      tail->dy += in->cursor_y - py;
      return;
    }
  }
  queue_event(in, idx, SMAC_CMD_CURSOR, in->cursor_x, in->cursor_y,
              in->cursor_x - px, in->cursor_y - py, 0.0f);
}

static void mouse_button(struct smac_input *in, Sint32 x, Sint32 y, Uint8 button)
{
  int idx = smac_seats_find_kind(&in->seats, SMAC_DEV_MOUSE_KB);

  /* The button event carries its own position: a click acts where the
   * mouse is, never at a virtual-cursor position a controller left
   * behind. The cursor follows (authority-gated, like motion). */
  if (idx < 0 || !smac_seats_authoritative(&in->seats, idx))
    return;
  clamp_cursor(in, (float)x, (float)y);
  if (in->desktop_smooth && in->map_mode &&
      (button == SDL_BUTTON_RIGHT || button == SDL_BUTTON_MIDDLE)) {
    if (in->drag_btn != 0)
      return;
    in->drag_btn = button;
    in->drag_active = 0;
    in->drag_x0 = in->drag_lx = in->cursor_x;
    in->drag_y0 = in->drag_ly = in->cursor_y;
    return;
  }
  switch (button) {
  case SDL_BUTTON_LEFT:
    queue_event(in, idx, SMAC_CMD_SELECT, in->cursor_x, in->cursor_y, 0.0f,
                0.0f, 0.0f);
    break;
  case SDL_BUTTON_RIGHT:
    queue_event(in, idx, SMAC_CMD_CONTEXT, in->cursor_x, in->cursor_y, 0.0f,
                0.0f, 0.0f);
    break;
  case SDL_BUTTON_MIDDLE:
    queue_event(in, idx, SMAC_CMD_CANCEL, in->cursor_x, in->cursor_y, 0.0f,
                0.0f, 0.0f);
    break;
  default:
    break;
  }
}

static void mouse_button_up(struct smac_input *in, Uint8 button)
{
  int idx;

  if (!in->desktop_smooth || !in->map_mode ||
      (button != SDL_BUTTON_RIGHT && button != SDL_BUTTON_MIDDLE) ||
      in->drag_btn != (int)button)
    return;
  idx = smac_seats_find_kind(&in->seats, SMAC_DEV_MOUSE_KB);
  if (idx < 0 || !smac_seats_authoritative(&in->seats, idx)) {
    in->drag_btn = 0;
    in->drag_active = 0;
    return;
  }
  if (!in->drag_active)
    queue_event(in, idx,
                button == SDL_BUTTON_RIGHT ? SMAC_CMD_CONTEXT : SMAC_CMD_CANCEL,
                in->cursor_x, in->cursor_y, 0.0f, 0.0f, 0.0f);
  in->drag_btn = 0;
  in->drag_active = 0;
}

static void mouse_wheel(struct smac_input *in, const SDL_MouseWheelEvent *w)
{
  int idx = smac_seats_find_kind(&in->seats, SMAC_DEV_MOUSE_KB);
  float wx, wy;
  int steps, i;

  if (idx < 0 || !w)
    return;
  wx = (float)w->x;
  wy = (float)w->y;
#if SDL_VERSION_ATLEAST(2, 0, 18)
  if (w->preciseX != 0.0f || w->preciseY != 0.0f) {
    wx = w->preciseX;
    wy = w->preciseY;
  }
#endif
  if (w->direction == SDL_MOUSEWHEEL_FLIPPED) {
    wx = -wx;
    wy = -wy;
  }
  if (wx == 0.0f && wy == 0.0f)
    return;
  if (in->desktop_smooth && in->map_mode && wx != 0.0f) {
    in->wheel_y_accum = 0.0f;
    queue_event(in, idx, SMAC_CMD_PAN, in->cursor_x, in->cursor_y,
                wx * 28.0f, -wy * 28.0f, 0.0f);
    return;
  }
  if (fabsf(wy) >= 0.99f) {
    in->wheel_y_accum = 0.0f;
    steps = 1;
  } else {
    float step = in->desktop_smooth && in->map_mode ? 0.45f : 1.0f;
    int limit = in->desktop_smooth && in->map_mode ? 2 : 1;
    if (wy == 0.0f)
      return;
    if ((wy > 0.0f && in->wheel_y_accum < 0.0f) ||
        (wy < 0.0f && in->wheel_y_accum > 0.0f))
      in->wheel_y_accum = 0.0f;
    in->wheel_y_accum += wy;
    steps = 0;
    while (steps < limit && fabsf(in->wheel_y_accum) >= step) {
      in->wheel_y_accum += wy > 0.0f ? -step : step;
      steps++;
    }
  }
  for (i = 0; i < steps; i++)
    queue_event(in, idx, wy > 0.0f ? SMAC_CMD_ZOOM_IN : SMAC_CMD_ZOOM_OUT,
                in->cursor_x, in->cursor_y, 0.0f, 0.0f,
                wy > 0.0f ? SMAC_MOUSE_ZOOM_IN : SMAC_MOUSE_ZOOM_OUT);
}

static void kb_key(struct smac_input *in, int scancode)
{
  int idx = smac_seats_find_kind(&in->seats, SMAC_DEV_MOUSE_KB);
  smac_kb_key key = map_sdl_key(scancode);

  if (idx < 0 || key == SMAC_KB_COUNT)
    return;
  {
    smac_command cmd = in->bindings.kb[key];

    if (cmd == SMAC_CMD_NONE)
      return;
    queue_event(in, idx, cmd, in->cursor_x, in->cursor_y, 0.0f, 0.0f, 0.0f);
  }
}

static unsigned wasd_bit(SDL_Scancode scancode)
{
  switch (scancode) {
  case SDL_SCANCODE_W: return 1u;
  case SDL_SCANCODE_A: return 2u;
  case SDL_SCANCODE_S: return 4u;
  case SDL_SCANCODE_D: return 8u;
  default: return 0u;
  }
}

static unsigned arrow_bit(SDL_Scancode scancode)
{
  switch (scancode) {
  case SDL_SCANCODE_UP: return 1u;
  case SDL_SCANCODE_LEFT: return 2u;
  case SDL_SCANCODE_DOWN: return 4u;
  case SDL_SCANCODE_RIGHT: return 8u;
  default: return 0u;
  }
}

static smac_command arrow_default_cmd(SDL_Scancode scancode)
{
  switch (scancode) {
  case SDL_SCANCODE_UP: return SMAC_CMD_CURSOR_UP;
  case SDL_SCANCODE_DOWN: return SMAC_CMD_CURSOR_DOWN;
  case SDL_SCANCODE_LEFT: return SMAC_CMD_CURSOR_LEFT;
  case SDL_SCANCODE_RIGHT: return SMAC_CMD_CURSOR_RIGHT;
  default: return SMAC_CMD_NONE;
  }
}

static void kb_key_down(struct smac_input *in, const SDL_KeyboardEvent *key)
{
  SDL_Scancode scancode = key->keysym.scancode;

  if (key->repeat)
    return;
  if (in->desktop_smooth && in->map_mode) {
    unsigned wasd = wasd_bit(scancode);
    unsigned arrow = arrow_bit(scancode);
    smac_kb_key mapped = map_sdl_key((int)scancode);
    int idx = smac_seats_find_kind(&in->seats, SMAC_DEV_MOUSE_KB);
    int can_pan = idx >= 0 && smac_seats_authoritative(&in->seats, idx) &&
                  !(key->keysym.mod & (KMOD_CTRL | KMOD_ALT));

    if (wasd && can_pan &&
        !(mapped != SMAC_KB_COUNT && in->bindings.kb[mapped] != SMAC_CMD_NONE)) {
      in->held_wasd |= wasd;
      return;
    }
    if (arrow && can_pan && mapped != SMAC_KB_COUNT &&
        in->bindings.kb[mapped] == arrow_default_cmd(scancode)) {
      in->held_arrow |= arrow;
    }
  }
  kb_key(in, (int)scancode);
}

/* SDL finger -> recognizer slot: a (touchId, fingerId) pair maps to the
 * slot it first touched (same finger id on DIFFERENT touch devices is a
 * different finger); motion/up of an unknown pair is ignored, a third
 * finger while both slots are busy is ignored (the recognizer tracks
 * two). Deterministic in the ordered input sequence — replay-safe. */
static unsigned touch_slot(struct smac_input *in, Uint32 type,
                           SDL_FingerID touch_id, SDL_FingerID finger_id)
{
  for (unsigned i = 0; i < 2; i++)
    if (in->tfinger_used[i] && in->ttouch_id[i] == touch_id &&
        in->tfinger_id[i] == finger_id)
      return i;
  if (type != SDL_FINGERDOWN)
    return 2u; /* up/motion without a tracked down */
  for (unsigned i = 0; i < 2; i++)
    if (!in->tfinger_used[i]) {
      in->tfinger_used[i] = 1;
      in->ttouch_id[i] = touch_id;
      in->tfinger_id[i] = finger_id;
      return i;
    }
  return 2u; /* recognizer full */
}

static void touch_event(struct smac_input *in, Uint32 type,
                        SDL_FingerID touch_id, SDL_FingerID finger_id,
                        float nx, float ny, Uint32 timestamp)
{
  int idx = smac_seats_find_kind(&in->seats, SMAC_DEV_TOUCH);
  unsigned f;
  float x, y;
  smac_input_event ev;

  /* Gestures only build on an authoritative seat: a touch during another
   * player's turn must not leave recognizer state that could fire a
   * command once authority moves (AGENTS.md rule 3). */
  if (idx < 0 || !smac_seats_authoritative(&in->seats, idx))
    return;
  f = touch_slot(in, type, touch_id, finger_id);
  if (f == 2u)
    return;
  x = nx * (float)(in->win_w ? in->win_w : in->w);
  y = ny * (float)(in->win_h ? in->win_h : in->h);
  x = fmaxf(0.0f, fminf(x, in->w > 0 ? (float)(in->w - 1) : 0.0f));
  y = fmaxf(0.0f, fminf(y, in->h > 0 ? (float)(in->h - 1) : 0.0f));
  switch (type) {
  case SDL_FINGERDOWN:
    smac_touch_down(&in->touch, f, x, y, timestamp);
    break;
  case SDL_FINGERMOTION:
    if (smac_touch_move(&in->touch, f, x, y, timestamp, &ev))
      queue_event(in, idx, ev.cmd, ev.x, ev.y, ev.dx, ev.dy, ev.zoom);
    break;
  case SDL_FINGERUP:
    if (smac_touch_up(&in->touch, f, x, y, timestamp, &ev))
      queue_event(in, idx, ev.cmd, ev.x, ev.y, ev.dx, ev.dy, ev.zoom);
    in->tfinger_used[f] = 0; /* slot free for the next finger id */
    break;
  default:
    break;
  }
}

/* ---- public adapter API ---------------------------------------------------- */

struct smac_input *smac_input_create(unsigned w, unsigned h)
{
  struct smac_input *in = calloc(1, sizeof(*in));

  if (in == NULL)
    return NULL;
  if (w == 0)
    w = 1;
  if (h == 0)
    h = 1;
  in->w = w;
  in->h = h;
  in->win_w = w;
  in->win_h = h;
  in->pan_scale = 1.0f;
  in->cursor_x = (float)(w / 2);
  in->cursor_y = (float)(h / 2);
  smac_seats_init(&in->seats);
  smac_bindings_defaults(&in->bindings);
  smac_touch_init(&in->touch);

  if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) == 0) {
    in->sdl_inited = 1;
  } else {
    /* Headless/driverless environments keep mouse+kb and touch paths. */
    smac_log(SMAC_LOG_WARN, "input", "controller subsystem unavailable: %s",
             SDL_GetError());
  }

  /* System devices: mouse+kb is the reference input, touch the D-003a
   * addition. Single-player default adopts both to player 1 (re-adoptable
   * by the hotseat UI later). */
  {
    int m = smac_seats_register(&in->seats, SMAC_DEV_MOUSE_KB, "mouse+kb",
                                SMAC_SEAT_MOUSE_INSTANCE);
    int t = smac_seats_register(&in->seats, SMAC_DEV_TOUCH, "touch",
                                SMAC_SEAT_TOUCH_INSTANCE);

    if (m >= 0)
      smac_seats_adopt(&in->seats, m, 1);
    if (t >= 0)
      smac_seats_adopt(&in->seats, t, 1);
  }
  smac_seats_set_active(&in->seats, 1);
  /* Baseline the handover bracket: the create-time adoption is not a turn
   * change, so the first poll must not flush anything. */
  in->epoch_seen = in->seats.epoch;

  /* Pads attached before boot: same path as hotplug. */
  if (in->sdl_inited) {
    int n = SDL_NumJoysticks();

    for (int i = 0; i < n; i++)
      if (SDL_IsGameController(i))
        pad_added(in, i);
  }
  smac_log(SMAC_LOG_INFO, "input", "%u seat devices, active player %u",
           smac_seats_count(&in->seats), in->seats.active_player);
  return in;
}

void smac_input_destroy(struct smac_input *in)
{
  if (in == NULL)
    return;
  for (int i = 0; i < SMAC_INPUT_MAX_DEVICES; i++)
    if (in->pad[i].gc != NULL)
      SDL_GameControllerClose(in->pad[i].gc);
  if (in->sdl_inited)
    SDL_QuitSubSystem(SDL_INIT_GAMECONTROLLER);
  free(in);
}

smac_seats *smac_input_seats(struct smac_input *in)
{
  return in != NULL ? &in->seats : NULL;
}

const smac_bindings *smac_input_bindings(const struct smac_input *in)
{
  return in != NULL ? &in->bindings : NULL;
}

unsigned smac_input_device_count(const struct smac_input *in)
{
  return in != NULL ? smac_seats_count(&in->seats) : 0;
}

unsigned smac_input_dropped(const struct smac_input *in)
{
  return in != NULL ? in->dropped : 0;
}

int smac_input_load_bindings(struct smac_input *in, const char *path)
{
  int result;

  if (in == NULL)
    return -1;
  result = smac_bindings_load(&in->bindings, path);
  if (result == 0)
    clear_desktop_state(in);
  return result;
}

void smac_input_set_desktop_smooth(struct smac_input *in, int enable)
{
  if (in == NULL)
    return;
  in->desktop_smooth = enable != 0;
  if (!enable)
    clear_desktop_state(in);
}

void smac_input_set_map_mode(struct smac_input *in, int on_map)
{
  if (in == NULL)
    return;
  in->map_mode = on_map != 0;
  if (!on_map)
    clear_desktop_state(in);
}

void smac_input_set_edge_scroll(struct smac_input *in, int enable)
{
  if (in != NULL)
    in->edge_scroll = enable != 0;
}

void smac_input_set_pan_scale(struct smac_input *in, float scale)
{
  if (in == NULL)
    return;
  if (!(scale > 0.0f) || !isfinite(scale))
    scale = 1.0f;
  if (scale < 0.5f)
    scale = 0.5f;
  if (scale > 3.0f)
    scale = 3.0f;
  in->pan_scale = scale;
}

void smac_input_set_viewport(struct smac_input *in, unsigned w, unsigned h)
{
  if (in == NULL || w == 0 || h == 0)
    return;
  in->viewport_locked = 1;
  if (w != in->w || h != in->h) {
    in->w = w;
    in->h = h;
    clear_desktop_state(in);
    clamp_cursor(in, in->cursor_x, in->cursor_y);
    smac_touch_init(&in->touch);
    in->tfinger_used[0] = 0;
    in->tfinger_used[1] = 0;
  }
}

void smac_input_handle_sdl(struct smac_input *in, const void *sdl_event)
{
  const SDL_Event *ev = sdl_event;

  if (in == NULL || ev == NULL)
    return;
  handover_sync(in); /* held state never survives into another turn */
  switch (ev->type) {
  case SDL_CONTROLLERDEVICEADDED:
    pad_added(in, (int)ev->cdevice.which);
    break;
  case SDL_CONTROLLERDEVICEREMOVED:
    pad_removed(in, ev->cdevice.which);
    break;
  case SDL_CONTROLLERBUTTONDOWN:
    pad_button(in, ev->cbutton.which, (int)ev->cbutton.button);
    break;
  case SDL_CONTROLLERAXISMOTION:
    pad_axis(in, ev->caxis.which, (int)ev->caxis.axis, ev->caxis.value);
    break;
  case SDL_MOUSEMOTION:
    if (ev->motion.which != SDL_TOUCH_MOUSEID)
      mouse_move(in, ev->motion.x, ev->motion.y);
    break;
  case SDL_MOUSEBUTTONDOWN:
    if (ev->button.which != SDL_TOUCH_MOUSEID)
      mouse_button(in, ev->button.x, ev->button.y, ev->button.button);
    break;
  case SDL_MOUSEBUTTONUP:
    if (ev->button.which != SDL_TOUCH_MOUSEID)
      mouse_button_up(in, ev->button.button);
    break;
  case SDL_MOUSEWHEEL:
    mouse_wheel(in, &ev->wheel);
    break;
  case SDL_MULTIGESTURE:
    if (in->desktop_smooth && in->map_mode && ev->mgesture.numFingers == 2 &&
        fabsf(ev->mgesture.dDist) > 1e-4f) {
      int idx = smac_seats_find_kind(&in->seats, SMAC_DEV_MOUSE_KB);
      if (idx >= 0 && smac_seats_authoritative(&in->seats, idx)) {
        float factor = 1.0f + ev->mgesture.dDist * 4.0f;
        float ax = in->cursor_x, ay = in->cursor_y;
        if (factor < 0.5f)
          factor = 0.5f;
        if (factor > 2.0f)
          factor = 2.0f;
        if (ev->mgesture.x > 0.0f || ev->mgesture.y > 0.0f) {
          ax = ev->mgesture.x * (float)(in->win_w ? in->win_w : in->w);
          ay = ev->mgesture.y * (float)(in->win_h ? in->win_h : in->h);
          if (ax < 0.0f) ax = 0.0f;
          if (ay < 0.0f) ay = 0.0f;
          if (ax > (float)(in->w - 1u)) ax = (float)(in->w - 1u);
          if (ay > (float)(in->h - 1u)) ay = (float)(in->h - 1u);
        }
        queue_event(in, idx, SMAC_CMD_ZOOM, ax, ay, 0.0f, 0.0f, factor);
      }
    }
    break;
  case SDL_KEYDOWN:
    kb_key_down(in, &ev->key);
    break;
  case SDL_KEYUP:
    in->held_wasd &= ~wasd_bit(ev->key.keysym.scancode);
    in->held_arrow &= ~arrow_bit(ev->key.keysym.scancode);
    if (in->held_arrow == 0)
      in->arrow_hold_ticks = 0;
    break;
  case SDL_FINGERDOWN:
  case SDL_FINGERMOTION:
  case SDL_FINGERUP:
    touch_event(in, ev->type, ev->tfinger.touchId, ev->tfinger.fingerId,
                ev->tfinger.x, ev->tfinger.y, ev->tfinger.timestamp);
    break;
  case SDL_WINDOWEVENT:
    /* Focus loss: no further axis/touch events arrive for held inputs,
     * so all held device state is void from here (SDL re-sends state on
     * the next real input). */
    if (ev->window.event == SDL_WINDOWEVENT_FOCUS_LOST ||
        ev->window.event == SDL_WINDOWEVENT_MINIMIZED ||
        ev->window.event == SDL_WINDOWEVENT_HIDDEN) {
      clear_desktop_state(in);
      for (int i = 0; i < SMAC_INPUT_MAX_DEVICES; i++)
        pad_state_clear(in, i);
      smac_touch_init(&in->touch);
      in->tfinger_used[0] = 0;
      in->tfinger_used[1] = 0;
      break;
    }
    if (ev->window.event == SDL_WINDOWEVENT_ENTER)
      in->pointer_in_window = 1;
    if (ev->window.event == SDL_WINDOWEVENT_LEAVE)
      clear_pointer_state(in);
    /* Touch coordinates are normalized [0,1] and scale with the CURRENT
     * window size — a resize must re-base that mapping. */
    if (ev->window.event == SDL_WINDOWEVENT_SIZE_CHANGED ||
        ev->window.event == SDL_WINDOWEVENT_RESIZED) {
      unsigned nw = (unsigned)ev->window.data1, nh = (unsigned)ev->window.data2;

      clear_pointer_state(in);
      if (nw > 0 && nh > 0) {
        if (nw != in->win_w || nh != in->win_h) {
          in->win_w = nw;
          in->win_h = nh;
          smac_touch_init(&in->touch);
          in->tfinger_used[0] = 0;
          in->tfinger_used[1] = 0;
          smac_log(SMAC_LOG_DEBUG, "input", "window resize %ux%u", nw, nh);
        }
        if (!in->viewport_locked && (nw != in->w || nh != in->h)) {
          in->w = nw;
          in->h = nh;
          clamp_cursor(in, in->cursor_x, in->cursor_y);
        }
      }
    }
    break;
  default:
    break;
  }
}

static void desktop_pan_poll(struct smac_input *in)
{
  int midx = smac_seats_find_kind(&in->seats, SMAC_DEV_MOUSE_KB);
  float pdx = 0.0f, pdy = 0.0f;
  float speed = 14.0f * in->pan_scale;
  int edge_active = 0;
  unsigned vis_w = (in->win_w > 0 && in->win_w < in->w) ? in->win_w : in->w;
  unsigned vis_h = (in->win_h > 0 && in->win_h < in->h) ? in->win_h : in->h;

  if (midx < 0 || !smac_seats_authoritative(&in->seats, midx)) {
    clear_desktop_state(in);
    return;
  }
  if (in->held_wasd & 1u)
    pdy -= 1.0f;
  if (in->held_wasd & 2u)
    pdx -= 1.0f;
  if (in->held_wasd & 4u)
    pdy += 1.0f;
  if (in->held_wasd & 8u)
    pdx += 1.0f;
  if (in->held_arrow != 0 && ++in->arrow_hold_ticks >= 10u) {
    if (in->held_arrow & 1u)
      pdy -= 1.0f;
    if (in->held_arrow & 2u)
      pdx -= 1.0f;
    if (in->held_arrow & 4u)
      pdy += 1.0f;
    if (in->held_arrow & 8u)
      pdx += 1.0f;
  }
  if (pdx == 0.0f && pdy == 0.0f && in->edge_scroll && !in->drag_btn &&
      in->pointer_in_window && vis_w >= 64u && vis_h >= 64u) {
    if (in->cursor_x < 10.0f)
      pdx -= 1.0f;
    else if (in->cursor_x >= (float)(vis_w - 10u))
      pdx += 1.0f;
    if (in->cursor_y < 10.0f)
      pdy -= 1.0f;
    else if (in->cursor_y >= (float)(vis_h - 10u))
      pdy += 1.0f;
    if (pdx != 0.0f || pdy != 0.0f) {
      float ramp;
      edge_active = 1;
      if (in->edge_hold_ticks < 10u)
        in->edge_hold_ticks++;
      ramp = 0.45f + 0.55f * ((float)in->edge_hold_ticks / 10.0f);
      speed = 12.0f * in->pan_scale * ramp;
    }
  }
  if (!edge_active)
    in->edge_hold_ticks = 0u;
  if (pdx != 0.0f && pdy != 0.0f) {
    pdx *= 0.70710678f;
    pdy *= 0.70710678f;
  }
  if (pdx != 0.0f || pdy != 0.0f)
    queue_event(in, midx, SMAC_CMD_PAN, in->cursor_x, in->cursor_y,
                pdx * speed, pdy * speed, 0.0f);
}

void smac_input_poll(struct smac_input *in)
{
  smac_input_event ev;

  if (in == NULL)
    return;
  handover_sync(in);
  if (in->desktop_smooth && in->map_mode)
    desktop_pan_poll(in);
  { /* time-driven touch recognition (long-press) */
    int idx = smac_seats_find_kind(&in->seats, SMAC_DEV_TOUCH);

    if (idx >= 0 && smac_touch_poll(&in->touch, SDL_GetTicks(), &ev))
      queue_event(in, idx, ev.cmd, ev.x, ev.y, ev.dx, ev.dy, ev.zoom);
  }
  /* Hold-to-move: every authoritative pad with deflected sticks emits one
   * CURSOR (left, moving the shared cursor) and/or one PAN (right) per
   * tick — pure function of deflection state + tick count. */
  for (int i = 0; i < SMAC_INPUT_MAX_DEVICES; i++) {
    float lx, ly, rx, ry;

    if (!in->seats.dev[i].in_use ||
        in->seats.dev[i].kind != SMAC_DEV_CONTROLLER)
      continue;
    if (!smac_seats_authoritative(&in->seats, i)) {
      /* Backstop: held state only ever accumulates inside the authority
       * domain (source-gated in pad_axis, invalidated on owner change). */
      pad_state_clear(in, i);
      continue;
    }
    pad_norm_2d(in->pad[i].ax_lx, in->pad[i].ax_ly, &lx, &ly);
    pad_norm_2d(in->pad[i].ax_rx, in->pad[i].ax_ry, &rx, &ry);
    if (lx != 0.0f || ly != 0.0f) {
      /* Deltas are the ACTUAL movement (pre/post clamp), as in mouse_move:
       * a deflection pushing past a window edge reports the real shift. */
      float px = in->cursor_x, py = in->cursor_y;

      clamp_cursor(in, in->cursor_x + lx * SMAC_PAD_CURSOR_STEP,
                   in->cursor_y + ly * SMAC_PAD_CURSOR_STEP);
      queue_event(in, i, SMAC_CMD_CURSOR, in->cursor_x, in->cursor_y,
                  in->cursor_x - px, in->cursor_y - py, 0.0f);
    }
    if (rx != 0.0f || ry != 0.0f)
      queue_event(in, i, SMAC_CMD_PAN, 0.0f, 0.0f, rx * SMAC_PAD_PAN_STEP,
                  ry * SMAC_PAD_PAN_STEP, 0.0f);
  }
}

int smac_input_next(struct smac_input *in, smac_input_event *out)
{
  if (in == NULL || out == NULL)
    return 0;
  while (in->count > 0) {
    smac_input_event *e = &in->queue[in->head];

    in->head = (in->head + 1) % SMAC_INPUT_QUEUE_CAP;
    in->count--;
    /* Domain re-check at dequeue: a command only ever delivers inside the
     * handover epoch it was queued in, from the same physical device
     * (instance id) still owned by the same player. Anything else belonged
     * to a previous turn — stale inputs never cross a handover, even when
     * no poll ran in between (AGENTS.md rule 3). */
    if (e->epoch != in->seats.epoch ||
        !smac_seats_authoritative(&in->seats, e->device) ||
        in->seats.dev[e->device].player != e->player ||
        in->seats.dev[e->device].instance != e->instance ||
        in->seats.dev[e->device].generation != e->generation)
      continue;
    *out = *e;
    return 1;
  }
  return 0;
}
