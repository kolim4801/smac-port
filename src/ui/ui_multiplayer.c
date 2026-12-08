#include "ui/internal.h"
#include "net/net_mp.h"
#include "net/pbem.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct mp_ui_ctx {
    smac_net_host host;
    smac_net_client client;
    smac_net_discover disc;
    uint8_t is_host, is_client, is_discovering;
    uint8_t last_peer_count, last_conn_state, last_slot, last_desync, status_initialized;
} mp_ui_ctx;

static mp_ui_ctx *get_or_create_mp_ctx(smac_ui_state *ui)
{
    if (!ui) return NULL;
    if (!ui->mp_ctx) {
        mp_ui_ctx *ctx = (mp_ui_ctx *)calloc(1, sizeof(mp_ui_ctx));
        if (!ctx) return NULL;
        ui->mp_ctx = ctx;
    }
    return (mp_ui_ctx *)ui->mp_ctx;
}

static void sync_ui_after_world_replace(smac_ui_state *ui, const smac_world *w)
{
    if (!ui || !w) return;
    ui->open_base_id = 0;
    ui->selected_unit_id = 0;
    ui->bar_focus = 0;
    smac_ui_scrub_drafts(ui);
    free(ui->checkpoint_buf);
    ui->checkpoint_buf = NULL;
    ui->checkpoint_len = 0;
    ui->pending_faction = 0;
    ui->radial_open = 0;
    ui->editor_paint_mode = 0;
    ui->viewer_faction = w->active_faction;
    ui->prefs.smart_ai = w->smart_ai;
    ui->prefs.bugfix_rules = w->bugfix_rules;
    ui->pending_smart_ai = w->smart_ai;
    ui->pending_bugfix_rules = w->bugfix_rules;
    (void)smac_ui_select_next_unit(ui, w);
    if (ui->selected_unit_id == 0 && w->axis_x > 0 && w->axis_y > 0) {
        smac_ui_center_on(ui, w, (int32_t)(w->axis_x / 2), (int32_t)(w->axis_y / 2));
    }
}

void smac_ui_multiplayer_free(smac_ui_state *ui)
{
    if (!ui || !ui->mp_ctx) return;
    mp_ui_ctx *ctx = (mp_ui_ctx *)ui->mp_ctx;
    if (ctx->is_host) {
        smac_net_host_stop(&ctx->host);
    }
    if (ctx->is_client) {
        smac_net_client_disconnect(&ctx->client);
    }
    if (ctx->is_discovering) {
        smac_net_discover_stop(&ctx->disc);
    }
    free(ui->mp_ctx);
    ui->mp_ctx = NULL;
}

void smac_ui_open_multiplayer(smac_ui_state *ui)
{
    ui->screen = SMAC_UI_SCREEN_MULTIPLAYER;
    ui->mp_focus_zone = 0;
    ui->mp_cursor = 0;
    ui->mp_btn_idx = 0;

    if (ui->mp_port == 0) {
        ui->mp_port = SMAC_NET_DEFAULT_PORT;
    }

    if (!ui->mp_player_name[0]) {
        snprintf(ui->mp_player_name, sizeof(ui->mp_player_name), "Commander");
    }

    if (!ui->mp_host[0]) {
        snprintf(ui->mp_host, sizeof(ui->mp_host), "127.0.0.1");
    }

    snprintf(ui->mp_status, sizeof(ui->mp_status), "LAN TCP (%u) / PBEM Ready", (unsigned)ui->mp_port);
}

static void stop_all_net(smac_ui_state *ui, mp_ui_ctx *ctx)
{
    if (ui) {
        ui->mp_connected = 0;
        ui->mp_peer_count = 0;
        memset(ui->mp_peers, 0, sizeof ui->mp_peers);
    }
    if (!ctx) return;
    if (ctx->is_host) {
        smac_net_host_stop(&ctx->host);
        ctx->is_host = 0;
    }
    if (ctx->is_client) {
        smac_net_client_disconnect(&ctx->client);
        ctx->is_client = 0;
    }
    if (ctx->is_discovering) {
        smac_net_discover_stop(&ctx->disc);
        ctx->is_discovering = 0;
    }
    ctx->status_initialized = 0;
    ctx->last_peer_count = 0;
    ctx->last_conn_state = 0;
    ctx->last_slot = 0;
    ctx->last_desync = 0;
}

