/* SPDX-License-Identifier: GPL-3.0-or-later */
/* L0-4 gate: multi-device seat registry (active-player authority, handover
 * epoch, hotplug slot recycling), data-driven bindings (defaults, INI-family
 * overrides, forward compatibility), the pure touch recognizer (tap,
 * long-press, pan, pinch) and the SDL adapter (routing, authority gate,
 * queue overflow). SDL events are synthesized in-process — headless, no
 * hardware needed. */
#define _POSIX_C_SOURCE 200809L
#include "input/input.h"

#include <SDL2/SDL.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static int checks_run = 0;
static int checks_failed = 0;
#define CHECK(cond)                                                        \
  do {                                                                     \
    checks_run++;                                                          \
    if (!(cond)) {                                                         \
      fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
      checks_failed = 1;                                                   \
      return;                                                              \
    }                                                                      \
  } while (0)

static int near(float a, float b)
{
  return fabsf(a - b) < 0.01f;
}

/* ---- seat registry -------------------------------------------------------- */

static void test_seats(void)
{
  smac_seats s;
  int m, p1, p2, t, extra;

  smac_seats_init(&s);
  CHECK(s.active_player == 0);
  CHECK(s.epoch == 1);
  CHECK(smac_seats_count(&s) == 0);

  m = smac_seats_register(&s, SMAC_DEV_MOUSE_KB, "mouse+kb", -1);
  p1 = smac_seats_register(&s, SMAC_DEV_CONTROLLER, "pad one", 5);
  p2 = smac_seats_register(&s, SMAC_DEV_CONTROLLER, "pad two", 6);
  t = smac_seats_register(&s, SMAC_DEV_TOUCH, "touch", -2);
  CHECK(m == 0 && p1 == 1 && p2 == 2 && t == 3);
  CHECK(smac_seats_count(&s) == 4);
  CHECK(smac_seats_find(&s, 5) == p1);
  CHECK(smac_seats_find(&s, -2) == t);
  CHECK(smac_seats_find(&s, 99) == -1);
  CHECK(smac_seats_find_kind(&s, SMAC_DEV_CONTROLLER) == p1);
  CHECK(smac_seats_find_kind(&s, SMAC_DEV_TOUCH) == t);
  CHECK(strcmp(smac_seats_device(&s, p1)->name, "pad one") == 0);

  /* duplicate instance refused */
  CHECK(smac_seats_register(&s, SMAC_DEV_CONTROLLER, "dupe", 5) == -1);

  /* adoption + active-player authority (AGENTS.md rule 3) */
  CHECK(smac_seats_adopt(&s, m, 1) == 0);
  CHECK(smac_seats_adopt(&s, p1, 2) == 0);
  CHECK(smac_seats_device(&s, p1)->player == 2);
  CHECK(smac_seats_adopt(&s, p2, SMAC_INPUT_MAX_PLAYERS + 1) == -1);
  CHECK(smac_seats_adopt(&s, p2, 0) == 0); /* 0 = unowned */

  CHECK(smac_seats_set_active(&s, 2) == 0); /* epoch 2 */
  CHECK(s.epoch == 2);
  CHECK(smac_seats_authoritative(&s, p1) == 1);
  CHECK(smac_seats_authoritative(&s, m) == 0);
  CHECK(smac_seats_authoritative(&s, p2) == 0);
  CHECK(smac_seats_authoritative(&s, 99) == 0);

  CHECK(smac_seats_set_active(&s, 0) == 0); /* neutral: everyone passes */
  CHECK(s.epoch == 3);
  CHECK(smac_seats_authoritative(&s, m) == 1);
  CHECK(smac_seats_authoritative(&s, p1) == 1);
  CHECK(smac_seats_authoritative(&s, p2) == 1);

  CHECK(smac_seats_set_active(&s, 2) == 0); /* epoch 4 */
  CHECK(s.epoch == 4);
  CHECK(smac_seats_set_active(&s, 2) == 0); /* same value: no bump */
  CHECK(s.epoch == 4);
  CHECK(smac_seats_set_active(&s, SMAC_INPUT_MAX_PLAYERS + 1) == -1);
  CHECK(s.active_player == 2);

  /* hotplug: unregister frees the slot, indices stay stable, slot reused */
  CHECK(smac_seats_unregister(&s, p2) == 0);
  CHECK(smac_seats_find(&s, 6) == -1);
  CHECK(smac_seats_unregister(&s, p2) == -1);
  CHECK(smac_seats_register(&s, SMAC_DEV_CONTROLLER, "pad two b", 6) == p2);
  CHECK(smac_seats_device(&s, p2)->player == 0); /* fresh slot: unowned */

  CHECK(smac_seats_has_player_device(&s, 2) == 1);
  CHECK(smac_seats_has_player_device(&s, 3) == 0);
  CHECK(smac_seats_has_player_device(&s, 0) == 0);
  CHECK(smac_seats_has_player_device(&s, SMAC_INPUT_MAX_PLAYERS + 1) == 0);

  unsigned gen_before = smac_seats_device(&s, m)->generation;
  CHECK(smac_seats_set_shared(&s, m, 1) == 0 &&
        smac_seats_device(&s, m)->shared == 1 &&
        smac_seats_device(&s, m)->generation > gen_before);
  CHECK(smac_seats_set_shared(&s, m, 1) == 0 &&
        smac_seats_device(&s, m)->generation == gen_before + 1);
  CHECK(smac_seats_set_shared(&s, 99, 1) == -1 &&
        smac_seats_set_shared(&s, -1, 1) == -1);
  CHECK(smac_seats_authoritative(&s, m) == 0);
  CHECK(smac_seats_release_player(&s, 2) == 1 &&
        smac_seats_has_player_device(&s, 2) == 0);
  CHECK(smac_seats_release_player(&s, 0) == 0 &&
        smac_seats_release_player(&s, SMAC_INPUT_MAX_PLAYERS + 1) == 0);
  CHECK(smac_seats_adopt(&s, p1, 2) == 0);

  /* registry capacity */
  extra = 0;
  for (int i = 0; i < SMAC_INPUT_MAX_DEVICES + 4; i++)
    if (smac_seats_register(&s, SMAC_DEV_CONTROLLER, "filler",
                            (int32_t)(100 + i)) >= 0)
      extra++;
  CHECK(extra == SMAC_INPUT_MAX_DEVICES - 4);
  CHECK(smac_seats_count(&s) == (unsigned)SMAC_INPUT_MAX_DEVICES);
}

