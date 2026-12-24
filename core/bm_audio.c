/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Erbubar23 */
/* Bubba Machine — contexto de audio: cola de comandos, MIDI de entrada y render. */
#include <string.h>
#include <stddef.h>
#include "bm_audio.h"
#include "bm_wave.h"
#include "bm_prof.h"
#include "bm_util.h"
#include "bm_fm.h"
#include "bm_drums.h"
#include "bm_params.h"

#ifdef __GCC_PI32V2__
#define CMD_BARRIER() __asm__ volatile("csync" ::: "memory")
#else
#define CMD_BARRIER() __atomic_thread_fence(__ATOMIC_ACQ_REL)
#endif

bool bm_cmd_push(bm_cmdq *q, const bm_cmd *c)
{
    uint16_t w = q->w, nw = (uint16_t)((w + 1) % BM_CMDQ_LEN);
    CMD_BARRIER();
    if (nw == q->r) return false;          /* llena: se descarta (la UI lo reintenta) */
    q->q[w] = *c;
    CMD_BARRIER();
    q->w = nw;
    return true;
}

bool bm_cmd_pop(bm_cmdq *q, bm_cmd *c)
{
    uint16_t r = q->r;
    if (r == q->w) return false;
    CMD_BARRIER();
    *c = q->q[r];
    CMD_BARRIER();
    q->r = (uint16_t)((r + 1) % BM_CMDQ_LEN);
    return true;
}

void bm_audio_init(bm_ctx *c, bm_pattern *pat, bm_song *song, bm_cmdq *q, bm_audio_mem *mem)
{
    memset(c, 0, sizeof *c);
    c->pat = pat; c->song = song; c->cmdq = q;
    c->mem = mem;
    for (int t = 0; t < BM_TRACKS; t++) c->tbuf[t] = c->pbuf[t];
    memset(mem, 0, sizeof *mem);
    c->smp_base_inc = (uint32_t)(((uint64_t)BM_SMP_RATE << 16) / BM_FS);
    bm_fm_init((float)BM_FS);
    bm_drm_init((float)BM_FS);
    bm_wv_init((float)BM_FS);
    bm_dsp_reset();
    bm_bx7_fx_reset();
    c->scene_q = -1;
    for (int t = 0; t < BM_TRACKS; t++) {
        c->eng[t].ctx = c;
        c->eng[t].track = (uint8_t)t;
        c->eng[t].vt = bm_engine_vt_for(pat->trk[t].engine);
        c->eng[t].vt->init(&c->eng[t]);
    }
    bm_seq_set_bpm(c, pat->meta.bpm_x10);
    c->queued = -1;
    c->sc_trig_at = -1;
    c->punch_req = c->punch_cur = 0xFF;
    c->master_target = 820; c->master_gain = 0;
    c->fade_gain = 1.0f;
    c->drive = 25;
    c->sync_ppqn = 2;
    c->roll_cfg.swing = 50; c->roll_cfg.ramp_len = BM_BAR_TICKS;
    c->st.queued = 0xFF; c->st.punch = 0xFF; c->st.step = -1;
    c->st.scene = 0xFF; c->st.scene_q = 0xFF;
    c->st.brk_slice = -1;
    c->st.smp_pos_src = -1;
    c->cc_map[0] = 74; c->cc_map[1] = 71; c->cc_map[2] = 73; c->cc_map[3] = 72;
    for (int i = 0; i < 16; i++) c->st.gen_sl[i] = 0xFF;
}

/* ------------------------------------------------------------ grabadora (arena de 48 KiB) */
static void smp_voices_off(bm_ctx *c, int src)
{
    for (int i = 0; i < BM_VOICES; i++)
        if (c->voice[i].active && c->voice[i].track == 1 && (src < 0 || c->voice[i].src == src)) { c->voice[i].active = 0; c->voice[i].pend = 0; }
}

void bm_smp_rec_start(bm_ctx *c)
{
    smp_voices_off(c, -1);
    c->smp_armed = 0; c->st.smp_armed = 0;
    c->smp_rec = 1; c->smp_rec_adpcm = 1;
    c->smp_rec_pos = 0; c->smp_dec_acc = 0; memset(c->smp_z, 0, sizeof c->smp_z);
    bm_adpcm_enc_init(&c->smp_enc);
    c->punch_cur = c->punch_req = 0xFF;
    memset(c->mem->arena, 0, sizeof c->mem->arena);
    c->arena_busy = 1;
    c->st.smp_rec = 1; c->st.smp_len = 0;
}

void bm_smp_rec_stop(bm_ctx *c)
{
    c->smp_rec = 0; c->st.smp_rec = 0;
    uint32_t len = c->smp_rec_pos;
    if (!len) { c->arena_busy = c->st.smp_unsaved; return; }
    bm_smp_src *m = &c->smp[0];                         /* la toma nueva, sin guardar (se escucha en la grabadora) */
    smp_voices_off(c, BM_TAKE_NEW);
    memset(m, 0, sizeof *m);
    m->data = (const int8_t *)c->mem->arena; m->len = len; m->gain = 64;
    m->flags = c->smp_rec_adpcm ? BM_TAKE_F_ADPCM : 0;
    m->rate = c->smp_rec_adpcm ? BM_SMP_REC_RATE : BM_SMP_RATE;
    m->data_bytes = bm_take_data_bytes(m->flags, len);
    m->bpm_x10 = c->pat->meta.bpm_x10;
    uint32_t bar = (uint32_t)m->rate * 2400u / (m->bpm_x10 ? m->bpm_x10 : 1200u);     /* muestras por compás */
    uint32_t bars = (len + bar / 2) / (bar ? bar : 1);
    m->bars = (uint8_t)(bars < 1 ? 1 : bars > 8 ? 8 : bars);
    m->kslice = m->sslice = 0xFF;
    c->st.smp_unsaved = 1; c->st.smp_len = len;
    c->gen_blk = 0;
}

