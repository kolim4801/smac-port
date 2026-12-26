/* SPDX-License-Identifier: GPL-3.0-or-later */
/* smacport entry point. L0-3: settings INI + SDL2 window + fixed-tick loop
 * presenting the test-pattern scene over the selected render path (AUTO =
 * GLES2 with software fallback; the headless dummy driver lands on soft).
 * --ticks N stays the deterministic, present-free smoke pass. L0-5 adds the
 * --replay N determinism gate: a fixed synthetic script (inputs + hotseat
 * handover + seeded combat rolls) hashed per turn over canonical field
 * bytes must yield the identical FNV-1a/64 digest in every pass. */
#define _POSIX_C_SOURCE 200809L
#include "core/core.h"
#include "core/log.h"
#include "core/replay.h"
#include "core/rng.h"
#include "input/input.h"
#include "net/matchmaker.h"
#include "net/pbem.h"
#include "net/net_mp.h"
#include "platform/platform.h"
#include "render/render.h"
#include "ui/session.h"
#include "ui/internal.h"

#include <SDL2/SDL.h>
#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const graphics_mode_names[] = {"classic", "enhanced", "ultra"};

static volatile sig_atomic_t g_mm_stop = 0;

static void on_mm_sig(int sig)
{
  (void)sig;
  g_mm_stop = 1;
}

struct app {
  char lobby_ip[64];
  uint16_t lobby_port;
  uint16_t lobby_game_port;
  char lobby_ruleset[8];
  char lobby_room_name[48];
  uint32_t lobby_room_id;
  char lobby_token[SMAC_MATCHMAKER_TOKEN_LEN + 1];
  uint64_t next_lobby_hb_ms;
  uint8_t hb_cur_players;
  uint8_t last_hb_players;
  SDL_Thread *hb_thread;
  SDL_atomic_t hb_running;
  uint16_t hb_port;
  uint16_t hb_game_port;
  char hb_ruleset[8];
  char hb_room_name[48];
  uint32_t hb_room_id;
  char hb_token[SMAC_MATCHMAKER_TOKEN_LEN + 1];
  uint32_t hb_new_room_id;
  char hb_new_token[SMAC_MATCHMAKER_TOKEN_LEN + 1];
  uint8_t hb_reregistered;
  struct smac_renderer *ren;
  struct smac_scene scene;
  struct smac_input *input;
  uint32_t input_events;
  smac_session session;
  SDL_AudioDeviceID audio_dev;
  int has_session;
  uint8_t synced_shader_mode;
  int zoom_was_active;
  int dirty;
  int uploaded;
  uint32_t *prev_fb;
  unsigned prev_vw, prev_vh;
  int has_prev_fb;
  int32_t prev_cam_cx, prev_cam_cy, prev_cam_px, prev_cam_py;
  uint16_t prev_cam_tw;
  uint8_t prev_cam_valid;
  uint32_t *movie_bar_fb;
  unsigned movie_bar_w, movie_bar_h;
  int movie_bar_paused, movie_bar_valid;
  unsigned pending_resize_w, pending_resize_h;
  int has_pending_resize;
};

static void SDLCALL audio_cb(void *userdata, Uint8 *stream, int len)
{
  struct app *a = userdata;
  if (!stream || len <= 0) return;
  size_t total_bytes = (size_t)len;
  size_t frames = total_bytes / (2u * sizeof(int16_t));
  size_t mixed = 0;
  if (a && a->has_session && frames > 0)
    mixed = smac_audio_mix_locked(&a->session.audio, (int16_t *)stream, frames);
  memset(stream + mixed * 2u * sizeof(int16_t), 0,
         total_bytes - mixed * 2u * sizeof(int16_t));
}

static void sdl_audio_lock(void *userdata)
{
  struct app *a = userdata;
  if (a && a->audio_dev != 0) SDL_LockAudioDevice(a->audio_dev);
}

static void sdl_audio_unlock(void *userdata)
{
  struct app *a = userdata;
  if (a && a->audio_dev != 0) SDL_UnlockAudioDevice(a->audio_dev);
}

static void resize_view(struct app *a, unsigned w, unsigned h)
{
  if (!a->ren)
    return;
  if (a->has_session) {
    smac_session *s = &a->session;
    unsigned old_w = s->vw, old_h = s->vh;
    if (w == old_w && h == old_h)
      return;

    /* Hold the previous frame until both resizes have succeeded. */
    uint32_t *old_fb = s->fb;
    s->fb = NULL;
    if (smac_session_resize(s, w, h) != 0) {
      s->fb = old_fb;
      return;
    }
    if (smac_renderer_resize(a->ren, w, h) != 0) {
      free(s->fb);
      s->fb = old_fb;
      s->vw = old_w;
      s->vh = old_h;
      smac_ui_resize(&s->ui, old_w, old_h);
      return;
    }
    free(old_fb);
  } else {
    if (w == a->scene.w && h == a->scene.h)
      return;
    if (smac_renderer_resize(a->ren, w, h) != 0)
      return;
    smac_scene_test_pattern(&a->scene, w, h);
  }
  a->dirty = 1;
  a->uploaded = 0;
  a->has_prev_fb = 0;
  a->prev_cam_valid = 0;
  a->movie_bar_valid = 0;
}

static void sync_input_viewport(struct app *a)
{
  if (a->input == NULL)
    return;
  unsigned vw = a->has_session ? a->session.vw : a->scene.w;
  unsigned vh = a->has_session ? a->session.vh : a->scene.h;
  if (vw > 0 && vh > 0)
    smac_input_set_viewport(a->input, vw, vh);
}

static void apply_pending_resize(struct app *a)
{
  if (!a->has_pending_resize) return;
  a->has_pending_resize = 0;
  resize_view(a, a->pending_resize_w, a->pending_resize_h);
  sync_input_viewport(a);
}

static void sync_input_map_mode(struct app *a)
{
  smac_input_set_map_mode(a->input,
                          a->has_session && !a->session.movie.active &&
                          a->session.ui.screen == SMAC_UI_SCREEN_MAP &&
                          !a->session.ui.radial_open &&
                          !a->session.ui.cheat_sheet_open);
}

static void sync_shader_mode(struct app *a)
{
  if (a && a->has_session && a->ren && a->session.ui.gpu_shader_active &&
      a->synced_shader_mode != a->session.ui.prefs.shader_mode) {
    (void)smac_renderer_set_shader_mode(a->ren, a->session.ui.prefs.shader_mode);
    a->synced_shader_mode = a->session.ui.prefs.shader_mode;
    a->dirty = 1;
    a->uploaded = 0;
    a->has_prev_fb = 0;
    a->prev_cam_valid = 0;
    a->movie_bar_valid = 0;
  }
}