int smac_ui_handle_multiplayer_event(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt, const smac_ui_layout *lay, const smac_input_event *ev)
{
    (void)seats_opt;

    if (ev->cmd == SMAC_CMD_CANCEL || ev->cmd == SMAC_CMD_NAV_BACK || ev->cmd == SMAC_CMD_MENU) {
        ui->screen = SMAC_UI_SCREEN_MAP;
        return 1;
    }

    if (ev->cmd == SMAC_CMD_CURSOR_RIGHT || ev->cmd == SMAC_CMD_CURSOR_DOWN) {
        if (ui->mp_btn_idx < SMAC_UI_MP_BTN_COUNT - 1) {
            ui->mp_btn_idx++;
            return 1;
        }
    } else if (ev->cmd == SMAC_CMD_CURSOR_LEFT || ev->cmd == SMAC_CMD_CURSOR_UP) {
        if (ui->mp_btn_idx > 0) {
            ui->mp_btn_idx--;
            return 1;
        }
    } else if (ev->cmd == SMAC_CMD_SELECT) {
        int clicked_idx = -1;
        if (ui->cursor_from_pointer) {
            for (int b = 0; b < SMAC_UI_MP_BTN_COUNT; ++b) {
                if (smac_ui_rect_contains(&lay->mp_btns[b], (int32_t)ev->x, (int32_t)ev->y)) {
                    clicked_idx = b;
                    break;
                }
            }
        } else {
            clicked_idx = ui->mp_btn_idx;
        }

        if (clicked_idx >= 0 && clicked_idx < SMAC_UI_MP_BTN_COUNT) {
            ui->mp_btn_idx = (uint8_t)clicked_idx;
            mp_ui_ctx *ctx = get_or_create_mp_ctx(ui);

            if (clicked_idx == 0) {
                /* Host LAN */
                if (ctx) {
                    stop_all_net(ui, ctx);
                    uint16_t port = ui->mp_port ? ui->mp_port : (uint16_t)SMAC_NET_DEFAULT_PORT;
                    if (smac_net_host_start(&ctx->host, port, ui->mp_player_name, 1) == 0) {
                        ui->mp_port = smac_net_host_port(&ctx->host);
                        ctx->is_host = 1;
                        ui->mp_connected = 1;
                        ctx->status_initialized = 1;
                        ctx->last_peer_count = 0;
                        snprintf(ui->mp_status, sizeof(ui->mp_status), "Hosting on port %u", (unsigned)ui->mp_port);
                    } else {
                        snprintf(ui->mp_status, sizeof(ui->mp_status), "Failed to host on port %u", (unsigned)port);
                    }
                }
                return 1;
            } else if (clicked_idx == 1) {
                /* Discover */
                if (ctx) {
                    stop_all_net(ui, ctx);
                    if (smac_net_discover_start(&ctx->disc) == 0) {
                        ctx->is_discovering = 1;
                        smac_net_discover_poll(&ctx->disc, 10);
                        
                        memset(ui->mp_peers, 0, sizeof(ui->mp_peers));
                        ui->mp_peer_count = 0;
                        for (size_t i = 0; i < ctx->disc.count && i < 7; ++i) {
                            if (ctx->disc.entries[i].valid && ui->mp_peer_count < 7) {
                                snprintf(ui->mp_peers[ui->mp_peer_count], sizeof(ui->mp_peers[0]),
                                         "%.20s (%.15s:%u)", ctx->disc.entries[i].session_name,
                                         ctx->disc.entries[i].host, (unsigned)ctx->disc.entries[i].port);
                                if (ui->mp_peer_count == 0) {
                                    snprintf(ui->mp_host, sizeof(ui->mp_host), "%s", ctx->disc.entries[i].host);
                                    ui->mp_port = ctx->disc.entries[i].port;
                                }
                                ui->mp_peer_count++;
                            }
                        }
                        snprintf(ui->mp_status, sizeof(ui->mp_status), "Discovered %u hosts", (unsigned)ui->mp_peer_count);
                    } else {
                        snprintf(ui->mp_status, sizeof(ui->mp_status), "Discovery failed");
                    }
                }
                return 1;
            } else if (clicked_idx == 2) {
                /* Join LAN */
                if (ctx) {
                    stop_all_net(ui, ctx);
                    const char *target_host = ui->mp_host[0] ? ui->mp_host : "127.0.0.1";
                    uint16_t port = ui->mp_port ? ui->mp_port : (uint16_t)SMAC_NET_DEFAULT_PORT;
                    uint8_t fac = w ? w->active_faction : 1u;
                    if (smac_net_client_connect(&ctx->client, target_host, port, ui->mp_player_name, fac) == 0) {
                        ctx->is_client = 1;
                        uint32_t prev_sync = ctx->client.sync_count;
                        int pr = smac_net_client_poll(&ctx->client, w ? w->rules : NULL, w, 0);
                        if (w && ctx->client.sync_count != prev_sync) {
                            sync_ui_after_world_replace(ui, w);
                        }
                        if (pr < 0) {
                            uint8_t desync = ctx->client.desync_detected;
                            smac_net_client_disconnect(&ctx->client);
                            ctx->is_client = 0;
                            ui->mp_connected = 0;
                            ctx->status_initialized = 1;
                            if (desync) {
                                snprintf(ui->mp_status, sizeof(ui->mp_status), "Desync detected - disconnected");
                            } else {
                                snprintf(ui->mp_status, sizeof(ui->mp_status), "Failed to connect to %s:%u", target_host, (unsigned)port);
                            }
                        } else if (!ctx->client.connected && !ctx->client.connecting) {
                            uint8_t desync = ctx->client.desync_detected;
                            smac_net_client_disconnect(&ctx->client);
                            ctx->is_client = 0;
                            ui->mp_connected = 0;
                            ctx->status_initialized = 1;
                            snprintf(ui->mp_status, sizeof(ui->mp_status), "%s",
                                     desync ? "Desync detected - disconnected" : "Disconnected");
                        } else {
                            ui->mp_connected = ctx->client.connected;
                            ctx->status_initialized = 1;
                            ctx->last_conn_state = ctx->client.connected ? 2u : 1u;
                            ctx->last_slot = ctx->client.slot;
                            ctx->last_desync = ctx->client.desync_detected;
                            if (ctx->client.connected) {
                                snprintf(ui->mp_status, sizeof(ui->mp_status), "Connected to host (Slot %u)", (unsigned)ctx->client.slot);
                            } else {
                                snprintf(ui->mp_status, sizeof(ui->mp_status), "Connecting to %s:%u", target_host, (unsigned)port);
                            }
                        }
                    } else {
                        snprintf(ui->mp_status, sizeof(ui->mp_status), "Failed to connect to %s:%u", target_host, (unsigned)port);
                    }
                }
                return 1;
            } else if (clicked_idx == 3) {
                /* PBEM Save */
                if (w) {
                    char path[640];
                    int r;
                    if (ui->save_dir[0] != '\0') {
                        r = snprintf(path, sizeof(path), "%s/turn.smacpbem", ui->save_dir);
                    } else {
                        r = snprintf(path, sizeof(path), "turn.smacpbem");
                    }
                    if (r >= 0 && (size_t)r < sizeof(path)) {
                        uint8_t next_fac = (uint8_t)((w->active_faction % 7u) + 1u);
                        for (uint32_t k = 0; k < 7; ++k) {
                            uint8_t cand = (uint8_t)(((w->active_faction + k) % 7u) + 1u);
                            if (w->factions[cand].active && !w->factions[cand].eliminated) {
                                next_fac = cand;
                                break;
                            }
                        }
                        uint8_t *buf = NULL;
                        size_t len = 0;
                        if (smac_pbem_export(w, next_fac, NULL, NULL, &buf, &len) == 0 && buf) {
                            if (smac_pbem_save_file(path, buf, len) == 0) {
                                snprintf(ui->mp_status, sizeof(ui->mp_status), "PBEM saved to %.78s", path);
                            } else {
                                snprintf(ui->mp_status, sizeof(ui->mp_status), "PBEM save failed");
                            }
                            free(buf);
                        } else {
                            snprintf(ui->mp_status, sizeof(ui->mp_status), "PBEM export failed");
                        }
                    } else {
                        snprintf(ui->mp_status, sizeof(ui->mp_status), "PBEM path truncated");
                    }
                } else {
                    snprintf(ui->mp_status, sizeof(ui->mp_status), "No world to save");
                }
                return 1;
            } else if (clicked_idx == 4) {
                /* PBEM Load */
                if (w) {
                    char path[640];
                    int r;
                    if (ui->save_dir[0] != '\0') {
                        r = snprintf(path, sizeof(path), "%s/turn.smacpbem", ui->save_dir);
                    } else {
                        r = snprintf(path, sizeof(path), "turn.smacpbem");
                    }
                    if (r >= 0 && (size_t)r < sizeof(path)) {
                        uint8_t *buf = NULL;
                        size_t len = 0;
                        if (smac_pbem_load_file(path, &buf, &len) == 0 && buf) {
                            smac_pbem_header hdr;
                            if (smac_pbem_import(buf, len, NULL, w->rules, w, &hdr) == 0) {
                                sync_ui_after_world_replace(ui, w);
                                snprintf(ui->mp_status, sizeof(ui->mp_status), "PBEM loaded turn %u", (unsigned)hdr.turn);
                            } else {
                                snprintf(ui->mp_status, sizeof(ui->mp_status), "PBEM import failed");
                            }
                            free(buf);
                        } else {
                            snprintf(ui->mp_status, sizeof(ui->mp_status), "PBEM file read failed");
                        }
                    } else {
                        snprintf(ui->mp_status, sizeof(ui->mp_status), "PBEM path truncated");
                    }
                } else {
                    snprintf(ui->mp_status, sizeof(ui->mp_status), "No world target");
                }
                return 1;
            } else if (clicked_idx == 5) {
                /* Close */
                ui->screen = SMAC_UI_SCREEN_MAP;
                return 1;
            }
        }
    }

    return 0;
}