/* ------------------------------------------------------------ MIDI de entrada */
static void midi_byte(bm_ctx *c, uint8_t b)
{
    if (b >= 0xF8) {                        /* tiempo real */
        if (b == 0xF8 && c->ext_clock) {
            uint32_t now = c->sample_clock;
            if (c->ext_seen) {
                uint32_t iv = now - c->ext_last;
                if (iv > 4 && iv < BM_FS) {
                    uint32_t spt = (uint32_t)(((uint64_t)iv << 16) / 4u);
                    c->spt_q16 = (c->spt_q16 * 3u + spt) / 4u;   /* filtro de jitter */
                }
            }
            c->ext_last = now; c->ext_seen = 1;
            if (c->ext_budget < 12) c->ext_budget += 4;
            c->st.ext_ok = 1;
        } else if (b == 0xFA && c->ext_clock) {
            c->ext_budget = 0; bm_seq_start(c, 1);
        } else if (b == 0xFB && c->ext_clock) {
            c->playing = 1; c->st.playing = 1;
        } else if (b == 0xFC && c->ext_clock) {
            bm_seq_stop(c);
        }
        return;
    }
    if (b & 0x80) { c->midi_status = b; c->midi_have = 0; return; }
    if (!c->midi_status) return;
    uint8_t ch = c->midi_status & 0x0F, ty = c->midi_status & 0xF0;
    if (ty == 0xC0) {                       /* Program Change (2 bytes: status + program) */
        if (c->midi_pc && ch < BM_TRACKS) {
            int prog = (int)c->midi_bank[ch] * 128 + (int)(b & 0x7F);
            if (bm_is_tr(c->pat, ch)) bm_kit_apply(bm_trk_tr(c->pat, ch), prog);
            else if (bm_engine_paged(c->pat->trk[ch].engine)) bm_preset_apply(c->pat, ch, prog);
            c->pat->trk[ch].source = (uint8_t)(prog & 0x7F);
            c->fmv_gen++;
            c->st.edits++;
        }
        return;
    }
    if (ty == 0xD0) return;                 /* Channel Pressure (2 bytes): ignorado */
    if (!c->midi_have) { c->midi_d1 = b; c->midi_have = 1; return; }
    c->midi_have = 0;
    if (ch >= BM_TRACKS) return;           /* canales 1..6 = pistas */
    if (ty == 0xB0) {                       /* Control Change: Bank Select, MIDI Learn y macros 0..3 */
        uint8_t cc = c->midi_d1 & 0x7F, val = b & 0x7F;
        if (cc == 0 || cc == 32) { c->midi_bank[ch] = val & 3u; return; }
        if (c->midi_learn) {
            uint8_t sl = c->learn_slot & 3u;
            c->cc_map[sl] = cc;
            c->midi_learn = 0;
            c->st.last_cc = cc;
            c->st.last_cc_slot = sl;
            c->st.midi_learned++;
            return;
        }
        for (int m = 0; m < 4; m++) {
            if (c->cc_map[m] == cc) {
                c->pat->trk[ch].macro[m] = val;
                if (c->rec && c->playing) {
                    int len = bm_trk_len(c->pat, ch, 0);
                    int s = (int)(c->st.tn[ch] % (uint32_t)(len ? len : 16));
                    c->pat->motion[ch][m][s] = val;
                }
                c->st.edits++;
            }
        }
        return;
    }
    if (ch == 1) c->midi_d1 &= 7;          /* sampler: la nota elige el slice */
    if (ty == 0x90 && b) bm_live_note(c, ch, c->midi_d1, b, 1);
    else if (ty == 0x80 || (ty == 0x90 && !b)) bm_live_note(c, ch, c->midi_d1, 0, 0);
}

/* ------------------------------------------------------------ comandos */
static void all_off(bm_ctx *c)
{
    for (int i = 0; i < BM_VOICES; i++) {
        bm_voice *v = &c->voice[i];
        if (v->active) { v->gate = 0; if (v->stage != ENV_OFF) v->stage = ENV_REL; bm_voice_fade(v); }
        v->pend = 0;
    }
    for (int t = 0; t < BM_TRACKS; t++) { c->arp[t].n = 0; c->arp[t].playing = 0; }
    for (int t = 0; t < BM_TR_TRACKS; t++) { c->roll[t].mask = 0; c->roll[t].tail_m = 0; }
    c->brk_live = 0;
    memset(c->strum, 0, sizeof c->strum);
}