static void on_event(void *user, const void *sdl_event)
{
  struct app *a = user;
  const SDL_Event *ev = sdl_event;

  sync_input_map_mode(a);
  smac_input_handle_sdl(a->input, sdl_event);

  if (ev && ev->type == SDL_WINDOWEVENT &&
      (ev->window.event == SDL_WINDOWEVENT_SIZE_CHANGED ||
       ev->window.event == SDL_WINDOWEVENT_RESIZED) &&
      ev->window.data1 > 0 && ev->window.data2 > 0) {
    unsigned w = (unsigned)ev->window.data1, h = (unsigned)ev->window.data2;
    w = w < 320u ? 320u : (w > 4096u ? 4096u : w);
    h = h < 240u ? 240u : (h > 4096u ? 4096u : h);
    a->pending_resize_w = w;
    a->pending_resize_h = h;
    a->has_pending_resize = 1;
  }

  if (a->has_session && ev && ev->type == SDL_WINDOWEVENT &&
      (ev->window.event == SDL_WINDOWEVENT_FOCUS_LOST ||
       ev->window.event == SDL_WINDOWEVENT_MINIMIZED ||
       ev->window.event == SDL_WINDOWEVENT_HIDDEN)) {
    a->session.ui.cam_vel_x = 0.0f;
    a->session.ui.cam_vel_y = 0.0f;
  }
  if (a->has_session && ev && ev->type == SDL_WINDOWEVENT &&
      (ev->window.event == SDL_WINDOWEVENT_LEAVE || ev->window.event == SDL_WINDOWEVENT_FOCUS_LOST ||
       ev->window.event == SDL_WINDOWEVENT_MINIMIZED || ev->window.event == SDL_WINDOWEVENT_HIDDEN) &&
      a->session.ui.hover_valid) {
    a->session.ui.hover_valid = 0;
    a->dirty = 1;
  }

  if (a->has_session && ev && ev->type == SDL_KEYDOWN && !ev->key.repeat) {
    SDL_Keymod mods = (SDL_Keymod)ev->key.keysym.mod;
    SDL_Scancode sc = ev->key.keysym.scancode;

    if (sc == SDL_SCANCODE_F10 && !(mods & (KMOD_SHIFT | KMOD_CTRL | KMOD_ALT | KMOD_GUI | KMOD_MODE))) {
      static const char *const statuses[] = {"Graphics: Classic", "Graphics: Enhanced", "Graphics: Ultra"};
      a->session.ui.prefs.graphics_mode = (uint8_t)((a->session.ui.prefs.graphics_mode + 1u) % 3u);
      a->session.ui.cam.graphics_mode = a->session.ui.prefs.graphics_mode;
      snprintf(a->session.ui.status_msg, sizeof a->session.ui.status_msg, "%s",
               statuses[a->session.ui.prefs.graphics_mode]);
      a->dirty = 1;
      return;
    }
    if (sc == SDL_SCANCODE_F11 && (mods & KMOD_SHIFT)) {
      a->session.ui.prefs.shader_mode = (uint8_t)((a->session.ui.prefs.shader_mode + 1u) % 3u);
      sync_shader_mode(a);
      snprintf(a->session.ui.status_msg, sizeof a->session.ui.status_msg, "Shader: Sharp/Integer/CRT");
      a->dirty = 1;
      return;
    }
    if (sc == SDL_SCANCODE_F12) {
      a->session.ui.screenshot_requested = 1;
      a->dirty = 1;
      return;
    }
    if (sc == SDL_SCANCODE_F1) {
      a->session.ui.cheat_sheet_open = !a->session.ui.cheat_sheet_open;
      a->dirty = 1;
      return;
    }
    if (a->session.ui.screen == SMAC_UI_SCREEN_MAP) {
      if (sc == SDL_SCANCODE_Y && !(mods & (KMOD_CTRL | KMOD_ALT))) {
        a->session.ui.prefs.show_yields = !a->session.ui.prefs.show_yields;
        a->session.ui.cam.show_yields = a->session.ui.prefs.show_yields;
        snprintf(a->session.ui.status_msg, sizeof a->session.ui.status_msg, "Tile yields on/off");
        a->dirty = 1;
        return;
      }
      if (sc == SDL_SCANCODE_B && (mods & KMOD_ALT)) {
        a->session.ui.prefs.colony_preview = !a->session.ui.prefs.colony_preview;
        a->session.ui.cam.colony_preview = a->session.ui.prefs.colony_preview;
        snprintf(a->session.ui.status_msg, sizeof a->session.ui.status_msg, "Colony preview on/off");
        a->dirty = 1;
        return;
      }
      if (sc == SDL_SCANCODE_Q && !(mods & (KMOD_CTRL | KMOD_ALT))) {
        a->session.ui.radial_open = !a->session.ui.radial_open;
        a->dirty = 1;
        return;
      }
      if ((sc == SDL_SCANCODE_EQUALS || sc == SDL_SCANCODE_KP_PLUS || sc == SDL_SCANCODE_MINUS || sc == SDL_SCANCODE_KP_MINUS) && !(mods & KMOD_CTRL)) {
        int old_tw = a->session.ui.cam.tile_w ? a->session.ui.cam.tile_w : SMAC_ISO_DEFAULT_TILE_W;
        int next = (int)a->session.ui.cam.zoom_step + ((sc == SDL_SCANCODE_EQUALS || sc == SDL_SCANCODE_KP_PLUS) ? 1 : -1);
        smac_ui_set_zoom_step(&a->session.ui.cam, (uint8_t)(next < 0 ? 0 : (next > 4 ? 4 : next)));
        if (a->session.ui.cam_smooth_enabled && a->session.ui.cam.tile_w != old_tw) {
          smac_ui_state *ui = &a->session.ui;
          smac_ui_layout lay;
          smac_ui_compute_layout_for_ui(ui, ui->viewport_w, ui->viewport_h, &lay);
          if (ui->gpu_zoom_preview && !ui->editor_paint_mode && lay.has_console && lay.top_bar.h == 0 && lay.console_panel.y > 0) {
            unsigned base = (unsigned)old_tw < ui->cam.tile_w ? (unsigned)old_tw : ui->cam.tile_w;
            if (ui->cam_zoom_base_tw >= 40u && ui->cam_zoom_base_tw < base)
              base = ui->cam_zoom_base_tw;
            ui->cam_zoom_base_tw = base;
          } else { ui->cam_zoom_base_tw = 0u; }
          int vis_h = (lay.has_console && lay.bottom_bar.y > 0) ? lay.bottom_bar.y : (int)ui->viewport_h;
          ui->cam_zoom_tw = ui->cam_zoom_tw > 0.0f ? ui->cam_zoom_tw : (float)old_tw;
          ui->cam_zoom_prev_tw = ui->cam_zoom_tw;
          ui->cam_zoom_anchor_x = (float)(ui->viewport_w / 2u);
          ui->cam_zoom_anchor_y = (float)(vis_h / 2);
        }
        a->dirty = 1;
        return;
      }
    }
  }
  if (a->has_session && ev && ev->type == SDL_CONTROLLERBUTTONDOWN) {
    if (ev->cbutton.button == SDL_CONTROLLER_BUTTON_RIGHTSTICK) {
      a->session.ui.cheat_sheet_open = !a->session.ui.cheat_sheet_open;
      a->dirty = 1;
    }
    if (a->session.ui.screen == SMAC_UI_SCREEN_MAP &&
        ev->cbutton.button == SDL_CONTROLLER_BUTTON_X) {
      a->session.ui.radial_open = !a->session.ui.radial_open;
      a->dirty = 1;
    }
  }
}

static int lobby_hb_worker(void *userdata)
{
  struct app *a = userdata;
  a->hb_reregistered = 0;
  if (smac_matchmaker_heartbeat(a->lobby_ip, a->hb_port,
                               a->hb_room_id, a->hb_token, a->hb_cur_players) != 0) {
    smac_log(SMAC_LOG_WARN, "matchmaker", "failed to refresh lobby room %u",
             (unsigned)a->hb_room_id);
    if (smac_matchmaker_register(a->lobby_ip, a->hb_port, a->hb_game_port,
                                a->hb_cur_players, 7, a->hb_ruleset, a->hb_room_name,
                                &a->hb_new_room_id, a->hb_new_token,
                                sizeof a->hb_new_token) == 0) {
      a->hb_reregistered = 1;
      smac_log(SMAC_LOG_INFO, "matchmaker", "re-registered lobby room %u",
               (unsigned)a->hb_new_room_id);
    }
  }
  SDL_AtomicSet(&a->hb_running, 0);
  return 0;
}

static void reap_lobby_hb(struct app *a)
{
  if (a->hb_thread) {
    SDL_WaitThread(a->hb_thread, NULL);
    a->hb_thread = NULL;
    if (a->hb_reregistered) {
      a->lobby_room_id = a->hb_new_room_id;
      memcpy(a->lobby_token, a->hb_new_token, sizeof a->lobby_token);
      a->hb_reregistered = 0;
    }
  }
}

static void on_tick(void *user, uint32_t index)
{
  struct app *a = user;
  smac_input_event ev;

  if (a->lobby_room_id != 0 && SDL_AtomicGet(&a->hb_running) == 0) {
    reap_lobby_hb(a);
    uint64_t now = SDL_GetTicks64();
    uint8_t cur = (a->has_session && a->session.ui.mp_peer_count > 0)
                    ? a->session.ui.mp_peer_count : 1u;
    if (cur > 7u) cur = 7u;
    if (now >= a->next_lobby_hb_ms || cur != a->last_hb_players) {
      a->hb_port = a->lobby_port;
      a->hb_game_port = a->lobby_game_port;
      memcpy(a->hb_ruleset, a->lobby_ruleset, sizeof a->hb_ruleset);
      memcpy(a->hb_room_name, a->lobby_room_name, sizeof a->hb_room_name);
      a->hb_room_id = a->lobby_room_id;
      a->hb_cur_players = cur;
      memcpy(a->hb_token, a->lobby_token, sizeof a->hb_token);
      SDL_AtomicSet(&a->hb_running, 1);
      a->hb_thread = SDL_CreateThread(lobby_hb_worker, "smac-mm-hb", a);
      if (!a->hb_thread) SDL_AtomicSet(&a->hb_running, 0);
      else a->last_hb_players = cur;
      a->next_lobby_hb_ms = now + 30000u;
    }
  }
  apply_pending_resize(a);
  (void)index;
  if (a->has_session) {
    smac_audio_service_reloads(&a->session.audio);
    ++a->session.ui.anim_tick;
    uint32_t dt_ms = (index % 3u) == 0u ? 16u : 17u;
    if (smac_session_tick(&a->session, dt_ms) > 0)
      a->dirty = 1;
    const smac_iso_assets *as = &a->session.assets;
    if (a->session.ui.screen == SMAC_UI_SCREEN_MAP &&
        !a->session.movie.active &&
        (as->voxel_bake_deferred ||
         (a->session.ui.cam.graphics_mode >= 2u &&
          (a->session.ui.anim_tick % 2u) == 0u) ||
         ((a->session.ui.anim_tick % 6u) == 0u &&
          (as->last_frame_has_water_anim || as->last_frame_has_unit_anim ||
           as->last_frame_has_ui_anim)) ||
         ((a->session.ui.anim_tick % 4u) == 0u &&
          (as->last_frame_cursor_visible || as->last_frame_has_mono_anim))))
      a->dirty = 1;
  }
  /* time-driven input (touch long-press) + drain the command stream */
  sync_input_map_mode(a);
  smac_input_poll(a->input);
  if (a->has_session &&
      smac_ui_sync_seats(&a->session.ui, &a->session.world, smac_input_seats(a->input)) > 0)
    a->dirty = 1;
  while (smac_input_next(a->input, &ev)) {
    a->input_events++;
    smac_log(SMAC_LOG_TRACE, "input", "tick %u: %s (device %d, player %u)",
             (unsigned)index, smac_command_name(ev.cmd), ev.device,
             ev.player);
    if (a->has_session) {
      if (smac_session_handle_event(&a->session, smac_input_seats(a->input), &ev) > 0)
        a->dirty = 1;
      sync_shader_mode(a);
      if (a->session.ui.quit_requested) {
        SDL_Event q;

        SDL_zero(q);
        q.type = SDL_QUIT;
        SDL_PushEvent(&q);
      }
    }
  }
  if (a->has_session) {
    float tw = (float)(a->session.ui.cam.tile_w ? a->session.ui.cam.tile_w : SMAC_ISO_DEFAULT_TILE_W);
    float scale = (tw / 80.0f) * sqrtf((float)a->session.vw / 1024.0f);
    smac_input_set_pan_scale(a->input, scale < 0.75f ? 0.75f : (scale > 2.0f ? 2.0f : scale));
    if (!a->dirty && a->session.ui.screen == SMAC_UI_SCREEN_MAP &&
        !a->session.movie.active && !a->session.ui.ai_turn_pending) {
      smac_ui_layout lay;
      smac_iso_camera pcam;
      smac_ui_compute_layout_for_ui(&a->session.ui, a->session.vw, a->session.vh, &lay);
      smac_ui_display_camera(&a->session.ui, &lay, a->session.vw, a->session.vh, &pcam);
      int pviewer = a->session.ui.reveal_map ? 0 : a->session.ui.viewer_faction;
      (void)smac_iso_prebake_idle_unit(&a->session.world, &a->session.assets, &pcam,
                                       pviewer, a->session.vw, a->session.vh);
    }
  }
  if (a->has_session && a->session.ui.screenshot_requested) {
    char path[1024];
    uint8_t shader = a->session.ui.gpu_shader_active;
    uint8_t zoom = a->session.ui.gpu_zoom_preview;
    a->session.ui.screenshot_requested = 0;
    a->session.ui.gpu_shader_active = 0;
    a->session.ui.gpu_zoom_preview = 0;
    int rendered = smac_session_render(&a->session) == 0;
    a->session.ui.gpu_shader_active = shader;
    a->session.ui.gpu_zoom_preview = zoom;
    a->uploaded = 0;
    a->has_prev_fb = 0;
    a->prev_cam_valid = 0;
    a->dirty = 1;
    if (snprintf(path, sizeof(path), "smac-shot-%u-%u.ppm",
                 (unsigned)a->session.world.turn,
                 (unsigned)a->session.ui.anim_tick) < (int)sizeof(path)) {
      if (rendered && smac_session_write_ppm(&a->session, path) == 0)
        snprintf(a->session.ui.status_msg, sizeof a->session.ui.status_msg, "Screenshot saved");
      else
        snprintf(a->session.ui.status_msg, sizeof a->session.ui.status_msg, "Screenshot failed");
    }
  }
}