void smac_ui_multiplayer_tick(smac_ui_state *ui, smac_world *w)
{
    if (!ui) return;

    if ((ui->mp_mode == 1 || ui->mp_mode == 2) && !ui->mp_ctx) {
        mp_ui_ctx *ctx = get_or_create_mp_ctx(ui);
        if (ctx) {
            if (ui->mp_mode == 1) {
                /* Host */
                stop_all_net(ui, ctx);
                uint16_t port = ui->mp_port ? ui->mp_port : (uint16_t)SMAC_NET_DEFAULT_PORT;
                if (smac_net_host_start(&ctx->host, port, ui->mp_player_name, 1) == 0) {
                    ui->mp_port = smac_net_host_port(&ctx->host);
                    ctx->is_host = 1;
                    ui->mp_connected = 1;
                    ctx->status_initialized = 1;
                    ctx->last_peer_count = 0;
                    snprintf(ui->mp_status, sizeof(ui->mp_status), "Hosting on port %u", (unsigned)ui->mp_port);
                } else {
                    snprintf(ui->mp_status, sizeof(ui->mp_status), "Failed to host on port %u", (unsigned)port);
                }
            } else if (ui->mp_mode == 2) {
                /* Join */
                stop_all_net(ui, ctx);
                const char *target_host = ui->mp_host[0] ? ui->mp_host : "127.0.0.1";
                uint16_t port = ui->mp_port ? ui->mp_port : (uint16_t)SMAC_NET_DEFAULT_PORT;
                uint8_t fac = w ? w->active_faction : 1u;
                if (smac_net_client_connect(&ctx->client, target_host, port, ui->mp_player_name, fac) == 0) {
                    ctx->is_client = 1;
                    ui->mp_connected = ctx->client.connected;
                    ctx->status_initialized = 1;
                    ctx->last_conn_state = ctx->client.connected ? 2u : (ctx->client.connecting ? 1u : 0u);
                    ctx->last_slot = ctx->client.slot;
                    ctx->last_desync = ctx->client.desync_detected;
                    if (ctx->client.connected) {
                        snprintf(ui->mp_status, sizeof(ui->mp_status), "Connected to host (Slot %u)", (unsigned)ctx->client.slot);
                    } else {
                        snprintf(ui->mp_status, sizeof(ui->mp_status), "Connecting to %s:%u", target_host, (unsigned)port);
                    }
                } else {
                    snprintf(ui->mp_status, sizeof(ui->mp_status), "Failed to connect to %s:%u", target_host, (unsigned)port);
                }
            }
        }
        ui->mp_mode = 0;
    }

    if (!ui->mp_ctx) return;
    mp_ui_ctx *ctx = (mp_ui_ctx *)ui->mp_ctx;

    if (ctx->is_host) {
        smac_net_host_poll(&ctx->host, 0);
        memset(ui->mp_peers, 0, sizeof(ui->mp_peers));
        ui->mp_peer_count = 0;
        for (int i = 0; i < SMAC_NET_MAX_PEERS; ++i) {
            if (ctx->host.peers[i].info.active && ui->mp_peer_count < 7) {
                snprintf(ui->mp_peers[ui->mp_peer_count], sizeof(ui->mp_peers[0]),
                         "Slot %u: %.20s (Fac %u)", (unsigned)(ctx->host.peers[i].info.slot & 0xff),
                         (const char *)ctx->host.peers[i].info.name, (unsigned)(ctx->host.peers[i].info.faction_id & 0xff));
                ui->mp_peer_count++;
            }
        }
        ui->mp_connected = ctx->host.running;
        if (!ctx->host.running) {
            smac_net_host_stop(&ctx->host);
            ctx->is_host = 0;
            ui->mp_connected = 0;
        }
        if (!ctx->status_initialized || ui->mp_peer_count != ctx->last_peer_count) {
            ctx->last_peer_count = ui->mp_peer_count;
            ctx->status_initialized = 1;
            snprintf(ui->mp_status, sizeof(ui->mp_status), "Hosting: %u peers", (unsigned)ui->mp_peer_count);
        }
    } else if (ctx->is_client) {
        uint32_t prev_sync = ctx->client.sync_count;
        int pr = smac_net_client_poll(&ctx->client, w ? w->rules : NULL, w, 0);
        if (w && ctx->client.sync_count != prev_sync) {
            sync_ui_after_world_replace(ui, w);
        }
        if (pr < 0 || (!ctx->client.connected && !ctx->client.connecting)) {
            uint8_t desync = ctx->client.desync_detected;
            smac_net_client_disconnect(&ctx->client);
            ctx->is_client = 0;
            ui->mp_connected = 0;
            ctx->status_initialized = 1;
            snprintf(ui->mp_status, sizeof(ui->mp_status), "%s",
                     desync ? "Desync detected - disconnected" : "Disconnected");
        } else {
            ui->mp_connected = ctx->client.connected;
            uint8_t conn_state = ctx->client.connected ? 2u : (ctx->client.connecting ? 1u : 0u);
            if (!ctx->status_initialized || conn_state != ctx->last_conn_state ||
                ctx->client.slot != ctx->last_slot || ctx->client.desync_detected != ctx->last_desync) {
                ctx->last_conn_state = conn_state;
                ctx->last_slot = ctx->client.slot;
                ctx->last_desync = ctx->client.desync_detected;
                ctx->status_initialized = 1;
                if (ctx->client.connected) {
                    snprintf(ui->mp_status, sizeof(ui->mp_status), "Connected to host (Slot %u)", (unsigned)ctx->client.slot);
                } else if (ctx->client.connecting) {
                    snprintf(ui->mp_status, sizeof(ui->mp_status), "Connecting...");
                } else {
                    snprintf(ui->mp_status, sizeof(ui->mp_status), "Disconnected");
                }
            }
        }
    } else if (ctx->is_discovering) {
        smac_net_discover_poll(&ctx->disc, 0);
        memset(ui->mp_peers, 0, sizeof(ui->mp_peers));
        ui->mp_peer_count = 0;
        for (size_t i = 0; i < ctx->disc.count && i < 7; ++i) {
            if (ctx->disc.entries[i].valid && ui->mp_peer_count < 7) {
                snprintf(ui->mp_peers[ui->mp_peer_count], sizeof(ui->mp_peers[0]),
                         "%.20s (%.15s:%u)", ctx->disc.entries[i].session_name,
                         ctx->disc.entries[i].host, (unsigned)ctx->disc.entries[i].port);
                ui->mp_peer_count++;
            }
        }
    }
}