/* ---- bindings -------------------------------------------------------------- */

static void test_bindings(void)
{
  smac_bindings b;
  const char *path = "smac-test-bindings.ini";
  FILE *f;

  smac_bindings_defaults(&b);
  CHECK(b.pad[SMAC_PAD_A] == SMAC_CMD_SELECT);
  CHECK(b.pad[SMAC_PAD_B] == SMAC_CMD_CANCEL);
  CHECK(b.pad[SMAC_PAD_Y] == SMAC_CMD_CONTEXT);
  CHECK(b.pad[SMAC_PAD_X] == SMAC_CMD_NONE); /* unbound triggers exist */
  CHECK(b.pad[SMAC_PAD_START] == SMAC_CMD_MENU);
  CHECK(b.pad[SMAC_PAD_DPLEFT] == SMAC_CMD_CURSOR_LEFT);
  CHECK(b.kb[SMAC_KB_ESCAPE] == SMAC_CMD_MENU);
  CHECK(b.kb[SMAC_KB_RETURN] == SMAC_CMD_SELECT);

  CHECK(strcmp(smac_command_name(SMAC_CMD_SELECT), "select") == 0);
  CHECK(strcmp(smac_command_name(SMAC_CMD_ZOOM_OUT), "zoom_out") == 0);
  CHECK(smac_command_from_name("CURSOR_UP") == SMAC_CMD_CURSOR_UP);
  CHECK(smac_command_from_name("map_toggle") == SMAC_CMD_MAP_TOGGLE);
  CHECK(smac_command_from_name("bogus") == SMAC_CMD_NONE);
  CHECK(smac_command_from_name(NULL) == SMAC_CMD_NONE);
  CHECK(smac_pad_button_from_name("dpup") == SMAC_PAD_DPUP);
  CHECK(smac_pad_button_from_name("nope") == SMAC_PAD_COUNT);
  CHECK(smac_kb_key_from_name("escape") == SMAC_KB_ESCAPE);
  CHECK(smac_kb_key_from_name(NULL) == SMAC_KB_COUNT);
  CHECK(strcmp(smac_pad_button_name(SMAC_PAD_A), "a") == 0);
  CHECK(strcmp(smac_kb_key_name(SMAC_KB_BACKSPACE), "backspace") == 0);

  /* overrides + forward compatibility: unknown triggers/commands skipped,
   * comments/sections tolerated, [pad] section allows bare triggers */
  smac_bindings_parse(&b,
                      "; comment\n"
                      "pad.a = cancel\n"
                      "kb.return = context\n"
                      "pad.nope = menu\n"
                      "pad.b = bogus\n"
                      "\n"
                      "[pad]\n"
                      "dpleft = map_toggle\n"
                      "[bogus section]\n"
                      "x = menu\n");
  CHECK(b.pad[SMAC_PAD_A] == SMAC_CMD_CANCEL);
  CHECK(b.pad[SMAC_PAD_B] == SMAC_CMD_CANCEL); /* bogus value kept default */
  CHECK(b.pad[SMAC_PAD_X] == SMAC_CMD_NONE);   /* unknown section ignored  */
  CHECK(b.pad[SMAC_PAD_DPLEFT] == SMAC_CMD_MAP_TOGGLE);
  CHECK(b.kb[SMAC_KB_RETURN] == SMAC_CMD_CONTEXT);
  CHECK(b.kb[SMAC_KB_ESCAPE] == SMAC_CMD_MENU);

  /* explicit "none" unbinds */
  smac_bindings_parse(&b, "pad.a = none\n");
  CHECK(b.pad[SMAC_PAD_A] == SMAC_CMD_NONE);

  /* file load: present file applies, missing file keeps defaults */
  f = fopen(path, "wb");
  CHECK(f != NULL);
  if (f != NULL) {
    fputs("[pad]\na = context\nstart = map_toggle\n", f);
    fclose(f);
  }
  smac_bindings_defaults(&b);
  CHECK(smac_bindings_load(&b, path) == 0);
  CHECK(b.pad[SMAC_PAD_A] == SMAC_CMD_CONTEXT);
  CHECK(b.pad[SMAC_PAD_START] == SMAC_CMD_MAP_TOGGLE);
  remove(path);
  CHECK(smac_bindings_load(&b, "/nonexistent/smac-bindings.ini") == 0);
  CHECK(b.pad[SMAC_PAD_A] == SMAC_CMD_CONTEXT);
}