static void record_uploaded_camera(struct app *a, const smac_ui_state *ui)
{
  a->prev_cam_cx = ui->cam.center_x;
  a->prev_cam_cy = ui->cam.center_y;
  a->prev_cam_px = ui->cam.pan_px_x;
  a->prev_cam_py = ui->cam.pan_px_y;
  a->prev_cam_tw = ui->cam.tile_w;
  a->prev_cam_valid = 1u;
}

static void on_render(void *user, double alpha)
{
  struct app *a = user;

  apply_pending_resize(a);
  if (a->has_session) {
    smac_session *s = &a->session;
    unsigned vw = s->vw, vh = s->vh;
    const uint8_t *raw = smac_movie_frame_rgba32(&s->movie);
    if (s->movie.active && raw && (s->ui.gpu_shader_active || s->ui.prefs.shader_mode == 0u)) {
      a->zoom_was_active = 0;
      int32_t dx, dy;
      uint32_t dw, dh, bar_h;
      if (!a->dirty && a->uploaded) {
        if (smac_renderer_present_cached(a->ren) != 0)
          smac_log(SMAC_LOG_WARN, "render", "frame dropped (cached present)");
        return;
      }
      if (smac_movie_layout(&s->movie, vw, vh, &dx, &dy, &dw, &dh, &bar_h) == 0) {
        if (bar_h && (!a->movie_bar_fb || a->movie_bar_w != vw || a->movie_bar_h != bar_h)) {
          uint32_t *p = realloc(a->movie_bar_fb, (size_t)vw * bar_h * sizeof(*p));
          if (p) {
            a->movie_bar_fb = p;
            a->movie_bar_w = vw;
            a->movie_bar_h = bar_h;
            a->movie_bar_valid = 0;
          } else {
            a->movie_bar_valid = 0;
          }
        }
        if (!bar_h || (a->movie_bar_fb && a->movie_bar_w == vw && a->movie_bar_h == bar_h)) {
          if (bar_h && (!a->movie_bar_valid || a->movie_bar_paused != s->movie.paused)) {
            smac_movie_render_bar(&s->movie, a->movie_bar_fb, vw, bar_h, &s->assets);
            a->movie_bar_paused = s->movie.paused;
            a->movie_bar_valid = 1;
          }
          if (smac_renderer_draw_video_rgba32(a->ren, raw, s->movie.width,
                                       s->movie.height, dx, dy, dw, dh,
                                       bar_h ? a->movie_bar_fb : NULL, bar_h, 1) == 0 &&
              smac_renderer_present(a->ren) == 0) {
            a->dirty = 0;
            a->uploaded = 1;
            a->has_prev_fb = 0;
            a->prev_cam_valid = 0;
            return;
          }
          smac_log(SMAC_LOG_WARN, "render", "frame dropped (video draw/present)");
        }
      }
    }
    const smac_ui_state *ui = &a->session.ui;
    float a_clamped = (float)fmax(0.0, fmin(1.0, alpha));
    int split_map = ui->prefs.split_screen && ui->screen == SMAC_UI_SCREEN_MAP &&
                    vw >= 640u && ui->viewer_faction != 0 && ui->viewer_faction < SMAC_SIM_MAX_FACTIONS;
    int gpu_zoom_on = !split_map && !s->movie.active && smac_ui_gpu_zoom_params(ui, NULL, vw, vh, a_clamped,
                                                                  NULL, NULL, NULL, NULL, NULL, NULL);
    int interp_active = ui->cam_smooth_enabled && ui->screen == SMAC_UI_SCREEN_MAP &&
                        !a->session.movie.active &&
                        ((ui->fx_active && ui->fx_ticks_left > 0) ||
                         ui->anim_unit_id != 0 || ui->cam_glide_x != 0.0f ||
                         ui->cam_glide_y != 0.0f || ui->cam_glide_prev_x != 0.0f ||
                         ui->cam_glide_prev_y != 0.0f ||
                         ui->cam_vel_x != 0.0f || ui->cam_vel_y != 0.0f ||
                         ui->cam_pan_step_x != 0 || ui->cam_pan_step_y != 0 ||
                         (!gpu_zoom_on && (ui->cam_zoom_tw > 0.0f ||
                                                    ui->cam_zoom_prev_tw > 0.0f)));
    if ((a->dirty || interp_active) && smac_session_render_interp(&a->session, alpha) == 0) {
      a->dirty = 0;
      a->uploaded = 0;
    }
    if (gpu_zoom_on) {
      smac_ui_layout lay;
      smac_ui_compute_layout_for_ui(ui, vw, vh, &lay);
      unsigned map_h;
      float zscale;
      if (smac_ui_gpu_zoom_params(ui, &lay, vw, vh, a_clamped, &map_h, &zscale,
                                  NULL, NULL, NULL, NULL)) {
        s->ui.render_alpha = a_clamped;
        int upload = !a->uploaded || !a->zoom_was_active;
        if (smac_renderer_draw_rgba_zoom(a->ren, upload ? s->fb : NULL, vw, vh, map_h,
                                         zscale, ui->cam_zoom_anchor_x, ui->cam_zoom_anchor_y) == 0 &&
            smac_renderer_present(a->ren) == 0) {
          if (upload) {
            if (!a->prev_fb || a->prev_vw != vw || a->prev_vh != vh) {
              uint32_t *p = realloc(a->prev_fb, (size_t)vw * vh * sizeof(*p));
              a->has_prev_fb = 0;
              a->prev_cam_valid = 0;
              if (p) { a->prev_fb = p; a->prev_vw = vw; a->prev_vh = vh; }
            }
            if (a->prev_fb && a->prev_vw == vw && a->prev_vh == vh) {
              memcpy(a->prev_fb, s->fb, (size_t)vw * vh * sizeof(*s->fb));
              a->has_prev_fb = 1;
              record_uploaded_camera(a, ui);
            }
          }
          a->uploaded = 1;
          a->zoom_was_active = 1;
        } else {
          a->uploaded = 0;
          smac_log(SMAC_LOG_WARN, "render", "frame dropped (zoom draw/present)");
        }
        return;
      }
    }
    if (a->zoom_was_active) {
      a->uploaded = 0;
      a->has_prev_fb = 0;
      a->prev_cam_valid = 0;
      a->zoom_was_active = 0;
    }
    if (!a->uploaded) {
      const uint32_t *fb = s->fb;
      if (!a->prev_fb || a->prev_vw != vw || a->prev_vh != vh) {
        uint32_t *p = realloc(a->prev_fb, (size_t)vw * vh * sizeof(*p));
        a->has_prev_fb = 0;
        a->prev_cam_valid = 0;
        if (p) {
          a->prev_fb = p;
          a->prev_vw = vw;
          a->prev_vh = vh;
        }
      }
      int cam_moved = !a->prev_cam_valid ||
                      ui->cam.center_x != a->prev_cam_cx ||
                      ui->cam.center_y != a->prev_cam_cy ||
                      ui->cam.pan_px_x != a->prev_cam_px ||
                      ui->cam.pan_px_y != a->prev_cam_py ||
                      ui->cam.tile_w != a->prev_cam_tw;
      if (a->prev_fb && a->has_prev_fb && a->prev_vw == vw && a->prev_vh == vh &&
          !interp_active && !cam_moved) {
        struct smac_rect bands[4];
        unsigned band_count = 0, last_y = 0;
        for (unsigned y = 0; y < vh; y++) {
          size_t row = (size_t)y * vw;
          if (memcmp(fb + row, a->prev_fb + row, (size_t)vw * sizeof(*fb)) == 0)
            continue;
          unsigned left = 0, right = vw - 1u;
          while (left < vw && fb[row + left] == a->prev_fb[row + left]) left++;
          while (right > left && fb[row + right] == a->prev_fb[row + right]) right--;
          if (band_count == 0 || (y - last_y - 1u >= 16u && band_count < 4u)) {
            bands[band_count++] = (struct smac_rect){left, y, right - left + 1u, 1u};
          } else {
            struct smac_rect *r = &bands[band_count - 1u];
            unsigned max_x = r->x + r->w - 1u;
            if (left < r->x) r->x = left;
            if (right > max_x) max_x = right;
            r->w = max_x - r->x + 1u;
            r->h = y - r->y + 1u;
          }
          last_y = y;
        }
        if (band_count == 0) {
          if (smac_renderer_present_cached(a->ren) == 0) a->uploaded = 1;
          else smac_log(SMAC_LOG_WARN, "render", "frame dropped (cached present)");
          return;
        }
        uint64_t area = 0;
        for (unsigned i = 0; i < band_count; i++)
          area += (uint64_t)bands[i].w * bands[i].h;
        if (area * 4u <= (uint64_t)vw * vh * 3u &&
            smac_renderer_draw_rgba_rects(a->ren, fb, vw, vh, bands, band_count) == 0 &&
            smac_renderer_present(a->ren) == 0) {
          for (unsigned i = 0; i < band_count; i++)
            for (unsigned y = bands[i].y; y < bands[i].y + bands[i].h; y++)
              memcpy(a->prev_fb + (size_t)y * vw + bands[i].x,
                     fb + (size_t)y * vw + bands[i].x, (size_t)bands[i].w * sizeof(*fb));
          a->uploaded = 1;
          record_uploaded_camera(a, ui);
          return;
        }
      }
      if (smac_renderer_draw_rgba(a->ren, fb, vw, vh) == 0 &&
          smac_renderer_present(a->ren) == 0) {
        if (a->prev_fb && a->prev_vw == vw && a->prev_vh == vh) {
          memcpy(a->prev_fb, fb, (size_t)vw * vh * sizeof(*fb));
          a->has_prev_fb = 1;
          record_uploaded_camera(a, ui);
        }
        a->uploaded = 1;
      } else
        smac_log(SMAC_LOG_WARN, "render", "frame dropped (draw/present)");
    } else if (smac_renderer_present_cached(a->ren) != 0) {
      smac_log(SMAC_LOG_WARN, "render", "frame dropped (cached present)");
    }
  } else if (smac_renderer_draw(a->ren, &a->scene) != 0 ||
             smac_renderer_present(a->ren) != 0)
    smac_log(SMAC_LOG_WARN, "render", "frame dropped (draw/present)");
}