static void apply(bm_ctx *c, const bm_cmd *k)
{
    switch (k->type) {
    case CMD_NOTE_ON: bm_live_note(c, k->a, k->b, k->c, 1); break;
    case CMD_NOTE_OFF: bm_live_note(c, k->a, k->b, 0, 0); break;
    case CMD_SET_EVENT:
        if (k->a >= BM_TR_TRACKS && k->a < BM_TRACKS && k->b < BM_STEPS && k->c < BM_EVENTS && !bm_is_grid(c->pat, k->a))
            *bm_ev(c->pat, k->a, k->b, k->c) = k->u.ev;
        break;
    case CMD_SET_TRSTEP:
        if (k->a < BM_TRACKS && bm_is_grid(c->pat, k->a) && k->b < BM_LANES && k->c < BM_STEPS) {
            bm_tr *tr = bm_trk_tr(c->pat, k->a);
            uint8_t v = (uint8_t)k->u.i;
            if (!(v & ST_ON)) { bm_tr_lock_clear_step(tr, k->c, k->b); bm_tr_ghost_set(tr, k->b, k->c, 0); v = 0; }
            else v = (uint8_t)((v & ~ST_LOCK) | (tr->st[k->b][k->c] & ST_LOCK));
            tr->st[k->b][k->c] = v;
        }
        break;
    case CMD_TR_LOCK:
        if (k->a < BM_TRACKS && bm_is_grid(c->pat, k->a) && k->b < BM_LANES && k->c < BM_STEPS)
            bm_tr_lock_set(bm_trk_tr(c->pat, k->a), k->c, k->b, (k->u.i >> 8) & 0xFF, (k->u.i & 0x10000) ? -1 : (k->u.i & 0xFF));
        break;
    case CMD_SET_LANE:
        if (k->a < BM_TRACKS && bm_is_grid(c->pat, k->a) && k->b < BM_LANES && k->c < sizeof(bm_lane)) ((uint8_t *)&bm_trk_tr(c->pat, k->a)->lane[k->b])[k->c] = (uint8_t)k->u.i;
        break;
    case CMD_SET_PRM:
        if (k->a < BM_TRACKS && k->b < BM_PRM) c->pat->prm[k->a][k->b] = k->c;
        break;
    case CMD_FMV:
        if (k->a < BM_FMV_BYTES) { c->pat->fmv[k->a] = (uint8_t)bm_clampi(k->b, 0, bm_fmv_max(k->a)); c->fmv_gen++; }
        break;
    case CMD_PRESET:
        if (k->a >= BM_TRACKS) break;
        if (bm_is_tr(c->pat, k->a)) bm_kit_apply(bm_trk_tr(c->pat, k->a), k->b);
        else if (k->b == 0xFF) { bm_prm_defaults(c->pat, k->a); break; }   /* INIT SOUND: el preset queda */
        else bm_preset_apply(c->pat, k->a, k->b);
        c->pat->trk[k->a].source = k->b;
        c->fmv_gen++;
        break;
    case CMD_LANE_MUTE:
        if (k->a < BM_TRACKS && bm_is_grid(c->pat, k->a)) bm_trk_tr(c->pat, k->a)->mute = (uint16_t)k->u.i;
        break;
    case CMD_SET_TRACK:
        if (k->a < BM_TRACKS && k->b < sizeof(bm_track) && k->b != offsetof(bm_track, engine)) {
            uint8_t v = k->c;
            if (k->b == offsetof(bm_track, length)) v = (uint8_t)bm_clampi(v, 1, BM_STEPS);
            else if (k->b == offsetof(bm_track, speed) && v >= SPD_COUNT) v = SPD_X1;
            else if (k->b == offsetof(bm_track, midi_ch)) v &= 15u;
            else if (k->b == offsetof(bm_track, qfree) && v > 3) v = 0;
            else if (k->b == offsetof(bm_track, transpose) && v > 48) v = 48;
            ((uint8_t *)&c->pat->trk[k->a])[k->b] = v;
            if (k->b == offsetof(bm_track, midi_out)) bm_engines_sync(c);
        }
        break;
    case CMD_SET_META:
        if (k->b >= 2 && k->b < sizeof(bm_meta)) {
            uint8_t v = k->c;
            if (k->b == offsetof(bm_meta, swing)) v = (uint8_t)bm_clampi(v, 50, 75);
            else if (k->b == offsetof(bm_meta, master) && v > 8) v = 8;
            else if (k->b == offsetof(bm_meta, scale) && v >= BM_SCALES) v = 0;
            else if (k->b == offsetof(bm_meta, root)) v %= 12;
            else if (k->b == offsetof(bm_meta, transpose) && v > 48) v = 48;
            ((uint8_t *)&c->pat->meta)[k->b] = v;
        }
        break;
    case CMD_SET_PAD:
        if (k->b == PAD_F_BULK) {
            if (k->u.ptr) memcpy(c->pat->pad, k->u.ptr, sizeof c->pat->pad);
            break;
        }
        if (k->a < BM_LANES) {
            bm_pad *d = &c->pat->pad[k->a];
            switch (k->b) {
            case PAD_F_SRC: d->src = k->c; break;
            case PAD_F_MODE: d->mode = (uint8_t)(k->c % PAD_MODES); break;
            case PAD_F_PITCH: d->pitch = (uint8_t)bm_clampi(k->c, 0, 48); break;
            case PAD_F_FLAGS: d->flags = k->c; break;
            case PAD_F_ATK: d->attack = (uint8_t)bm_clampi(k->c, 0, 127); break;
            case PAD_F_REL: d->release = (uint8_t)bm_clampi(k->c, 0, 127); break;
            case PAD_F_LOOPS: d->loop_s = k->c; if (d->loop_e && d->loop_e <= d->loop_s) d->loop_e = (uint8_t)(d->loop_s + 1); break;
            case PAD_F_LOOPE: d->loop_e = (k->c && k->c <= d->loop_s) ? (uint8_t)(d->loop_s + 1) : k->c; break;
            case PAD_F_RANGE: {
                uint32_t s = (uint32_t)(k->u.i & 0xFFFFu), n = (uint32_t)k->u.i >> 16;
                if (k->c & 1u) { s <<= 1; n <<= 1; }
                bm_pad_set_range(d, s, n);
                break;
            }
            case PAD_F_CLEAR: bm_pad_clear(d); break;
            case PAD_F_RESET:
                d->pitch = 24; d->mode = PAD_ONESHOT; d->flags &= (uint8_t)~PAD_REV;
                d->attack = 0; d->release = 20; d->loop_s = 0; d->loop_e = 0;
                break;
            case PAD_F_TAKE:
                bm_pad_clear(d);
                d->src = k->c;
                bm_pad_set_range(d, 0, (uint32_t)k->u.i);
                break;
            default: break;
            }
        }
        break;
    case CMD_MORPH: {
        bm_pattern *p = c->pat;
        if (k->a == 0 || k->a == 1) {
            uint8_t (*dst)[6] = k->a == 0 ? p->morph_a : p->morph_b;
            for (int t = 0; t < BM_TRACKS; t++) {
                for (int m = 0; m < 4; m++) dst[t][m] = p->trk[t].macro[m];
                dst[t][4] = p->trk[t].djf;
                dst[t][5] = p->trk[t].send;
            }
            p->morph_has |= (uint8_t)(1u << k->a);
            if (p->morph_has == 1) memcpy(p->morph_b, p->morph_a, sizeof p->morph_b);
            else if (p->morph_has == 2) memcpy(p->morph_a, p->morph_b, sizeof p->morph_a);
            p->meta.morph = k->a == 0 ? 0 : 127;
        } else if (k->a == 2) {
            uint8_t mv = (uint8_t)bm_clampi(k->b, 0, 127);
            p->meta.morph = mv;
            if (p->morph_has) {
                for (int t = 0; t < BM_TRACKS; t++) {
                    for (int m = 0; m < 4; m++)
                        p->trk[t].macro[m] = (uint8_t)((p->morph_a[t][m] * (127 - mv) + p->morph_b[t][m] * mv + 63) / 127);
                    p->trk[t].djf  = (uint8_t)((p->morph_a[t][4] * (127 - mv) + p->morph_b[t][4] * mv + 63) / 127);
                    p->trk[t].send = (uint8_t)((p->morph_a[t][5] * (127 - mv) + p->morph_b[t][5] * mv + 63) / 127);
                }
            }
        }
        break;
    }
    case CMD_SET_MOTION:
        if (k->a < BM_TRACKS) {
            if (k->b == 0xFF) memset(c->pat->motion[k->a], BM_LOCK_NONE, sizeof c->pat->motion[k->a]);
            else if (k->b < BM_STEPS && k->c < 4) c->pat->motion[k->a][k->c][k->b] = (uint8_t)k->u.i;
        }
        break;
    case CMD_MIDI_CFG:
        c->midi_pc = k->a != 0;
        c->midi_learn = k->b != 0;
        c->learn_slot = k->c & 3u;
        for (int m = 0; m < 4; m++) c->cc_map[m] = (uint8_t)((uint32_t)k->u.i >> (m * 8));
        break;
    case CMD_TR_EUC:                      /* la fila entera de una vez: 64 pasos sueltos no caben en la cola */
        if (k->u.ptr && k->a < BM_TRACKS && bm_is_grid(c->pat, k->a) && k->b < BM_LANES) {
            bm_tr *tr = bm_trk_tr(c->pat, k->a);
            const uint8_t *src = (const uint8_t *)k->u.ptr;
            for (int s = 0; s < k->c && s < BM_STEPS; s++) {
                uint8_t v = src[s], old = tr->st[k->b][s];
                bm_tr_ghost_set(tr, k->b, s, 0);
                if (!(v & ST_ON)) { bm_tr_lock_clear_step(tr, s, k->b); v = 0; }
                else if (old & ST_ON) v |= (uint8_t)(old & (ST_LOCK | ST_RAT_MASK | ST_FLAM));   /* el que sigue puesto conserva lo suyo */
                tr->st[k->b][s] = v;
            }
        }
        break;
    case CMD_TR_EXTRA:
        if (k->a < BM_TRACKS && bm_is_grid(c->pat, k->a) && k->b < BM_LANES) {
            bm_tr *tr = bm_trk_tr(c->pat, k->a);
            int l = k->b;
            switch (k->c) {
            case TRE_GHOST:
                bm_tr_ghost_set(tr, l, k->u.i & 63, (k->u.i >> 8) & 1);
                break;
            case TRE_B_TUNE:  tr->ab[l].tune  = (uint8_t)bm_clampi(k->u.i, 0, 127); break;
            case TRE_B_DECAY: tr->ab[l].decay = (uint8_t)bm_clampi(k->u.i, 0, 127); break;
            case TRE_B_TONE:  tr->ab[l].tone  = (uint8_t)bm_clampi(k->u.i, 0, 127); break;
            case TRE_B_COLOR: tr->ab[l].color = (uint8_t)bm_clampi(k->u.i, 0, 127); break;
            case TRE_MORPH:   tr->morph[l]    = (uint8_t)bm_clampi(k->u.i, 0, 127); break;
            case TRE_COPY_AB:
                tr->ab[l].tune = tr->lane[l].tune; tr->ab[l].decay = tr->lane[l].decay;
                tr->ab[l].tone = tr->lane[l].tone; tr->ab[l].color = tr->lane[l].color;
                break;
            case TRE_SWAP_AB: {
                bm_lane_b tmp = tr->ab[l];
                tr->ab[l].tune = tr->lane[l].tune; tr->ab[l].decay = tr->lane[l].decay;
                tr->ab[l].tone = tr->lane[l].tone; tr->ab[l].color = tr->lane[l].color;
                tr->lane[l].tune = tmp.tune; tr->lane[l].decay = tmp.decay;
                tr->lane[l].tone = tmp.tone; tr->lane[l].color = tmp.color;
                break;
            }
            default: break;
            }
        }
        break;
    case CMD_SET_BPM: c->pat->meta.bpm_x10 = (uint16_t)k->u.i; if (!c->ext_clock) bm_seq_set_bpm(c, (uint16_t)k->u.i); break;
    case CMD_TRACK_BULK:
        if (!k->u.ptr || k->a >= BM_TRACKS) break;
        if (k->a < BM_TR_TRACKS) memcpy(&c->pat->tr[k->a], k->u.ptr, sizeof(bm_tr));
        else memcpy(&c->pat->nt[k->a - BM_TR_TRACKS], k->u.ptr, sizeof(bm_notes));
        break;
    case CMD_TRACK_CLEAR:
        if (k->a < BM_TRACKS) bm_track_clear_events(c->pat, k->a);
        break;
    case CMD_PLAY:
        if (k->a == 0) bm_seq_stop(c);
        else if (k->a == 3 && !c->playing && !c->ext_clock) { c->count = c->st.count = BM_BAR_TICKS; c->acc_q16 = c->spt_q16; }   /* con un compás de cuenta */
        else bm_seq_start(c, k->a == 2);
        break;
    case CMD_PUNCH: c->punch_req = k->a; break;
    case CMD_FILL: c->fill = k->a; break;
    case CMD_QUEUE: c->queued = (k->a == 0xFF) ? -1 : k->a; c->st.queued = k->a; c->pchain_n = 0; c->st.pchain_n = 0; break;
    case CMD_LOAD: {
        if (c->swap && c->swap(c->swap_user, c->cur_pat, k->a, c->pat) == 0) {
            c->cur_pat = k->a; c->st.pattern = k->a; bm_seq_set_bpm(c, c->pat->meta.bpm_x10);
            bm_scene_home(c);                                    /* entra con su escena A */
            bm_engines_sync(c);
            c->gen_blk = 0;
        }
        break;
    }
    case CMD_MUTE_CUE: bm_mute_cue_cmd(c, k->a); break;
    case CMD_PCHAIN: if (k->u.ptr) bm_pchain_cmd(c, (const uint8_t *)k->u.ptr, k->a); break;
    case CMD_SONG: c->song_on = k->a; c->st.song_on = k->a; c->song_pos = 0; c->song_rep = 0; break;
    case CMD_SCENE: bm_scene_cmd(c, k->a); break;
    case CMD_CHAIN: if (k->u.ptr) bm_chain_cmd(c, (const uint8_t *)k->u.ptr, k->a); break;
    case CMD_SMP_REC:
        c->smp_cap = k->u.i > 0 && (uint32_t)k->u.i < BM_SMP_ADPCM_MAX ? (uint32_t)k->u.i : BM_SMP_ADPCM_MAX;
        c->st.smp_cap = c->smp_cap;
        if (k->a == 2 && !c->smp_rec) { c->smp_armed = 1; c->st.smp_armed = 1; }
        else if (k->a == 1 && !c->smp_rec) bm_smp_rec_start(c);
        else if (k->a == 0) {
            if (c->smp_rec) bm_smp_rec_stop(c);
            c->smp_armed = 0; c->st.smp_armed = 0;
        }
        break;
    case CMD_SMP_IMPORT:                                  /* una toma que llega por la consola: queda como recién grabada */
        if (k->a == 0) {
            if (c->smp_rec) bm_smp_rec_stop(c);
            smp_voices_off(c, -1);
            c->smp_armed = 0; c->st.smp_armed = 0;
            c->smp_rec_adpcm = 0;
            c->punch_cur = c->punch_req = 0xFF;
            memset(c->mem->arena, 0, sizeof c->mem->arena);
            c->arena_busy = 1; c->st.smp_unsaved = 0;
        } else if (c->arena_busy && !c->smp_rec && k->u.i > 0) {
            c->smp_rec_adpcm = (k->a == 2) ? 1 : 0;
            uint32_t mx = c->smp_rec_adpcm ? BM_SMP_ADPCM_MAX : BM_SMP_REC_MAX;
            c->smp_rec_pos = (uint32_t)k->u.i < mx ? (uint32_t)k->u.i : mx;
            bm_smp_rec_stop(c);
            uint16_t bpm = (uint16_t)(k->b << 8 | k->c);
            bm_smp_src *m = &c->smp[0];
            if (bpm >= 400 && bpm <= 2400 && m->len) {
                m->bpm_x10 = bpm;
                uint32_t bar = (uint32_t)(m->rate ? m->rate : BM_SMP_RATE) * 2400u / bpm, bars = (m->len + bar / 2) / (bar ? bar : 1);
                m->bars = (uint8_t)(bars < 1 ? 1 : bars > 8 ? 8 : bars);
            }
        }
        break;
    case CMD_SMP_TAKES:
        if (!k->u.ptr) break;
        for (int t = 0; t < BM_TAKES; t++) {                 /* una toma que cambió de lugar: se callan sus voces */
            const bm_smp_src *n = (const bm_smp_src *)k->u.ptr + t;
            if (n->data != c->takes[t].data || n->len != c->takes[t].len) smp_voices_off(c, t);
        }
        memcpy(c->takes, k->u.ptr, sizeof c->takes);
        break;
    case CMD_SMP_SAVED:
    case CMD_SMP_DISCARD:
        if (c->smp_rec) break;
        smp_voices_off(c, BM_TAKE_NEW);
        if (k->u.ptr) c->smp[0] = *(const bm_smp_src *)k->u.ptr; else memset(&c->smp[0], 0, sizeof c->smp[0]);
        c->arena_busy = 0; c->st.smp_unsaved = 0;
        memset(c->mem->arena, 0, sizeof c->mem->arena);   /* vuelve a ser delay + punch */
        c->d_acc = c->d_prev = c->d_cur = 0;
        break;
    case CMD_BRK_LIVE:
        c->brk_live = (uint8_t)(k->a & 7);
        break;
    case CMD_PAD_KEY:
        bm_pad_key(c, k->b, k->c ? k->c : 110, k->a);
        break;
    case CMD_SMP_PREVIEW:
        bm_smp_preview(c, k->b, ((uint32_t)k->u.i & 0xFFFFu) << (k->c & 1), ((uint32_t)k->u.i >> 16) << (k->c & 1), k->a);
        break;
    case CMD_CLONE:                       /* la máquina y el sonido de un canal en otro (sin pasar por el preset) */
        if (k->a < BM_TR_TRACKS || k->a >= BM_TRACKS || k->b < BM_TR_TRACKS || k->b >= BM_TRACKS || k->a == k->b) break;
        if (bm_machine_conflict(c->pat, k->b, c->pat->trk[k->a].engine) >= 0) break;
        c->pat->trk[k->b].engine = c->pat->trk[k->a].engine;
        memcpy(c->pat->prm[k->b], c->pat->prm[k->a], BM_PRM);
        bm_engines_sync(c);
        c->st.edits++;
        break;
    case CMD_ENGINE:
        if (k->a < BM_TRACKS && bm_engine_ok(k->a, k->b) && c->pat->trk[k->a].engine != k->b
            && bm_machine_conflict(c->pat, k->a, k->b) < 0) {
            for (int i = 0; i < BM_VOICES; i++) if (c->voice[i].track == k->a) { c->voice[i].active = 0; c->voice[i].pend = 0; }
            bm_track_set_engine(c->pat, k->a, k->b);
            bm_engines_sync(c);
            if (k->a >= BM_TR_TRACKS) c->lp[k->a - BM_TR_TRACKS].mode = LOOP_OFF;
            c->st.edits++;
        }
        break;
    case CMD_MIDI_SEND:
        if (c->midi_out) {
            c->midi_out(c->midi_user, k->a);
            if (k->b != 0xFF) c->midi_out(c->midi_user, k->b);
            if (k->c != 0xFF) c->midi_out(c->midi_user, k->c);
        }
        break;
    case CMD_MASTER: c->master_target = (uint16_t)k->u.i; break;
    case CMD_DRIVE: c->drive = k->a; break;
    case CMD_MOVE: c->move = (int8_t)k->a; break;
    case CMD_SYNC: c->sync_mode = k->a; c->sync_ppqn = k->b; c->sync_lat = k->c; break;
    case CMD_CLOCK:
        c->ext_clock = k->a; c->ext_budget = 0; c->ext_seen = 0; c->st.ext_ok = 0;
        if (!k->a) bm_seq_set_bpm(c, c->pat->meta.bpm_x10);
        break;
    case CMD_MIDI: midi_byte(c, k->a); break;
    case CMD_ROLL:
        if (k->a < BM_TR_TRACKS && k->b < BM_LANES) {
            uint16_t bit = (uint16_t)(1u << k->b);
            if (k->c) {                                  /* empieza (o cambia de velocidad): la rampa, desde cero */
                if (!(c->roll[k->a].mask & bit)) c->roll[k->a].age[k->b] = 0;
                c->roll[k->a].mask |= bit; c->roll[k->a].tail_m &= (uint16_t)~bit;
            } else if (c->roll[k->a].mask & bit) {       /* soltar: sigue la cola */
                c->roll[k->a].mask &= (uint16_t)~bit;
                if (c->roll_cfg.tail) { c->roll[k->a].tail_m |= bit; c->roll[k->a].tail[k->b] = c->roll_cfg.tail; }
            }
            if (k->u.i > 0) c->roll[k->a].rate = (uint8_t)k->u.i;
        }
        break;
    case CMD_ROLL_CFG:
        c->roll_cfg.ramp = k->a; c->roll_cfg.swing = k->b; c->roll_cfg.tail = k->c;
        c->roll_cfg.ramp_len = (uint16_t)k->u.i;
        break;
    case CMD_REC: c->rec = k->a; c->rec_trk = k->b; break;
    case CMD_LOOP: bm_loop_cmd(c, k->a, k->b, k->c); break;
    case CMD_STRUM: {
        uint8_t n[4] = {(uint8_t)k->u.i, (uint8_t)(k->u.i >> 8), (uint8_t)(k->u.i >> 16), (uint8_t)(k->u.i >> 24)};
        bm_strum_cmd(c, k->a, n, k->b > 4 ? 4 : k->b, k->c);
        break;
    }
    case CMD_ARP:
        if (k->a < BM_TRACKS) {
            c->arp[k->a].on = k->b;
            if (!k->b && c->pat->trk[k->a].arp_mode == 0) {
                if (c->arp[k->a].playing) c->eng[k->a].vt->note_off(&c->eng[k->a], c->arp[k->a].cur);
                c->arp[k->a].n = 0; c->arp[k->a].playing = 0;
            }
        }
        break;
    case CMD_ALL_OFF: all_off(c); break;
    case CMD_FADE: c->fade_req = k->a; break;
    default: break;
    }
}