/* ---- touch recognizer ------------------------------------------------------ */

static void test_touch(void)
{
  smac_touch t;
  smac_input_event ev;

  smac_touch_init(&t);

  /* tap: quick release inside slop -> SELECT at the down position */
  smac_touch_down(&t, 0, 100.0f, 100.0f, 0);
  CHECK(smac_touch_move(&t, 0, 104.0f, 103.0f, 100, &ev) == 0);
  CHECK(smac_touch_up(&t, 0, 105.0f, 104.0f, 150, &ev) == 1);
  CHECK(ev.cmd == SMAC_CMD_SELECT);
  CHECK(near(ev.x, 100.0f) && near(ev.y, 100.0f));

  /* drag: beyond slop -> continuous PAN, no tap on release */
  smac_touch_down(&t, 0, 100.0f, 100.0f, 0);
  CHECK(smac_touch_move(&t, 0, 105.0f, 103.0f, 20, &ev) == 0);
  CHECK(smac_touch_move(&t, 0, 120.0f, 108.0f, 40, &ev) == 1);
  CHECK(ev.cmd == SMAC_CMD_PAN);
  CHECK(near(ev.dx, 15.0f) && near(ev.dy, 5.0f));
  CHECK(smac_touch_move(&t, 0, 130.0f, 110.0f, 60, &ev) == 1);
  CHECK(near(ev.dx, 10.0f) && near(ev.dy, 2.0f));
  CHECK(smac_touch_up(&t, 0, 130.0f, 110.0f, 80, &ev) == 0);

  /* long-press: stationary hold -> CONTEXT once, then no tap */
  smac_touch_down(&t, 0, 200.0f, 200.0f, 0);
  CHECK(smac_touch_poll(&t, 500, &ev) == 0);
  CHECK(smac_touch_poll(&t, 600, &ev) == 1);
  CHECK(ev.cmd == SMAC_CMD_CONTEXT);
  CHECK(near(ev.x, 200.0f) && near(ev.y, 200.0f));
  CHECK(smac_touch_poll(&t, 700, &ev) == 0);
  CHECK(smac_touch_up(&t, 0, 200.0f, 200.0f, 750, &ev) == 0);

  /* pinch: two fingers -> ZOOM around the centroid; no tap after */
  smac_touch_down(&t, 0, 100.0f, 100.0f, 0);
  smac_touch_down(&t, 1, 200.0f, 100.0f, 10);
  CHECK(smac_touch_move(&t, 0, 110.0f, 100.0f, 20, &ev) == 1);
  CHECK(ev.cmd == SMAC_CMD_ZOOM);
  CHECK(near(ev.zoom, 0.9f));
  CHECK(near(ev.x, 155.0f) && near(ev.y, 100.0f));
  CHECK(smac_touch_up(&t, 1, 200.0f, 100.0f, 30, &ev) == 0);
  CHECK(smac_touch_up(&t, 0, 110.0f, 100.0f, 40, &ev) == 0);

  /* separate sequential taps on either finger index */
  smac_touch_down(&t, 1, 10.0f, 10.0f, 100);
  CHECK(smac_touch_up(&t, 1, 11.0f, 11.0f, 200, &ev) == 1);
  CHECK(ev.cmd == SMAC_CMD_SELECT);
}