static void print_banner(void)
{
  printf("smacport %s\n", smac_version());
  printf("modules:");
  for (size_t i = 0; i < smac_component_count(); i++)
    printf(" %s", smac_components()[i]);
  printf("\n");
}

static void usage(FILE *out)
{
  fprintf(out,
          "usage: smacport [options]\n"
          "  -v, --version      print version and exit\n"
          "  -h, --help         this help\n"
  "  --host [PORT]      host LAN multiplayer server (default port: 7744)\n"
  "  --join HOST[:PORT] join LAN multiplayer host\n"
  "  --matchmaker [PORT] run standalone lobby matchmaker server (default port: 7746)\n"
  "  --lobby HOST[:PORT] query lobby room list (or register room with --host)\n"
  "  --player-name NAME multiplayer commander name\n"
  "  --pbem-export FILE export current turn to .smacpbem file\n"
  "  --pbem-import FILE import .smacpbem turn file\n"
  "  --pbem-pass PASS   optional passphrase for PBEM export/import\n"
          "  --ticks N          run N fixed ticks, then exit (0 = until window quit)\n"
          "  --replay N         run N headless replay passes; same scripted inputs\n"
          "                     must yield the identical digest, then exit\n"
          "  --render PATH      auto|gles2|soft present path (default: auto)\n"
          "  --graphics MODE    classic|enhanced|ultra (default: ultra)\n"
          "  --hd-pack DIR      optional external HD PNG/TGA/BMP override directory\n"
          "  --bench-frames N   render N frames headless and print FPS timing, then exit\n"
          "  --settings PATH    settings INI (default: ./smacport.ini if present)\n"
          "  --log-level L      trace|debug|info|warn|error (default: info; env SMAC_LOG)\n"
          "  --headless         force the SDL dummy video driver (no display needed)\n"
          "  --data-dir DIR     load real game data from read-only DIR\n"
          "  --overlay DIR      overlay directory overriding base data files\n"
          "  --ruleset R        smac|smax (default: smac)\n"
          "  --screen NAME      map|title|setup|base|workshop|socio|diplo|council|datalinks|reports|ending|mods|multiplayer\n"
          "  --map RELPATH      relative map path inside data-dir\n"
          "  --scenario PATH    scenario/save path (relative to data-dir or absolute)\n"
          "  --generate         generate a world (requires --data-dir, excludes --map and --scenario)\n"
          "  --reveal           reveal the full map\n"
          "  --split-screen     show two side-by-side map views\n"
          "  --world-size N     generated world size (0..4, default: 2)\n"
          "  --ocean N          generated ocean level (0..2, default: 1)\n"
          "  --erosion N        generated erosion level (0..2, default: 1)\n"
          "  --clouds N         generated cloud cover (0..2, default: 1)\n"
          "  --native-life N    generated native life level (0..2, default: 1)\n"
          "  --difficulty N     generated game difficulty (0..5, default: 2)\n"
          "  --no-landmarks     disable landmarks with --generate\n"
          "  --random-events    enable random events with --generate\n"
          "  --save-path PATH   checkpoint save file (default: ./smacport-save.smac)\n"
          "  --humans MASK      hex/dec human faction bitmask (bits 1..7, default: 0x02)\n"
          "  --smart-ai         enable opt-in PlusAI enhancements (default: 0)\n"
          "  --bugfix-rules     enable opt-in Scient community bugfix rules (default: 0)\n"
          "  --seed N           64-bit RNG seed (hex or dec, default: 0x534d4143)\n"
          "  --screenshot PATH  write final frame as binary P6 PPM (requires --data-dir)\n");
}

static int parse_u32(const char *s, uint32_t *out)
{
  char *end;
  unsigned long long v;

  if (*s == '\0')
    return 0;
  if (*s == '-') /* strtoull would silently negate unsigned input */
    return 0;
  errno = 0;
  v = strtoull(s, &end, 10);
  if (errno != 0 || *end != '\0' || v > 0xFFFFFFFFULL)
    return 0;
  *out = (uint32_t)v;
  return 1;
}

static int parse_u64(const char *s, uint64_t *out)
{
  char *end;
  unsigned long long v;

  while (isspace((unsigned char)*s))
    s++;
  if (*s == '\0' || *s == '-')
    return 0;
  errno = 0;
  v = strtoull(s, &end, 0);
  if (errno != 0 || end == s || *end != '\0' || v > UINT64_MAX)
    return 0;
  *out = (uint64_t)v;
  return 1;
}

/* ---- L0-5 determinism gate (MASTER-PLAN §5, family swat3-port D-009) -----
 * One pass = the fixed synthetic script below through the REAL input layer
 * (SDL events -> seat-authority gate -> command queue), a hotseat handover
 * bracket (player 2 adopts the mouse seat at turn 32, back to neutral at
 * 48) and seeded combat rolls, hashed per turn over canonical field bytes.
 * N independent passes must produce the identical FNV-1a/64 digest. Fingers
 * never stay down across a turn, so the wall-clock driven long-press path
 * can never fire — the digest is a pure function of seed + ordered inputs. */
#define REPLAY_TURNS 96u
#define REPLAY_SEED 0x534d4143ull /* "SMAC" */

static void rp_mouse(struct smac_input *in, int32_t x, int32_t y)
{
  SDL_Event e;

  SDL_zero(e);
  e.type = SDL_MOUSEMOTION;
  e.motion.x = x; /* the adapter tracks absolute positions, not xrel/yrel */
  e.motion.y = y;
  smac_input_handle_sdl(in, &e);
}