int bm_audio_overload(bm_ctx *c, int hard)
{
    bm_voice *worst = NULL;
    int n = 0;
    for (int i = BM_V_POOL0; i < BM_V_POOL0 + BM_V_POOL_N; i++) {
        bm_voice *v = &c->voice[i];
        if (v->pend) n++;
        if (!v->active || v->fade) continue;
        n += !v->pend;
        /* la que menos se oye, y entre una cola y una nota sostenida, la cola */
        int tail = v->stage == ENV_REL, wt = worst && worst->stage == ENV_REL;
        if (!worst || tail > wt || (tail == wt && v->env < worst->env)) worst = v;
    }
    int cap = c->pool_cap ? c->pool_cap : BM_V_POOL_N;
    if (n < cap) cap = n;                       /* el tope arranca de lo que suena ahora */
    if (cap > BM_POOL_MIN) cap--;
    else cap = BM_POOL_MIN;                     /* la carga es de otro lado (batería, FX): no se baja más */
    c->pool_cap = (uint8_t)cap;
    if (n <= cap || !worst) return 0;
    /* 0.10.1: con el promedio alto (no a punto de pasarse) solo se apagan colas: una nota sostenida
     * sigue hasta que la robe una nueva dentro del tope */
    if (!hard && worst->stage != ENV_REL) return 0;
    bm_voice_fade(worst);
    return 1;
}