/* ---- SDL adapter ----------------------------------------------------------- */

static void feed(struct smac_input *in, const SDL_Event *e)
{
  smac_input_handle_sdl(in, e);
}

static SDL_Event mk(Uint32 type)
{
  SDL_Event e;

  memset(&e, 0, sizeof(e));
  e.type = type;
  return e;
}

/* CHECK's early `return;` only works in void tests, so this helper checks
 * by hand; a failed pop yields a zeroed event (never uninitialized reads). */
static smac_input_event expect(struct smac_input *in, smac_command want)
{
  smac_input_event ev;

  memset(&ev, 0, sizeof(ev));
  checks_run++;
  if (!smac_input_next(in, &ev)) {
    fprintf(stderr, "FAIL %s:%d: queue empty, expected %s\n", __FILE__,
            __LINE__, smac_command_name(want));
    checks_failed = 1;
    return ev;
  }
  if (ev.cmd != want) {
    fprintf(stderr, "FAIL %s:%d: expected %s, got %s\n", __FILE__, __LINE__,
            smac_command_name(want), smac_command_name(ev.cmd));
    checks_failed = 1;
  }
  return ev;
}

static void expect_empty(struct smac_input *in)
{
  smac_input_event ev;

  CHECK(smac_input_next(in, &ev) == 0);
}