static void rp_key(struct smac_input *in, SDL_Scancode sc)
{
  SDL_Event e;

  SDL_zero(e);
  e.type = SDL_KEYDOWN;
  e.key.keysym.scancode = sc;
  smac_input_handle_sdl(in, &e);
  e.type = SDL_KEYUP;
  smac_input_handle_sdl(in, &e);
}

static void rp_touch(struct smac_input *in, float nx, float ny, uint32_t t0)
{
  SDL_Event e;

  SDL_zero(e);
  e.type = SDL_FINGERDOWN;
  e.tfinger.fingerId = 0;
  e.tfinger.x = nx;
  e.tfinger.y = ny;
  e.tfinger.timestamp = t0;
  smac_input_handle_sdl(in, &e);
  e.type = SDL_FINGERUP;
  e.tfinger.timestamp = t0 + 80; /* quick tap: SELECT, not long-press */
  smac_input_handle_sdl(in, &e);
}

static uint64_t replay_pass(void)
{
  struct smac_input *in = smac_input_create(800, 600);
  struct smac_replay rp;
  smac_rng combat;
  smac_input_event evs[SMAC_INPUT_QUEUE_CAP];
  uint64_t digest = 0;

  if (in == NULL)
    return 0;
  smac_rng_seed(&combat, REPLAY_SEED);
  smac_replay_init(&rp);
  for (uint32_t t = 0; t < REPLAY_TURNS; t++) {
    smac_input_event ev;
    uint32_t n = 0;

    rp_mouse(in, 320 + (int32_t)(t * 7 % 23) - 11,
             240 + (int32_t)(t * 13 % 19) - 9);
    if (t % 4 == 0)
      rp_key(in, (t % 8 == 0) ? SDL_SCANCODE_M : SDL_SCANCODE_RIGHT);
    if (t % 16 == 8)
      rp_touch(in, 0.2f + 0.01f * (float)(t % 16),
               0.6f - 0.01f * (float)(t % 16), t * 100 + 10);

    /* hotseat handover bracket (AGENTS.md rule 3): only player 2's mouse
     * seat passes between turns 32..47 — the touch seat's commands are
     * dropped by the authority gate, and that filtering is replay state */
    if (t == 32) {
      smac_seats *seats = smac_input_seats(in);
      int mouse = smac_seats_find(seats, SMAC_SEAT_MOUSE_INSTANCE);

      smac_seats_adopt(seats, mouse, 2);
      smac_seats_set_active(seats, 2);
    }
    if (t == 48)
      smac_seats_set_active(smac_input_seats(in), 0);

    smac_input_poll(in);
    while (smac_input_next(in, &ev) && n < SMAC_INPUT_QUEUE_CAP)
      evs[n++] = ev;

    smac_replay_mix_turn(&rp, t, smac_input_seats(in)->active_player,
                         smac_input_seats(in)->epoch, n);
    for (uint32_t i = 0; i < n; i++)
      smac_replay_mix_event(&rp, (uint32_t)evs[i].cmd, evs[i].device,
                            evs[i].player, evs[i].x, evs[i].y, evs[i].dx,
                            evs[i].dy, evs[i].zoom);
    if (t % 8 == 7) { /* scripted skirmish: two rand-0..10 combat rolls */
      smac_replay_mix_u32(&rp, 'a', smac_rng_below(&combat, 11));
      smac_replay_mix_u32(&rp, 'e', smac_rng_below(&combat, 11));
    }
    smac_replay_mix_rng(&rp, &combat);
  }
  digest = smac_replay_digest(&rp);
  smac_input_destroy(in);
  return digest;
}

static int run_replay_gate(uint32_t passes)
{
  uint64_t ref = replay_pass();

  if (ref == 0) {
    smac_log(SMAC_LOG_ERROR, "replay", "input layer init failed");
    return 1;
  }
  for (uint32_t p = 1; p < passes; p++) {
    uint64_t d = replay_pass();

    if (d != ref) {
      printf("replay=%u digest=%016" PRIx64 " MISMATCH at pass %u\n",
             passes, ref, p + 1);
      smac_log(SMAC_LOG_ERROR, "replay",
               "pass %u diverged — determinism broken", p + 1);
      return 1;
    }
  }
  printf("replay=%u digest=%016" PRIx64 " ok\n", passes, ref);
  smac_log(SMAC_LOG_INFO, "replay",
           "%u passes, identical digest %016" PRIx64, passes, ref);
  return 0;
}