void bm_audio_relief(bm_ctx *c)
{
    if (c->pool_cap && ++c->pool_cap >= BM_V_POOL_N) c->pool_cap = 0;
}

/* ticks entre dos lecturas del reloj; leído desde el otro núcleo puede ir un pelo atrás: cero */
static inline uint32_t span(uint32_t a, uint32_t b) { uint32_t d = b - a; return d >= 0x80000000u ? 0 : d; }

/* el canal t calcula [done, done + n) del chunk; midiendo, suma lo que tardó (el otro núcleo también) */
static bool track_process(bm_ctx *c, int t, uint32_t done, uint32_t n, int mide)
{
    uint32_t t0 = mide ? c->now() : 0;
    bool r = c->eng[t].vt->process(&c->eng[t], &c->pbuf[t][done], (uint16_t)n);
    if (mide) c->cost_acc[t] += span(t0, c->now());
    return r;
}

static int midiendo(const bm_ctx *c) { return c->now && c->par_auto && (c->par_n % BM_PAR_MIDE) == 0; }

/* The tracks of mask over [a, b) of the chunk, in pieces that never cross a BM_BLOCK edge and
 * piece by piece (all the tracks of a piece, then the next piece): every engine gets exactly the
 * calls it got with one core and one job per 64-frame block. tsb[k] |= the tracks that sounded in
 * mix block k. prof: this is the audio core (the profile is not shared with the other one). */