static void test_adapter(void)
{
  struct smac_input *in = smac_input_create(320, 240);
  smac_seats *seats;
  smac_input_event ev;
  SDL_Event e;
  int mouse, pad;

  CHECK(in != NULL);
  if (in == NULL)
    return;
  seats = smac_input_seats(in);
  CHECK(seats != NULL);
  /* mouse+kb and touch are always there; host-attached controllers are
   * opened too, so no exact count / fixed indices on real hardware. */
  CHECK(smac_input_device_count(in) >= 2);
  CHECK(seats->active_player == 1);
  mouse = smac_seats_find_kind(seats, SMAC_DEV_MOUSE_KB);
  CHECK(mouse >= 0);
  CHECK(smac_seats_device(seats, mouse)->player == 1);

  /* mouse+kb reference path: motion, select, context, wheel, key */
  e = mk(SDL_MOUSEMOTION);
  e.motion.which = 0;
  e.motion.x = 100;
  e.motion.y = 50;
  feed(in, &e);
  ev = expect(in, SMAC_CMD_CURSOR);
  CHECK(ev.device == mouse && ev.player == 1);
  CHECK(near(ev.dx, -60.0f) && near(ev.dy, -70.0f)); /* cursor was centered */

  e = mk(SDL_MOUSEBUTTONDOWN); /* carries its own position, as real SDL does */
  e.button.which = 0;
  e.button.button = SDL_BUTTON_LEFT;
  e.button.x = 100;
  e.button.y = 50;
  feed(in, &e);
  ev = expect(in, SMAC_CMD_SELECT);
  CHECK(near(ev.x, 100.0f) && near(ev.y, 50.0f));

  e.button.button = SDL_BUTTON_RIGHT;
  feed(in, &e);
  expect(in, SMAC_CMD_CONTEXT);

  e = mk(SDL_MOUSEWHEEL);
  e.wheel.y = -1;
  feed(in, &e);
  ev = expect(in, SMAC_CMD_ZOOM_OUT);
  CHECK(near(ev.zoom, 0.8f));

  e = mk(SDL_KEYDOWN);
  e.key.keysym.scancode = SDL_SCANCODE_ESCAPE;
  feed(in, &e);
  expect(in, SMAC_CMD_MENU);
  e.key.repeat = 1;
  feed(in, &e); /* key repeat swallowed */
  expect_empty(in);

  /* touch-first path through the adapter: normalized SDL coords -> px */
  e = mk(SDL_FINGERDOWN);
  e.tfinger.touchId = 0;
  e.tfinger.fingerId = 0;
  e.tfinger.x = 0.25f;
  e.tfinger.y = 0.25f;
  e.tfinger.timestamp = 10;
  feed(in, &e);
  e.type = SDL_FINGERUP;
  e.tfinger.x = 0.26f;
  e.tfinger.y = 0.26f;
  e.tfinger.timestamp = 100;
  feed(in, &e);
  ev = expect(in, SMAC_CMD_SELECT);
  CHECK(near(ev.x, 80.0f) && near(ev.y, 60.0f));
  CHECK(smac_seats_find_kind(seats, SMAC_DEV_TOUCH) == 1);

  /* synthesized touch-mouse events must not double-fire */
  e = mk(SDL_MOUSEBUTTONDOWN);
  e.button.which = SDL_TOUCH_MOUSEID;
  e.button.button = SDL_BUTTON_LEFT;
  feed(in, &e);
  expect_empty(in);

  /* controller path: fake pad (no hardware) via data-driven bindings */
  pad = smac_seats_register(seats, SMAC_DEV_CONTROLLER, "testpad", 77);
  CHECK(pad >= 0);
  CHECK(smac_seats_adopt(seats, pad, 1) == 0);

  e = mk(SDL_CONTROLLERBUTTONDOWN);
  e.cbutton.which = 77;
  e.cbutton.button = SDL_CONTROLLER_BUTTON_A;
  feed(in, &e);
  ev = expect(in, SMAC_CMD_SELECT);
  CHECK(ev.device == pad);

  e.cbutton.button = SDL_CONTROLLER_BUTTON_X; /* unbound trigger */
  feed(in, &e);
  expect_empty(in);

  e.cbutton.button = SDL_CONTROLLER_BUTTON_DPAD_UP;
  feed(in, &e);
  expect(in, SMAC_CMD_CURSOR_UP);

  e = mk(SDL_CONTROLLERAXISMOTION); /* deflection is state, not a command */
  e.caxis.which = 77;
  e.caxis.axis = SDL_CONTROLLER_AXIS_LEFTX;
  e.caxis.value = 32767;
  feed(in, &e);
  expect_empty(in); /* nothing until the tick pass */
  smac_input_poll(in); /* held stick moves exactly once per tick */
  ev = expect(in, SMAC_CMD_CURSOR);
  CHECK(near(ev.dx, 12.0f));
  smac_input_poll(in); /* still held: keeps moving at tick rate */
  ev = expect(in, SMAC_CMD_CURSOR);
  CHECK(near(ev.dx, 12.0f));
  e.caxis.value = 0;
  feed(in, &e);
  smac_input_poll(in);
  expect_empty(in);
  e.caxis.value = 32767;

  e.caxis.axis = SDL_CONTROLLER_AXIS_TRIGGERLEFT; /* edge-triggered zoom */
  feed(in, &e);
  expect(in, SMAC_CMD_ZOOM_OUT);
  feed(in, &e); /* still held: no repeat */
  expect_empty(in);
  e.caxis.value = 0;
  feed(in, &e);
  expect_empty(in);

  e = mk(SDL_CONTROLLERBUTTONDOWN); /* unknown instance: ignored */
  e.cbutton.which = 55;
  e.cbutton.button = SDL_CONTROLLER_BUTTON_A;
  feed(in, &e);
  expect_empty(in);

  /* active-player authority: player 2's turn ignores player 1's devices */
  CHECK(smac_seats_set_active(seats, 2) == 0);
  e = mk(SDL_MOUSEBUTTONDOWN);
  e.button.which = 0;
  e.button.button = SDL_BUTTON_LEFT;
  feed(in, &e);
  expect_empty(in);
  CHECK(smac_seats_set_active(seats, 1) == 0);
  feed(in, &e);
  expect(in, SMAC_CMD_SELECT);

  /* queue overflow is counted, never corrupted */
  e = mk(SDL_MOUSEMOTION);
  e.motion.which = 0;
  e.motion.x = 10;
  e.motion.y = 10;
  for (int i = 0; i < SMAC_INPUT_QUEUE_CAP * 2 + 10; i++)
    feed(in, &e);
  CHECK(smac_input_dropped(in) > 0);
  {
    unsigned got = 0;

    while (smac_input_next(in, &ev))
      got++;
    CHECK(got == (unsigned)SMAC_INPUT_QUEUE_CAP);
  }

  smac_input_destroy(in);
}

int main(void)
{
  test_seats();
  test_bindings();
  test_touch();
  test_adapter();
  printf("%s: input (%d checks)\n", checks_failed ? "FAIL" : "PASS",
         checks_run);
  return checks_failed;
}