int main(int argc, char **argv)
{
  uint32_t ticks = 0;
  int have_graphics = 0;
  uint8_t graphics_mode = 2;
  const char *hd_pack_dir = NULL;
  uint32_t bench_frames = 0;
  uint32_t replay_passes = 0;
  uint64_t seed = 0x534d4143ULL;
  int have_seed = 0;
  int smart_ai = 0;
  int bugfix_rules = 0;
  int split_screen = 0;
  int mp_host_mode = 0;
  int mp_join_mode = 0;
  uint16_t mp_port = 0;
  char mp_host_addr[64] = {0};
  int matchmaker_mode = 0;
  uint16_t matchmaker_port = SMAC_MATCHMAKER_DEFAULT_PORT;
  char lobby_host[256] = {0};
  uint16_t lobby_port = SMAC_MATCHMAKER_DEFAULT_PORT;
  const char *pbem_export_path = NULL;
  const char *pbem_import_path = NULL;
  const char *pbem_pass = NULL;
  const char *mp_player_name = "";
  const char *settings_path = "smacport.ini";
  const char *save_path = "smacport-save.smac";
  smac_session_cfg scfg = {
    .start_screen = SMAC_UI_SCREEN_MAP,
    .gen_opts = {
      .world_size_idx = 2,
      .ocean_level = 1,
      .erosion_level = 1,
      .cloud_cover = 1,
      .native_life = 1,
      .difficulty = 2,
      .game_rules = SMAC_RULE_DEFAULT_VICTORY,
    },
  };
  int has_gen_opt = 0;
  const struct {
    const char *name;
    uint32_t max;
    uint8_t *dest;
  } gen_options[] = {
    {"--world-size", 4, &scfg.gen_opts.world_size_idx},
    {"--ocean", 2, &scfg.gen_opts.ocean_level},
    {"--erosion", 2, &scfg.gen_opts.erosion_level},
    {"--clouds", 2, &scfg.gen_opts.cloud_cover},
    {"--native-life", 2, &scfg.gen_opts.native_life},
    {"--difficulty", 5, &scfg.gen_opts.difficulty},
  };
  const char *screenshot_path = NULL;
  const char *overlays[SMAC_VFS_MAX_OVERLAYS];
  size_t overlay_count = 0;
  smac_log_level lvl = SMAC_LOG_INFO;
  enum smac_render_path path = SMAC_RENDER_AUTO;
  int headless = 0;
  int have_log_level = 0;
  smac_settings s;
  smac_platform_cfg cfg;
  struct app a;
  uint32_t ran = 0;
  int rc = 0;

  memset(&a, 0, sizeof a); /* callbacks read input_events before first tick */

  for (int i = 1; i < argc; i++) {
    if (strcmp(argv[i], "--version") == 0 || strcmp(argv[i], "-v") == 0) {
      printf("%s\n", smac_version());
      return 0;
    }
    if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
      usage(stdout);
      return 0;
    }
    if (strcmp(argv[i], "--matchmaker") == 0) {
      matchmaker_mode = 1;
      matchmaker_port = SMAC_MATCHMAKER_DEFAULT_PORT;
      if (i + 1 < argc && isdigit((unsigned char)argv[i + 1][0])) {
        uint32_t p;
        if (!parse_u32(argv[++i], &p) || p < 1 || p > 65535) {
          fprintf(stderr, "smacport: invalid matchmaker port: %s\n", argv[i]);
          return 2;
        }
        matchmaker_port = (uint16_t)p;
      }
      continue;
    }
    if (strcmp(argv[i], "--lobby") == 0) {
      if (++i >= argc || argv[i][0] == '-') {
        fprintf(stderr, "smacport: --lobby needs host[:port]\n");
        return 2;
      }
      const char *addr = argv[i];
      size_t host_len = strcspn(addr, ":");
      if (host_len == 0 || host_len >= sizeof lobby_host) {
        fprintf(stderr, "smacport: invalid lobby host: %s\n", addr);
        return 2;
      }
      lobby_port = SMAC_MATCHMAKER_DEFAULT_PORT;
      if (addr[host_len] == ':') {
        const char *port = addr + host_len + 1;
        uint32_t p;
        if (!isdigit((unsigned char)*port) || !parse_u32(port, &p) || p < 1 || p > 65535) {
          fprintf(stderr, "smacport: invalid lobby port: %s\n", port);
          return 2;
        }
        lobby_port = (uint16_t)p;
      }
      memcpy(lobby_host, addr, host_len);
      lobby_host[host_len] = '\0';
      continue;
    }
    if (strcmp(argv[i], "--host") == 0) {
      uint64_t p;
      if (i + 1 < argc && argv[i+1][0] != '-' && argv[i+1][0] >= '0' && argv[i+1][0] <= '9') {
        if (!parse_u64(argv[++i], &p) || p < 1 || p > 65535) {
          fprintf(stderr, "smacport: invalid host port: %s\n", argv[i]);
          return 2;
        }
        mp_port = (uint16_t)p;
      } else {
        mp_port = SMAC_NET_DEFAULT_PORT;
      }
      mp_host_mode = 1;
      scfg.has_start_screen = 1;
      scfg.start_screen = SMAC_UI_SCREEN_MULTIPLAYER;
      continue;
    }
    if (strcmp(argv[i], "--join") == 0) {
      if (++i >= argc) {
          fprintf(stderr, "smacport: --join needs host[:port]\n");
          return 2;
      }
      const char *addr = argv[i];
      const char *colon = strchr(addr, ':');
      if (colon) {
          snprintf(mp_host_addr, sizeof mp_host_addr, "%.*s", (int)(colon - addr), addr);
          uint64_t p;
          if (!parse_u64(colon + 1, &p) || p < 1 || p > 65535) {
              fprintf(stderr, "smacport: invalid join port: %s\n", colon + 1);
              return 2;
          }
          mp_port = (uint16_t)p;
      } else {
          snprintf(mp_host_addr, sizeof mp_host_addr, "%s", addr);
          mp_port = SMAC_NET_DEFAULT_PORT;
      }
      mp_join_mode = 1;
      scfg.has_start_screen = 1;
      scfg.start_screen = SMAC_UI_SCREEN_MULTIPLAYER;
      continue;
    }
    if (strcmp(argv[i], "--player-name") == 0) {
        if (++i >= argc) {
            fprintf(stderr, "smacport: --player-name needs a value\n");
            return 2;
        }
        mp_player_name = argv[i];
        continue;
    }
    if (strcmp(argv[i], "--pbem-export") == 0) {
        if (++i >= argc) {
            fprintf(stderr, "smacport: --pbem-export needs a path\n");
            return 2;
        }
        pbem_export_path = argv[i];
        continue;
    }
    if (strcmp(argv[i], "--pbem-import") == 0) {
        if (++i >= argc) {
            fprintf(stderr, "smacport: --pbem-import needs a path\n");
            return 2;
        }
        pbem_import_path = argv[i];
        continue;
    }
    if (strcmp(argv[i], "--pbem-pass") == 0) {
        if (++i >= argc) {
            fprintf(stderr, "smacport: --pbem-pass needs a password\n");
            return 2;
        }
        pbem_pass = argv[i];
        continue;
    }
    if (strcmp(argv[i], "--headless") == 0) {
      headless = 1;
      continue;
    }
    if (strcmp(argv[i], "--generate") == 0) {
      scfg.use_worldgen = 1;
      continue;
    }
    if (strcmp(argv[i], "--reveal") == 0) {
      scfg.reveal_map = 1;
      continue;
    }
    if (strcmp(argv[i], "--split-screen") == 0) {
      split_screen = 1;
      continue;
    }
    if (strcmp(argv[i], "--no-landmarks") == 0) {
      scfg.gen_opts.no_landmarks = 1;
      has_gen_opt = 1;
      continue;
    }
    if (strcmp(argv[i], "--random-events") == 0) {
      scfg.gen_opts.game_rules |= SMAC_RULE_RANDOM_EVENTS;
      has_gen_opt = 1;
      continue;
    }
    if (strcmp(argv[i], "--smart-ai") == 0) {
      smart_ai = 1;
      continue;
    }
    if (strcmp(argv[i], "--bugfix-rules") == 0) {
      bugfix_rules = 1;
      continue;
    }
    if (i + 1 >= argc) {
      fprintf(stderr, "smacport: %s needs a value\n", argv[i]);
      usage(stderr);
      return 2;
    }
    if (strcmp(argv[i], "--graphics") == 0) {
      if (i + 1 >= argc || !argv[i + 1]) {
        fprintf(stderr, "smacport: %s needs a value\n", argv[i]);
        return 2;
      }
      const char *mode = argv[++i];
      if (strcmp(mode, graphics_mode_names[0]) == 0)
        graphics_mode = 0u;
      else if (strcmp(mode, graphics_mode_names[1]) == 0)
        graphics_mode = 1u;
      else if (strcmp(mode, graphics_mode_names[2]) == 0)
        graphics_mode = 2u;
      else {
        fprintf(stderr, "smacport: invalid graphics mode: %s\n", mode);
        return 2;
      }
      have_graphics = 1;
      continue;
    }
    if (strcmp(argv[i], "--hd-pack") == 0) {
      if (i + 1 >= argc || !argv[i + 1]) {
        fprintf(stderr, "smacport: %s needs a value\n", argv[i]);
        return 2;
      }
      hd_pack_dir = argv[++i];
      if (!hd_pack_dir[0] || strncmp(hd_pack_dir, "--", 2) == 0) {
        fprintf(stderr, "smacport: --hd-pack needs a directory\n");
        return 2;
      }
      continue;
    }
    if (strcmp(argv[i], "--bench-frames") == 0) {
      if (i + 1 >= argc || !argv[i + 1]) {
        fprintf(stderr, "smacport: %s needs a value\n", argv[i]);
        return 2;
      }
      if (!parse_u32(argv[++i], &bench_frames) || bench_frames == 0) {
        fprintf(stderr, "smacport: invalid benchmark frame count: %s\n", argv[i]);
        return 2;
      }
      headless = 1;
      continue;
    }
    if (strcmp(argv[i], "--ticks") == 0) {
      if (!parse_u32(argv[++i], &ticks)) {
        fprintf(stderr, "smacport: invalid tick count: %s\n", argv[i]);
        return 2;
      }
      continue;
    }
    if (strcmp(argv[i], "--replay") == 0) {
      if (!parse_u32(argv[++i], &replay_passes) || replay_passes == 0) {
        fprintf(stderr, "smacport: invalid replay pass count: %s\n", argv[i]);
        return 2;
      }
      continue;
    }
    if (strcmp(argv[i], "--render") == 0) {
      /* value-fetch guarded by the shared i+1 check above; NULL-safe
       * anyway so a future reorder can never strcmp(NULL) */
      const char *v = argv[++i];
      if (v != NULL && strcmp(v, "auto") == 0)
        path = SMAC_RENDER_AUTO;
      else if (v != NULL && strcmp(v, "gles2") == 0)
        path = SMAC_RENDER_GLES2;
      else if (v != NULL && strcmp(v, "soft") == 0)
        path = SMAC_RENDER_SOFT;
      else {
        fprintf(stderr, "smacport: invalid --render value: %s\n",
                v != NULL ? v : "(missing)");
        return 2;
      }
      continue;
    }
    if (strcmp(argv[i], "--settings") == 0) {
      settings_path = argv[++i];
      continue;
    }
    if (strcmp(argv[i], "--log-level") == 0) {
      const char *v = argv[++i];
      if (strcmp(v, "trace") != 0 && strcmp(v, "debug") != 0 &&
          strcmp(v, "info") != 0 && strcmp(v, "warn") != 0 &&
          strcmp(v, "warning") != 0 && strcmp(v, "error") != 0) {
        fprintf(stderr, "smacport: invalid log level: %s\n", v);
        return 2;
      }
      lvl = smac_log_level_from_str(v, SMAC_LOG_INFO);
      have_log_level = 1;
      continue;
    }
    if (strcmp(argv[i], "--data-dir") == 0) {
      scfg.data_dir = argv[++i];
      continue;
    }
    if (strcmp(argv[i], "--overlay") == 0) {
      if (overlay_count >= SMAC_VFS_MAX_OVERLAYS) {
        fprintf(stderr, "smacport: too many overlays (max %d)\n", SMAC_VFS_MAX_OVERLAYS);
        return 2;
      }
      overlays[overlay_count++] = argv[++i];
      continue;
    }
    if (strcmp(argv[i], "--ruleset") == 0) {
      const char *v = argv[++i];

      if (strcmp(v, "smac") != 0 && strcmp(v, "smax") != 0) {
        fprintf(stderr, "smacport: invalid ruleset: %s\n", v);
        return 2;
      }
      scfg.use_expansion = strcmp(v, "smax") == 0;
      continue;
    }
    if (strcmp(argv[i], "--screen") == 0) {
      static const struct {
        const char *name;
        smac_ui_screen screen;
      } screens[] = {
        {"map", SMAC_UI_SCREEN_MAP}, {"title", SMAC_UI_SCREEN_TITLE},
        {"setup", SMAC_UI_SCREEN_SETUP}, {"base", SMAC_UI_SCREEN_BASE},
        {"workshop", SMAC_UI_SCREEN_WORKSHOP}, {"socio", SMAC_UI_SCREEN_SOCIO},
        {"diplo", SMAC_UI_SCREEN_DIPLO}, {"council", SMAC_UI_SCREEN_COUNCIL},
        {"datalinks", SMAC_UI_SCREEN_DATALINKS}, {"reports", SMAC_UI_SCREEN_REPORTS},
        {"ending", SMAC_UI_SCREEN_ENDING}, {"mods", SMAC_UI_SCREEN_MODS},
        {"multiplayer", SMAC_UI_SCREEN_MULTIPLAYER},
      };
      const char *v = argv[++i];
      size_t n = 0;
      for (; n < sizeof screens / sizeof screens[0]; ++n) {
        if (v == NULL || strcmp(v, screens[n].name) != 0) continue;
        scfg.has_start_screen = 1;
        scfg.start_screen = (uint8_t)screens[n].screen;
        break;
      }
      if (n == sizeof screens / sizeof screens[0]) {
        fprintf(stderr, "smacport: invalid screen: %s\n", v != NULL ? v : "(missing)");
        return 2;
      }
      continue;
    }
    if (strcmp(argv[i], "--map") == 0) {
      scfg.map_rel = argv[++i];
      continue;
    }
    if (strcmp(argv[i], "--scenario") == 0) {
      scfg.scenario_rel = argv[++i];
      continue;
    }
    if (strcmp(argv[i], "--save-path") == 0) {
      save_path = argv[++i];
      continue;
    }
    if (strcmp(argv[i], "--humans") == 0) {
      uint64_t mask;

      if (!parse_u64(argv[++i], &mask) || mask > UINT8_MAX ||
          (mask & 0xfe) == 0 || (mask & 1) != 0) {
        fprintf(stderr, "smacport: invalid human faction mask: %s\n", argv[i]);
        return 2;
      }
      scfg.human_mask = (uint8_t)mask;
      continue;
    }
    if (strcmp(argv[i], "--seed") == 0) {
      if (!parse_u64(argv[++i], &seed)) {
        fprintf(stderr, "smacport: invalid seed: %s\n", argv[i]);
        return 2;
      }
      have_seed = 1;
      continue;
    }
    if (strcmp(argv[i], "--screenshot") == 0) {
      screenshot_path = argv[++i];
      continue;
    }
    size_t opt;
    for (opt = 0; opt < sizeof gen_options / sizeof gen_options[0]; opt++) {
      if (strcmp(argv[i], gen_options[opt].name) == 0)
        break;
    }
    if (opt < sizeof gen_options / sizeof gen_options[0]) {
      uint32_t v;

      if (!parse_u32(argv[++i], &v) || v > gen_options[opt].max) {
        fprintf(stderr, "smacport: invalid %s value: %s\n",
                gen_options[opt].name, argv[i]);
        return 2;
      }
      *gen_options[opt].dest = (uint8_t)v;
      has_gen_opt = 1;
      continue;
    }
    fprintf(stderr, "smacport: unknown option: %s\n", argv[i]);
    usage(stderr);
    return 2;
  }

  if (matchmaker_mode && (mp_host_mode || mp_join_mode || lobby_host[0])) {
    fprintf(stderr, "smacport: --matchmaker cannot be combined with --host, --join or --lobby\n");
    return 2;
  }
  if (mp_host_mode && mp_join_mode) {
    fprintf(stderr, "smacport: --host and --join are mutually exclusive\n");
    return 2;
  }
  if ((pbem_export_path || pbem_import_path) && scfg.data_dir == NULL) {
    fprintf(stderr, "smacport: --pbem-import/export requires --data-dir\n");
    return 2;
  }
  if (headless && ticks == 0 && (pbem_export_path || pbem_import_path))
    ticks = 1;

  if (has_gen_opt && !scfg.use_worldgen) {
    fprintf(stderr, "smacport: world generation options require --generate\n");
    return 2;
  }
  if (scfg.use_worldgen && (scfg.map_rel || scfg.scenario_rel)) {
    fprintf(stderr, "smacport: --generate cannot be combined with --map or --scenario\n");
    return 2;
  }
  if (scfg.use_worldgen && !scfg.data_dir) {
    fprintf(stderr, "smacport: --generate requires --data-dir\n");
    return 2;
  }
  if (screenshot_path != NULL && scfg.data_dir == NULL) {
    fprintf(stderr, "smacport: --screenshot requires --data-dir\n");
    return 2;
  }
  if (bench_frames > 0 && scfg.data_dir == NULL) {
    fprintf(stderr, "smacport: --bench-frames requires --data-dir\n");
    return 2;
  }
  if (overlay_count > 0 && scfg.data_dir == NULL) {
    fprintf(stderr, "smacport: --overlay requires --data-dir\n");
    return 2;
  }

  if (have_log_level)
    smac_log_set_level(lvl);
  else {
    const char *e = getenv("SMAC_LOG");
    if (e != NULL)
      smac_log_set_level(smac_log_level_from_str(e, SMAC_LOG_INFO));
  }
  if (headless) {
#ifdef _WIN32
    (void)_putenv("SDL_VIDEODRIVER=dummy");
#else
    setenv("SDL_VIDEODRIVER", "dummy", 1);
#endif
  }

  if (smac_settings_load(&s, settings_path) != 0)
    return 1;

  if (bench_frames == 0)
    print_banner();

  if (matchmaker_mode) {
    smac_matchmaker mm;
    if (smac_matchmaker_start(&mm, matchmaker_port) != 0) {
      smac_log(SMAC_LOG_ERROR, "matchmaker", "failed to listen on port %u",
               (unsigned)matchmaker_port);
      return 1;
    }
    printf("matchmaker listening on port %u\n", (unsigned)smac_matchmaker_port(&mm));
    fflush(stdout);
    signal(SIGINT, on_mm_sig);
    signal(SIGTERM, on_mm_sig);
    while (!g_mm_stop && smac_matchmaker_poll(&mm, 100) == 0) {}
    smac_matchmaker_stop(&mm);
    return 0;
  }

  if (lobby_host[0] && !mp_host_mode && !mp_join_mode && scfg.data_dir == NULL) {
    smac_mm_room rooms[SMAC_MATCHMAKER_MAX_ROOMS];
    size_t count;
    if (smac_matchmaker_list(lobby_host, lobby_port, rooms, SMAC_MATCHMAKER_MAX_ROOMS, &count) != 0) {
      smac_log(SMAC_LOG_ERROR, "matchmaker", "failed to list rooms at %s:%u",
               lobby_host, (unsigned)lobby_port);
      return 1;
    }
    printf("rooms=%zu\n", count);
    for (size_t i = 0; i < count; ++i) {
      const smac_mm_room *room = &rooms[i];
      printf("room id=%u host=%s port=%u players=%u/%u ruleset=%s name=%s\n",
             (unsigned)room->id, room->host, (unsigned)room->port,
             (unsigned)room->cur_players, (unsigned)room->max_players,
             room->ruleset, room->name);
    }
    return 0;
  }

  /* L0-5: the determinism gate is headless and present-free — it runs (and
   * exits) before any window/video bring-up. */
  if (replay_passes > 0)
    return run_replay_gate(replay_passes);

  if (smac_platform_open_window(&s) != 0) {
    smac_platform_shutdown(); /* guarded — releases anything half-booted */
    return 1;
  }

  a.ren = smac_renderer_create(path, smac_platform_window(),
                               (unsigned)s.window_w, (unsigned)s.window_h,
                               s.vsync);
  if (a.ren == NULL) {
    smac_log(SMAC_LOG_ERROR, "render", "backend init failed (%dx%d)",
             (int)s.window_w, (int)s.window_h);
    smac_platform_shutdown();
    return 1;
  }
  if (scfg.data_dir == NULL) {
    smac_scene_test_pattern(&a.scene, (unsigned)s.window_w,
                            (unsigned)s.window_h);
    smac_log(SMAC_LOG_INFO, "render", "backend %s @ %ux%u, test pattern",
             smac_renderer_name(a.ren), a.scene.w, a.scene.h);
  }

  a.input = smac_input_create((unsigned)s.window_w, (unsigned)s.window_h);
  if (a.input == NULL) {
    smac_log(SMAC_LOG_ERROR, "input", "input layer init failed");
    smac_renderer_destroy(a.ren);
    smac_platform_shutdown();
    return 1;
  }
  if (s.input_bindings[0] != '\0' &&
      smac_input_load_bindings(a.input, s.input_bindings) != 0)
    smac_log(SMAC_LOG_WARN, "input", "bindings file %s not loaded — defaults",
             s.input_bindings);

  if (scfg.data_dir != NULL) {
    scfg.has_seed = (uint8_t)have_seed;
    scfg.seed = seed;
    scfg.vw = (unsigned)s.window_w;
    scfg.vh = (unsigned)s.window_h;
    scfg.save_path = save_path;
    scfg.overlay_dirs = overlays;
    scfg.overlay_dir_count = overlay_count;
    if (smart_ai) s.smart_ai = 1;
    if (bugfix_rules) s.bugfix_rules = 1;
    scfg.smart_ai = s.smart_ai ? 1u : 0u;
    scfg.bugfix_rules = s.bugfix_rules ? 1u : 0u;
    scfg.hd_pack_dir = hd_pack_dir ? hd_pack_dir : (s.hd_pack[0] ? s.hd_pack : NULL);
    scfg.has_graphics_mode = 1;
    scfg.graphics_mode = have_graphics ? graphics_mode : (uint8_t)s.graphics_mode;
    if (smac_session_open(&a.session, &scfg, smac_input_seats(a.input)) != 0) {
      smac_log(SMAC_LOG_ERROR, "session", "failed to open session from %s",
               scfg.data_dir);
      rc = 1;
      goto cleanup;
    }
    a.has_session = 1;
    if (split_screen) a.session.ui.prefs.split_screen = 1;
    if (lobby_host[0] && mp_host_mode) {
      a.lobby_game_port = mp_port;
      snprintf(a.lobby_ruleset, sizeof a.lobby_ruleset, "%s",
               scfg.use_expansion ? "smax" : "smac");
      snprintf(a.lobby_room_name, sizeof a.lobby_room_name, "%s",
               mp_player_name[0] ? mp_player_name : "SMAC Host");
      if (smac_matchmaker_resolve_ipv4(lobby_host, a.lobby_ip) != 0) {
        smac_log(SMAC_LOG_WARN, "matchmaker", "failed to resolve lobby host %s", lobby_host);
      } else if (smac_matchmaker_register(a.lobby_ip, lobby_port, mp_port, 1, 7,
                                   a.lobby_ruleset, a.lobby_room_name,
                                   &a.lobby_room_id, a.lobby_token,
                                   sizeof a.lobby_token) == 0) {
        a.lobby_port = lobby_port;
        a.last_hb_players = 1u;
        a.next_lobby_hb_ms = SDL_GetTicks64() + 30000u;
        smac_log(SMAC_LOG_INFO, "matchmaker", "registered lobby room %u",
                 (unsigned)a.lobby_room_id);
      } else {
        smac_log(SMAC_LOG_WARN, "matchmaker", "failed to register room at %s:%u",
                 lobby_host, (unsigned)lobby_port);
      }
    }

    if (pbem_import_path) {
      uint8_t *buf = NULL;
      size_t len = 0;
      smac_pbem_header hdr;
      if (smac_pbem_load_file(pbem_import_path, &buf, &len) == 0 &&
          smac_pbem_import(buf, len, pbem_pass, &a.session.rules, &a.session.world, &hdr) == 0) {
        free(buf);
        a.session.ui.open_base_id = 0;
        a.session.ui.selected_unit_id = 0;
        smac_ui_scrub_drafts(&a.session.ui);
        a.session.ui.viewer_faction = a.session.world.active_faction;
        (void)smac_ui_select_next_unit(&a.session.ui, &a.session.world);
        if (a.session.ui.selected_unit_id == 0 &&
            a.session.world.axis_x > 0 && a.session.world.axis_y > 0) {
          smac_ui_center_on(&a.session.ui, &a.session.world,
                            (int32_t)(a.session.world.axis_x / 2),
                            (int32_t)(a.session.world.axis_y / 2));
        }
        smac_log(SMAC_LOG_INFO, "main", "pbem: imported turn %u", (unsigned)a.session.world.turn);
      } else {
        free(buf);
        rc = 1;
        goto cleanup;
      }
    }
    if (pbem_export_path) {
      uint8_t *buf = NULL;
      size_t len = 0;
      uint8_t next_fac = (uint8_t)((a.session.world.active_faction % 7u) + 1u);
      if (smac_pbem_export(&a.session.world, next_fac, mp_player_name[0] ? mp_player_name : NULL, pbem_pass, &buf, &len) == 0 &&
          smac_pbem_save_file(pbem_export_path, buf, len) == 0) {
        free(buf);
        smac_log(SMAC_LOG_INFO, "main", "pbem: exported turn %u", (unsigned)a.session.world.turn);
      } else {
        free(buf);
        rc = 1;
        goto cleanup;
      }
    }

    snprintf(a.session.ui.mp_player_name, sizeof a.session.ui.mp_player_name, "%.31s", mp_player_name);
    if (mp_join_mode) snprintf(a.session.ui.mp_host, sizeof a.session.ui.mp_host, "%.63s", mp_host_addr);
    if (mp_host_mode || mp_join_mode) a.session.ui.mp_port = mp_port;
    a.session.ui.mp_mode = (uint8_t)(mp_host_mode ? 1u : (mp_join_mode ? 2u : 0u));

    a.session.ui.prefs.shader_mode = (uint8_t)s.shader_mode;
    a.session.ui.prefs.ui_scale_pct = (uint8_t)s.ui_scale_pct;
    a.session.ui.prefs.smart_ai = a.session.world.smart_ai;
    a.session.ui.prefs.bugfix_rules = a.session.world.bugfix_rules;
    a.session.ui.pending_smart_ai = a.session.ui.prefs.smart_ai;
    a.session.ui.pending_bugfix_rules = a.session.ui.prefs.bugfix_rules;
    a.session.ui.cam.anim_enabled = (bench_frames > 0 || (!headless && ticks == 0)) ? 1u : 0u;
    if (bench_frames > 0 && a.has_session) {
      smac_iso_camera *cam = &a.session.ui.cam;
      const double start = smac_platform_now_s();
      for (uint32_t frame = 0; frame < bench_frames; ++frame) {
        cam->pan_px_x += 10;
        if (cam->pan_px_x >= cam->tile_w && cam->tile_w > 0) {
          cam->center_x = smac_world_wrap_x(&a.session.world,
                                           cam->center_x + 2 * (cam->pan_px_x / cam->tile_w));
          cam->pan_px_x %= cam->tile_w;
        }
        ++a.session.ui.anim_tick;
        if (smac_session_render(&a.session) != 0) {
          smac_log(SMAC_LOG_ERROR, "render", "failed to render benchmark frame");
          rc = 1;
          goto cleanup;
        }
      }
      const double elapsed = smac_platform_now_s() - start;
      printf("bench: mode=%s res=%ux%u frames=%u total_ms=%.2f avg_ms=%.3f fps=%.2f\n",
             graphics_mode_names[a.session.ui.prefs.graphics_mode], a.session.vw, a.session.vh,
             (unsigned)bench_frames, elapsed * 1000.0, elapsed * 1000.0 / bench_frames,
             elapsed > 0.0 ? bench_frames / elapsed : 0.0);
      rc = 0;
      goto cleanup;
    }
    if (!headless && ticks == 0) {
      a.session.assets.voxel_bake_budget = 2u;
      a.session.ui.cam_smooth_enabled = 1u;
      a.session.ui.gpu_shader_active = 1u;
      a.session.ui.gpu_zoom_preview = 1u;
      a.synced_shader_mode = a.session.ui.prefs.shader_mode;
      (void)smac_renderer_set_shader_mode(a.ren, a.synced_shader_mode);
      a.session.ui.async_ai_turns = 1u;
      a.session.ui.ai_move_anim_enabled = 1u;
      smac_input_set_desktop_smooth(a.input, 1);
      smac_input_set_edge_scroll(a.input, s.edge_scroll || s.fullscreen);
    }
    a.dirty = smac_session_render(&a.session) != 0;
    a.uploaded = 0;
    if (!headless && SDL_InitSubSystem(SDL_INIT_AUDIO) == 0) {
      SDL_AudioSpec want;
      SDL_zero(want);
      want.freq = (int)SMAC_AUDIO_SAMPLE_RATE;
      want.format = AUDIO_S16SYS;
      want.channels = (Uint8)SMAC_AUDIO_CHANNELS;
      want.samples = 512;
      want.callback = audio_cb;
      want.userdata = &a;
      a.audio_dev = SDL_OpenAudioDevice(NULL, 0, &want, NULL, 0);
      if (a.audio_dev != 0) {
        smac_audio_set_lock(&a.session.audio, sdl_audio_lock, sdl_audio_unlock, &a);
        SDL_PauseAudioDevice(a.audio_dev, 0);
      }
    }
  }

  sync_input_viewport(&a);
  memset(&cfg, 0, sizeof(cfg));
  cfg.settings = &s;
  cfg.max_ticks = ticks;
  cfg.pacing = ticks > 0 ? SMAC_PACE_INSTANT : SMAC_PACE_REALTIME;
  cfg.on_event = on_event;
  cfg.on_tick = on_tick;
  cfg.on_render = on_render;
  cfg.user = &a;
  cfg.present_vsync = smac_renderer_vsync_active(a.ren);

  if (smac_platform_run(&cfg, &ran) != 0)
    rc = 1;
  if (rc == 0 && a.has_session && screenshot_path != NULL) {
    uint8_t shader = a.session.ui.gpu_shader_active;
    uint8_t zoom = a.session.ui.gpu_zoom_preview;
    a.session.ui.gpu_shader_active = 0;
    a.session.ui.gpu_zoom_preview = 0;
    int render_rc = smac_session_render(&a.session);
    a.session.ui.gpu_shader_active = shader;
    a.session.ui.gpu_zoom_preview = zoom;
    a.uploaded = 0;
    a.has_prev_fb = 0;
    a.prev_cam_valid = 0;
    if (render_rc != 0) {
      smac_log(SMAC_LOG_ERROR, "render", "failed to render screenshot %s",
               screenshot_path);
      rc = 1;
    } else if (smac_session_write_ppm(&a.session, screenshot_path) != 0) {
      smac_log(SMAC_LOG_ERROR, "render", "failed to write screenshot %s",
               screenshot_path);
      rc = 1;
    }
  }
  smac_log(SMAC_LOG_INFO, "input", "%u commands routed",
           (unsigned)a.input_events);
cleanup:
  reap_lobby_hb(&a);
  if (a.lobby_room_id != 0)
    (void)smac_matchmaker_unregister(a.lobby_ip, a.lobby_port,
                                    a.lobby_room_id, a.lobby_token);
  if (a.audio_dev != 0) {
    SDL_PauseAudioDevice(a.audio_dev, 1);
    SDL_CloseAudioDevice(a.audio_dev);
    a.audio_dev = 0;
  }
  if (a.has_session) {
    smac_audio_set_lock(&a.session.audio, NULL, NULL, NULL);
    smac_session_close(&a.session);
  }
  free(a.prev_fb);
  free(a.movie_bar_fb);
  smac_input_destroy(a.input);
  smac_renderer_destroy(a.ren);
  smac_platform_shutdown();
  if (rc == 0)
    printf("ticks=%u\n", (unsigned)ran);
  return rc;
}