void smac_ui_render_multiplayer(const smac_ui_state *ui, const smac_ui_layout *lay, smac_iso_assets *assets, uint32_t *fb, unsigned vw, unsigned vh)
{
    if (!ui || !lay || lay->mp_panel.w <= 0 || lay->mp_panel.h <= 0) {
        return;
    }

    const char *btn_labels[] = {"Host LAN", "Discover", "Join LAN", "PBEM Save", "PBEM Load", "Close"};
    char buf[256];

    smac_ui_draw_popup_chrome(assets, fb, vw, vh, lay->mp_panel);

    smac_ui_rect header_rect = {
        lay->mp_panel.x + 20,
        lay->mp_panel.y + 6,
        lay->mp_panel.w - 40,
        smac_ui_text_height(assets, SMAC_ISO_FONT_UI, (int)vw, (int)vh, 16)
    };
    smac_ui_draw_label_color(assets, fb, vw, vh, header_rect, "Multiplayer (LAN / PBEM)", 0, 0x8EAAD8FFu);

    snprintf(buf, sizeof(buf), "Player: %s", ui->mp_player_name);
    smac_ui_draw_label(assets, fb, vw, vh, lay->mp_rows[0], buf, 0);

    snprintf(buf, sizeof(buf), "Host: %s:%u", ui->mp_host, (unsigned)ui->mp_port);
    smac_ui_draw_label(assets, fb, vw, vh, lay->mp_rows[1], buf, 0);

    snprintf(buf, sizeof(buf), "Status: %s", ui->mp_status);
    smac_ui_draw_label(assets, fb, vw, vh, lay->mp_rows[2], buf, 0);

    snprintf(buf, sizeof(buf), "Peers: %d", ui->mp_peer_count);
    smac_ui_draw_label(assets, fb, vw, vh, lay->mp_rows[3], buf, 0);

    for (int i = 4; i < SMAC_UI_MP_VISIBLE_ROWS; ++i) {
        if (ui->mp_peers[i - 4][0] != '\0') {
            smac_ui_draw_label(assets, fb, vw, vh, lay->mp_rows[i], ui->mp_peers[i - 4], 0);
        }
    }

    for (int i = 0; i < SMAC_UI_MP_BTN_COUNT; ++i) {
        smac_ui_draw_button(assets, fb, vw, vh, lay->mp_btns[i], btn_labels[i], (i == ui->mp_btn_idx));
    }
}