static void run_tracks(bm_ctx *c, uint8_t mask, uint32_t a, uint32_t b, int mide, uint8_t *tsb, int prof)
{
    BM_PROF_T0();
    (void)prof;
    while (a < b) {
        uint32_t k = a / BM_BLOCK, e = (k + 1u) * BM_BLOCK;
        if (e > b) e = b;
        for (int t = 0; t < BM_TRACKS; t++) {
            if (!((mask >> t) & 1u)) continue;
            if (track_process(c, t, a, e - a, mide)) tsb[k] |= (uint8_t)(1u << t);
#ifdef BM_PROF
            if (prof) BM_PROF_LAP(BM_P_T0 + t);
#endif
        }
        a = e;
    }
}

void bm_audio_par_process(bm_ctx *c, uint32_t done, uint32_t n)
{
    uint8_t tsb[BM_CHUNK / BM_BLOCK] = {0};
    run_tracks(c, c->par_mask, done, done + n, midiendo(c), tsb, 0);
    for (unsigned k = 0; k < BM_CHUNK / BM_BLOCK; k++) c->par_tsb[k] = tsb[k];
}

uint8_t bm_audio_par_pick(const uint32_t cost[BM_TRACKS], uint32_t over, uint8_t cur)
{
    uint32_t best = 0xFFFFFFFFu, now_load = 0xFFFFFFFFu;
    uint8_t bm = cur;
    for (unsigned m = 0; m < (1u << BM_TRACKS); m++) {
        uint32_t l0 = over, l1 = 0;
        for (int t = 0; t < BM_TRACKS; t++) { if ((m >> t) & 1) l1 += cost[t]; else l0 += cost[t]; }
        uint32_t mx = l0 > l1 ? l0 : l1;
        if (m == cur) now_load = mx;
        if (mx < best) { best = mx; bm = (uint8_t)m; }
    }
    /* cambiar solo si mejora de verdad: un canal que va y viene entre núcleos no gana nada */
    return (uint64_t)best * 10u < (uint64_t)now_load * 8u ? bm : cur;
}

/* fin de un render medido: costos que suben de golpe y bajan 1/16 por medición; cada
 * BM_PAR_ELIGE renders, el reparto (antes de calcular nada: los dos núcleos están quietos) */
static void par_balance(bm_ctx *c)
{
    for (int t = 0; t < BM_TRACKS; t++) {
        uint32_t a = c->cost_acc[t], k = c->cost[t] - (c->cost[t] >> 4);
        c->cost[t] = a > k ? a : k;
        c->cost_acc[t] = 0;
    }
    uint32_t k = c->cost_over - (c->cost_over >> 4);
    c->cost_over = c->over_acc > k ? c->over_acc : k;
    c->over_acc = 0;
}

/* Mix every block of the chunk that ends at or before `upto` and is not mixed yet (`*mixed`
 * blocks are). A sequencer step at frame p of the chunk runs after the blocks that end at or
 * before p are mixed and before the rest: the same order as when each 64-frame block was
 * computed and mixed in turn (a step on a block edge runs after the mix of the block before). */
static void mix_upto(bm_ctx *c, int32_t *out, const uint8_t *tsb, uint32_t *mixed, uint32_t upto, uint32_t len, int mide)
{
    BM_PROF_T0();
    for (;;) {
        uint32_t s0 = *mixed * BM_BLOCK, n = len - s0;
        if (s0 >= len) return;
        if (n > BM_BLOCK) n = BM_BLOCK;
        if (s0 + n > upto) return;
        c->tact = tsb[*mixed];
        for (int t = 0; t < BM_TRACKS; t++) c->tbuf[t] = &c->pbuf[t][s0];
        uint32_t m0 = mide ? c->now() : 0;
        bm_dsp_mix(c, out + s0 * 2u * BM_OVERSAMPLE, n);
        if (mide) c->over_acc += span(m0, c->now());
        BM_PROF_LAP(BM_P_MIX);
        c->sc_trig_at = -1;              /* the next block starts without a kick */
        (*mixed)++;
    }
}

void bm_audio_render(bm_ctx *c, int32_t *out, uint32_t out_frames)
{
    bm_cmd k;
    int guard = 0;
    c->par_n++;
    if (c->par_auto && c->par_on && (c->par_n % BM_PAR_ELIGE) == 0)
        c->par_mask = bm_audio_par_pick(c->cost, c->cost_over, c->par_mask);
    int mide = midiendo(c);
    uint32_t o0 = mide ? c->now() : 0;
    BM_PROF_T0();
    /* live notes (and strums) start at frame 0 of the first block: a kick played from the keys
     * triggers the sidechain duck like a sequenced one (before, the block reset it afterwards) */
    c->blk_off = 0;
    while (guard++ < BM_CMDQ_LEN && bm_cmd_pop(c->cmdq, &k)) apply(c, &k);
    BM_PROF_LAP(BM_P_CMD);

    uint32_t n_eng = out_frames / BM_OVERSAMPLE;
    bm_seq_strum_block(c, n_eng);
    BM_PROF_LAP(BM_P_SEQ);
    if (mide) c->over_acc += span(o0, c->now());
    while (n_eng) {
        uint32_t len = n_eng < BM_CHUNK ? n_eng : BM_CHUNK;
        for (int t = 0; t < BM_TRACKS; t++)            /* only the rows the engines wrote */
            if ((c->pdirty | c->par_quar) & (1u << t)) memset(c->pbuf[t], 0, sizeof c->pbuf[t]);
        c->pdirty = c->par_quar;                       /* a row the other core may still write: clear it again */
        uint8_t tsb[BM_CHUNK / BM_BLOCK] = {0};
        uint32_t done = 0, mixed = 0;     /* sc_trig_at: -1 after each mix (mix_upto) and at init */
        while (done < len) {
            bool can_tick = !c->ext_clock || c->ext_budget > 0;
            if (can_tick && c->acc_q16 >= c->spt_q16) {
                mix_upto(c, out, tsb, &mixed, done, len, mide);
                c->acc_q16 -= c->spt_q16;
                if (c->ext_clock) c->ext_budget--;
                c->blk_off = (uint16_t)(done % BM_BLOCK);
                BM_PROF_RESTART();
                uint32_t s0 = mide ? c->now() : 0;
                bm_seq_tick(c);
                if (mide) c->over_acc += span(s0, c->now());
                BM_PROF_LAP(BM_P_SEQ);
                continue;
            }
            uint32_t k2 = len - done;
            if (can_tick) {
                uint32_t until = (c->spt_q16 - c->acc_q16 + 65535u) >> 16;
                if (until < 1) until = 1;
                if (until < k2) k2 = until;
            }
            int par = c->par_on && c->par_mask && c->par_go && c->par_wait;
            uint8_t mine = (uint8_t)((par ? ~c->par_mask : 0x3Fu) & ~c->par_quar & 0x3Fu);
            if (par) c->par_go(c->par_user, done, k2);            /* los canales de par_mask, en el otro núcleo */
            run_tracks(c, mine, done, done + k2, mide, tsb, 1);
            if (par) {
                if (c->par_wait(c->par_user) == 0) {
                    for (unsigned b = 0; b < BM_CHUNK / BM_BLOCK; b++) tsb[b] |= c->par_tsb[b];
                } else {
                    /* the other core did not answer: its tracks stay out (silent) until the
                     * platform sees it idle; no waiting here */
                    c->par_quar |= c->par_mask;
                    c->par_on = 0;
                }
                if (c->par_defer) {                                  /* voces que cambiaron de núcleo */
                    c->par_defer = 0;
                    for (int i = 0; i < BM_VOICES; i++) {
                        bm_voice *v = &c->voice[i];
                        if (!v->pend || v->active) continue;
                        v->pend = 0;
                        bm_engine *e = &c->eng[v->pend_track];
                        e->vt->voice_start(e, v, v->pend_note, v->pend_vel, v->pend_lk, v->pend_legato);
                    }
                }
            }
            c->acc_q16 += k2 << 16;
            if (!can_tick && c->acc_q16 > c->spt_q16) c->acc_q16 = c->spt_q16;   /* externo: espera el próximo pulso */
            c->sample_clock += k2;
            done += k2;
        }
        for (unsigned b = 0; b < BM_CHUNK / BM_BLOCK; b++) c->pdirty |= tsb[b];
        mix_upto(c, out, tsb, &mixed, len, len, mide);
        out += len * 2u * BM_OVERSAMPLE;
        n_eng -= len;
    }
    if (mide) par_balance(c);
}
