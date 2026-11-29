/* OBI-WAN -- a clean-room OB-style analog polysynth for VIBE FM.
 *
 * 80 original curated patches, six pages, a cinematic dark display, a custom
 * Editor page and the bar-fly-derived FX rack.  The firmware is complete on
 * its own; the Editor page is an extra.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "vibe.h"
#include "vibe_gfx.h"
#include "vibe_dsp.h"
#include "synth.h"
#include "fx.h"
#include "patches.generated.h"

VIBE_PARALLEL_AUDIO;

#define P_PATCH P_COUNT
#define P_TOTAL (P_COUNT + 1)

static vibe_param PARAMS[P_TOTAL];
static const char *GROUPS[P_TOTAL];
static float ui_vals[P_TOTAL];

static const int BASE_OSC = 0, N_OSC = 12;
static const int N_VCF = 6;
static const int BASE_ENV = 18, N_ENV = 8;
static const int BASE_LFO = 26, N_LFO = 10;
static const int BASE_FX = 36, N_FX = 32;

#define PAGE_SOUND 0
#define PAGE_ENV   1
#define PAGE_LFO   2
#define PAGE_FX    3
#define PAGE_BANK  4
#define PAGE_HELP  5
#define PAGE_COUNT 6

static int page = PAGE_SOUND;
static int slot_off[PAGE_COUNT];
static int bank_page;
static int help;
static int applying;
static int status_tick;

/* ---- cross-flow handover: notes, bend, panic -------------------------------- */
#define QN 64
static struct { uint8_t note, vel; } q[QN];
static volatile uint32_t qw, qr;
static volatile int32_t bend_milli;
static volatile uint32_t panic_req, panic_done;

static void post_note(int note, int vel)
{
  uint32_t w = qw;
  if (w - qr >= QN) return;
  if (note < 0) note = 0; if (note > 127) note = 127;
  if (vel < 0) vel = 0; if (vel > 127) vel = 127;
  q[w % QN].note = (uint8_t)note;
  q[w % QN].vel = (uint8_t)vel;
  VIBE_RELEASE();
  qw = w + 1;
}

/* ---- state ------------------------------------------------------------------ */
#define STATE_MAGIC 0x4F425832u  /* OBX2 */
typedef struct {
  uint32_t magic;
  int32_t patch;
  int32_t val[P_COUNT];
} ob_state;

static void write_param(int id, float v)
{
  const vibe_param *d;
  int k;
  if (id < 0 || id >= P_TOTAL) return;
  d = &PARAMS[id];
  v = vd_clamp(v, d->min, d->max);
  if (d->steps > 1) {
    k = (int)(v + 0.5f);
    if (k < 0) k = 0;
    if (k >= d->steps) k = d->steps - 1;
    v = (float)k;
  }
  ui_vals[id] = v;
  vibe_param_set(id, v);
}

static void apply_patch(int patch)
{
  int i;
  if (patch < 0) patch = 0;
  if (patch >= OB_PATCH_COUNT) patch = OB_PATCH_COUNT - 1;
  applying = 1;
  for (i = 0; i < P_COUNT; i++) write_param(i, OB_PATCH_VALUES[patch][i]);
  applying = 0;
  write_param(P_PATCH, (float)patch);
}

static void set_param(int id, float v)
{
  if (id < 0 || id >= P_TOTAL) return;
  write_param(id, v);
  if (id == P_PATCH && !applying) apply_patch((int)(v + 0.5f));
}

static void save_state(void)
{
  ob_state st;
  int i;
  st.magic = STATE_MAGIC;
  st.patch = (int32_t)(ui_vals[P_PATCH] + 0.5f);
  for (i = 0; i < P_COUNT; i++) st.val[i] = (int32_t)(ui_vals[i] * 1000.0f + (ui_vals[i] < 0 ? -0.5f : 0.5f));
  vibe_store_write("obi-wan.state", &st, (int)sizeof(st));
}

static void load_state(void)
{
  ob_state st;
  int i, n = vibe_store_read("obi-wan.state", &st, (int)sizeof(st));
  if (n != (int)sizeof(st) || st.magic != STATE_MAGIC) return;
  applying = 1;
  for (i = 0; i < P_COUNT; i++) write_param(i, (float)st.val[i] * 0.001f);
  {
    int patch = (int)st.patch;
    if (patch < 0) patch = 0; if (patch >= OB_PATCH_COUNT) patch = OB_PATCH_COUNT - 1;
    write_param(P_PATCH, (float)patch);
  }
  applying = 0;
}

/* ---- FX amount bridge: the rack expects x1000 ints -------------------------- */
static int qi(float v) { return (int)(vd_clamp(v, -1000.0f, 1000.0f) * 1000.0f); }
static int hz100(float v) { return (int)(vd_clamp(0.1f + v * 5.0f, 0.1f, 8.0f) * 1000.0f); }

static void fill_fx_amounts(int *a)
{
  float comp, wah, wahmix, rot, ms;
  int i;
  for (i = 0; i < FX_COUNT; i++) a[i] = 0;
  a[FX_SAT_TYPE] = qi(vibe_param_get(P_FX_SAT_TYPE));
  a[FX_DRIVE] = qi(vibe_param_get(P_FX_DRIVE));
  comp = vibe_param_get(P_FX_COMP);
  a[FX_COMP_ON] = comp > 0.01f ? 1000 : 0;
  a[FX_COMP_AMT] = qi(comp);
  a[FX_EQ_BASS] = qi((vibe_param_get(P_FX_EQ_LOW) - 0.5f) * 24.0f);
  a[FX_EQ_MID] = qi((vibe_param_get(P_FX_EQ_MID) - 0.5f) * 24.0f);
  a[FX_EQ_TREBLE] = qi((vibe_param_get(P_FX_EQ_HIGH) - 0.5f) * 24.0f);
  a[FX_TONE] = qi(vibe_param_get(P_FX_TONE));
  a[FX_PHASER_MIX] = qi(vibe_param_get(P_FX_PHASER) * 0.7f);
  a[FX_PHASER_RATE] = hz100(vibe_param_get(P_FX_PHASER_RATE));
  a[FX_PHASER_DEPTH] = 700;
  a[FX_CHORUS_MIX] = qi(vibe_param_get(P_FX_CHORUS) * 0.8f);
  a[FX_CHORUS_RATE] = hz100(vibe_param_get(P_FX_CHORUS_RATE) * 0.6f);
  a[FX_CHORUS_DEPTH] = qi(vibe_param_get(P_FX_CHORUS_DEPTH));
  a[FX_TREM_DEPTH] = qi(vibe_param_get(P_FX_TREM_DEPTH));
  a[FX_TREM_RATE] = hz100(vibe_param_get(P_FX_TREM_RATE));
  a[FX_TREM_SHAPE] = 0;
  a[FX_PAN_DEPTH] = qi(vibe_param_get(P_FX_PAN_DEPTH));
  a[FX_PAN_RATE] = hz100(vibe_param_get(P_FX_TREM_RATE) * 0.8f);
  rot = vibe_param_get(P_FX_ROTARY_ON);
  a[FX_ROTARY_ON] = rot > 0.5f ? 1000 : 0;
  a[FX_ROTARY_SPEED] = (int)((vibe_param_get(P_FX_ROTARY_SPEED) > 0.5f ? 2.0f : 1.0f) * 1000.0f);
  a[FX_ROTARY_DEPTH] = qi(vibe_param_get(P_FX_ROTARY_DEPTH));
  a[FX_ROTARY_DRIVE] = qi(vibe_param_get(P_FX_DRIVE) * 0.5f);
  a[FX_ROTARY_BALANCE] = 500;
  a[FX_DELAY_TYPE] = (int)(vibe_param_get(P_FX_DELAY_TYPE) + 0.5f) * 1000;
  a[FX_DELAY_MIX] = qi(vibe_param_get(P_FX_DELAY_MIX));
  ms = 90.0f + vibe_param_get(P_FX_DELAY_MS) * 900.0f;
  a[FX_DELAY_MS] = (int)(ms * 1000.0f);
  a[FX_DELAY_FB] = qi(vibe_param_get(P_FX_DELAY_FB));
  a[FX_REVERB_TYPE] = (int)(vibe_param_get(P_FX_REVERB_TYPE) + 0.5f) * 1000;
  a[FX_REVERB_MIX] = qi(vibe_param_get(P_FX_REVERB_MIX));
  a[FX_REVERB_DECAY] = qi(vibe_param_get(P_FX_REVERB_DECAY));
  a[FX_REVERB_DAMP] = 450;
  a[FX_CRUSH_MIX] = qi(vibe_param_get(P_FX_CRUSH));
  a[FX_CRUSH_BITS] = 8000;
  a[FX_CRUSH_RATE] = 24000;
  a[FX_TONE] = qi(vibe_param_get(P_FX_TONE));
  wah = vibe_param_get(P_FX_WAH_MODE);
  wahmix = vibe_param_get(P_FX_WAH_DEPTH) * vibe_param_get(P_FX_WAH_MIX);
  if (wah > 0.5f) a[FX_WAH_MIX] = qi(wahmix > 0.0f ? wahmix : vibe_param_get(P_FX_WAH_DEPTH) * 0.5f);
  a[FX_WAH_DEPTH] = qi(vibe_param_get(P_FX_WAH_DEPTH));
  a[FX_MASTER] = qi(vibe_param_get(P_FX_MASTER));
}

/* ---- display helpers -------------------------------------------------------- */
#define C_BG      0x0B0A0Cu
#define C_PANEL   0x181318u
#define C_PANEL2  0x241A1Cu
#define C_AMBER   0xFF9F1Cu
#define C_GOLD    0xF2C14Eu
#define C_CREAM   0xFFF0D0u
#define C_MUTED   0x9A8570u
#define C_DIM     0x5C4C42u
#define C_RED     0xE04A4Au
#define C_SABER   0x46AAFFu
#define C_SABER2  0x1A4070u

static void draw_starfield(void)
{
  /* A few dim stars in the empty part of the header – a quiet Star Wars nod. */
  static const uint16_t stars[][2] = {
    { 168, 14 }, { 214, 32 }, { 260, 10 }, { 296, 38 }, { 340, 18 }, { 382, 34 }
  };
  int i;
  for (i = 0; i < (int)(sizeof(stars) / sizeof(stars[0])); i++)
    vg_rect(stars[i][0], stars[i][1], 2, 2, C_DIM);
}

static int page_base(int pg)
{
  if (pg == PAGE_SOUND) return BASE_OSC;
  if (pg == PAGE_ENV) return BASE_ENV;
  if (pg == PAGE_LFO) return BASE_LFO;
  if (pg == PAGE_FX) return BASE_FX;
  return BASE_OSC;
}
static int page_count(int pg)
{
  if (pg == PAGE_SOUND) return N_OSC + N_VCF;
  if (pg == PAGE_ENV) return N_ENV;
  if (pg == PAGE_LFO) return N_LFO;
  if (pg == PAGE_FX) return N_FX;
  return N_OSC;
}
static const char *page_name(int pg)
{
  if (pg == PAGE_SOUND) return "SOUND";
  if (pg == PAGE_ENV) return "ENV";
  if (pg == PAGE_LFO) return "LFO";
  if (pg == PAGE_FX) return "FX";
  if (pg == PAGE_BANK) return "BANK";
  return "HELP";
}
static int param_decimals(int id)
{
  if (PARAMS[id].steps > 1) return 0;
  if (id == P_OSC1_COARSE || id == P_OSC2_COARSE || id == P_OSC1_FINE || id == P_OSC2_FINE ||
      id == P_BEND_RANGE || id == P_UNISON) return 0;
  return 2;
}
static void value_text(int id, char *buf)
{
  float v = ui_vals[id];
  if (PARAMS[id].steps > 1 && PARAMS[id].choices) {
    int k = (int)(v + 0.5f);
    if (k < 0) k = 0; if (k >= PARAMS[id].steps) k = PARAMS[id].steps - 1;
    vg_itoa(k, buf);
  } else {
    vg_ftoa(v, param_decimals(id), buf);
  }
}

static void draw_param(int param, int y)
{
  char buf[24];
  float v = ui_vals[param], t;
  const vibe_param *d = &PARAMS[param];
  int w;
  vg_text(d->name, 18, y + 6, VG_SMALL, C_MUTED, 0);
  vg_rect(170, y + 7, 226, 9, C_PANEL2);
  t = (v - d->min) / (d->max - d->min);
  t = vd_clamp(t, 0.0f, 1.0f);
  vg_rect(170, y + 7, (int)(226.0f * t), 9, C_AMBER);
  if (d->choices && d->steps > 1) {
    int k = (int)(v + 0.5f);
    if (k < 0) k = 0; if (k >= d->steps) k = d->steps - 1;
    vg_text(d->choices[k], 462, y + 4, VG_BOLD, C_CREAM, VG_RIGHT);
  } else {
    value_text(param, buf);
    vg_text(buf, 462, y + 4, VG_BIG, C_CREAM, VG_RIGHT);
  }
  w = (int)(226.0f * t);
  if (w < 1) w = 1;
  vf_value(param, 12, y, 456, 42, &ui_vals[param], d->min, d->max,
           d->steps > 1 ? 1.0f : (d->max - d->min) / 100.0f);
}

static void draw_param_page(int pg)
{
  int i, p, base = page_base(pg), cnt = page_count(pg);
  int maxoff = cnt - 4; if (maxoff < 0) maxoff = 0;
  if (slot_off[pg] > maxoff) slot_off[pg] = maxoff;
  for (i = 0; i < 4; i++) {
    p = base + slot_off[pg] + i;
    if (p < base + cnt) draw_param(p, 78 + i * 48);
    else {
      vg_text("--", 18, 84 + i * 48, VG_SMALL, C_DIM, 0);
    }
  }
  {
    char buf[32];
    vg_itoa(slot_off[pg] / 4 + 1, buf);
    vg_text("BANK", 18, 272, VG_SMALL, C_DIM, 0);
    vg_text(buf, 70, 272, VG_SMALL, C_GOLD, 0);
    vg_itoa((maxoff / 4) + 1, buf);
    vg_text(buf, 106, 272, VG_SMALL, C_DIM, 0);
  }
}

static void append_text(char *dst, const char *src)
{
  while (*src) *dst++ = *src++;
  *dst = 0;
}

static void bank_label(char *dst, int pg)
{
  char num[16], label[32];
  int lo = pg * OB_BANK_SLOTS + 1;
  int hi = (pg + 1) * OB_BANK_SLOTS;
  if (hi > OB_PATCH_COUNT) hi = OB_PATCH_COUNT;
  label[0] = 0;
  append_text(label, "BANK ");
  num[0] = (char)('A' + pg); num[1] = 0;
  append_text(label, num);
  append_text(label, " · ");
  vg_itoa(lo, num); append_text(label, num);
  append_text(label, "-");
  vg_itoa(hi, num); append_text(label, num);
  append_text(dst, label);
}

static void draw_bank_page(void)
{
  int i, x, y, base;
  char buf[16], label[32];
  if (bank_page < 0) bank_page = 0;
  if (bank_page >= OB_BANK_PAGES) bank_page = OB_BANK_PAGES - 1;
  base = bank_page * OB_BANK_SLOTS;
  for (i = 0; i < OB_BANK_SLOTS; i++) {
    int p = base + i;
    int sel;
    if (p >= OB_PATCH_COUNT) break;
    sel = (int)(ui_vals[P_PATCH] + 0.5f) == p;
    x = 12 + (i % 8) * 58;
    y = 70 + (i / 8) * 50;
    vg_round(x, y, 54, 42, 5, sel ? C_AMBER : C_PANEL2);
    vg_itoa(p + 1, buf);
    vg_text(buf, x + 4, y + 3, VG_SMALL, sel ? C_BG : C_DIM, 0);
    {
      const char *nm = OB_PATCH_NAMES[p];
      int n = 0;
      while (nm[n] && n < 8) n++;
      char shortname[9];
      for (int j = 0; j < n; j++) shortname[j] = nm[j];
      shortname[n] = 0;
      vg_text(shortname, x + 4, y + 20, VG_SMALL, sel ? C_BG : C_CREAM, 0);
    }
    vf_button(200 + p, x, y, 54, 42);
  }
  bank_label(label, bank_page);
  vg_text(label, 470, 270, VG_SMALL, C_MUTED, VG_RIGHT);
}

static void draw_soft_keys(void)
{
  static const char *const labels[] = { "< PATCH", "PATCH >", "RANDOM", "INIT", "BANK >", "PANIC" };
  int i;
  for (i = 0; i < 6; i++) vg_text(labels[i], 10 + i * 78, 292, VG_SMALL, C_MUTED, 0);
}

static const char *const HELP_ROWS[] = {
  "KEYS / MIDI / DAW", "play the 12-voice OB-style engine",
  "ENCODER 1-4", "edit the four values shown",
  "ENCODER A / B", "step through this page's values",
  "DATA", "select the next patch", "ENTER held", "FOCUS: walk every control",
  "PADS 1-16", "select patches on this bank page",
  "F1 / F2", "previous / next patch",
  "F3 / F4", "random / initialise patch",
  "F5", "cycle bank pages A-E",
  "F6", "panic: all notes off",
  "K1-K5", "SOUND / ENV / LFO / FX / BANK",
  "K6", "this overview", "HOME", "this overview", "RETURN", "back to SOUND",
};

static int same_text(const char *a, const char *b)
{
  if (!a || !b) return 0;
  while (*a && *b) { if (*a != *b) return 0; a++; b++; }
  return *a == *b;
}

static int cat_code(const char *c)
{
  if (!c) return 0;
  if (same_text(c, "BASS")) return 0;
  if (same_text(c, "BRASS")) return 1;
  if (same_text(c, "PAD")) return 2;
  if (same_text(c, "LEAD")) return 3;
  if (same_text(c, "KEYS")) return 4;
  if (same_text(c, "STRING")) return 5;
  return 6;
}

void vibe_on_init(float sample_rate)
{
  int i;
  for (i = 0; i < P_COUNT; i++) {
    PARAMS[i] = OBI_WAN_PARAMS[i];
    GROUPS[i] = OBI_WAN_GROUPS[i];
    ui_vals[i] = OB_DEFAULTS[i];
  }
  PARAMS[P_PATCH].id = "patch";
  PARAMS[P_PATCH].name = "Patch";
  PARAMS[P_PATCH].min = 0.0f;
  PARAMS[P_PATCH].max = (float)(OB_PATCH_COUNT - 1);
  PARAMS[P_PATCH].def = 0.0f;
  PARAMS[P_PATCH].unit = "";
  PARAMS[P_PATCH].steps = OB_PATCH_COUNT;
  PARAMS[P_PATCH].choices = OB_PATCH_NAMES;
  GROUPS[P_PATCH] = "F · BANK";
  ui_vals[P_PATCH] = 0.0f;

  vibe_notes(VIBE_NOTES);
  vibe_params(PARAMS, P_TOTAL);
  vibe_param_groups(GROUPS);
  {
    static const vibe_card CARDS[] = {
      { "OSCILLATORS", 4, "Two oscillators, unison, sync and ring modulation" },
      { "FILTER", 4, "Multimode two- / four-pole state-variable filter" },
      { "ENVELOPES", 4, "Independent amp and contour ADSRs" },
      { "LFO / MOD", 4, "LFO, glide, velocity and per-voice spread" },
      { "FX RACK", 6, "Saturation, EQ, wah, chorus, phaser, rotary, echo and reverb" },
      { "BANK", 6, "80 original factory patches with FX scenes" },
    };
    vibe_editor_cards(CARDS, (int)(sizeof(CARDS) / sizeof(CARDS[0])));
  }
  vibe_editor_accent(0xFF9F1C);
  vibe_editor_tab_color("A", 0xFF9F1C);
  vibe_editor_tab_color("B", 0xF2C14E);
  vibe_editor_tab_color("C", 0xE0563C);
  vibe_editor_tab_color("D", 0x46B6FF);
  vibe_editor_tab_color("E", 0xB987FF);
  vibe_editor_tab_color("F", 0x8FA44B);
  for (i = 0; i < P_COUNT; i++) {
    if (PARAMS[i].steps == 2) vibe_editor_control(i, VIBE_CTL_TOGGLE);
    else if (PARAMS[i].steps > 2 && PARAMS[i].choices) vibe_editor_control(i, VIBE_CTL_MENU);
    else if (PARAMS[i].min < 0.0f && PARAMS[i].max > 0.0f) vibe_editor_control(i, VIBE_CTL_BIPOLAR);
  }
  vibe_editor_control(P_PATCH, VIBE_CTL_MENU);
  vibe_param_help(P_VCF_CUTOFF, "Filter cutoff. OB-style 2- or 4-pole, with contour and key tracking.");
  vibe_param_help(P_VCF_ENV, "How far the contour envelope opens the filter.");
  vibe_param_help(P_UNISON, "One, two or three detuned voices per note.");
  vibe_param_help(P_FX_SAT_TYPE, "Output colour: off, solid-state or tube saturation.");

  vibe_label(VB_F1, "< PATCH");
  vibe_label(VB_F2, "PATCH >");
  vibe_label(VB_F3, "RANDOM");
  vibe_label(VB_F4, "INIT");
  vibe_label(VB_F5, "BANK >");
  vibe_label(VB_F6, "PANIC");
  vibe_label(VB_K1, "SOUND");
  vibe_label(VB_K2, "ENV");
  vibe_label(VB_K3, "LFO");
  vibe_label(VB_K4, "FX");
  vibe_label(VB_K5, "BANK");
  vibe_label(VB_K6, "HELP");

  ob_synth_init(sample_rate);
  fx_init(sample_rate);
  apply_patch(0);
  load_state();
  vf_mode(VF_ON_HOLD);
  vf_shift_walk(1);
  vf_clicks(1);
}

void vibe_on_event(const vibe_event *e)
{
  int id, r = vf_event(e, &id);
  int p, d;

  if (r == VF_CHANGED) { if (id >= 0 && id < P_COUNT) set_param(id, ui_vals[id]); return; }
  if (r == VF_PRESS) {
    if (id >= 200 && id < 200 + OB_PATCH_COUNT) set_param(P_PATCH, (float)(id - 200));
    else if (id >= 300 && id < 306) { page = id - 300; help = 0; }
    else if (id >= 400 && id < 406) {
      if (id == 400) set_param(P_PATCH, ui_vals[P_PATCH] - 1.0f);
      if (id == 401) set_param(P_PATCH, ui_vals[P_PATCH] + 1.0f);
      if (id == 402) set_param(P_PATCH, (float)(vd_rand() % OB_PATCH_COUNT));
      if (id == 403) { applying = 1; for (d = 0; d < P_COUNT; d++) write_param(d, OB_DEFAULTS[d]); applying = 0; }
      if (id == 404) { bank_page = (bank_page + 1) % OB_BANK_PAGES; }
      if (id == 405) { panic_req++; }
    }
    return;
  }
  if (r != VF_NO) return;
  if (!e) return;

  if (e->type == VIBE_EV_NOTE) {
    post_note((int)e->id, e->down ? (int)(e->value * 127.0f + 0.5f) : 0);
    return;
  }
  if (e->type == VIBE_EV_MIDI) {
    int st = e->midi[0] & 0xF0;
    if (st == 0xE0) {
      int v = (int)e->midi[1] | ((int)e->midi[2] << 7);
      float range = vibe_param_get(P_BEND_RANGE);
      bend_milli = (int32_t)(((float)(v - 8192) / 8192.0f) * range * 1000.0f);
    } else if (st == 0x90 && e->midi[2] > 0) {
      post_note(e->midi[1], e->midi[2]);
    } else if (st == 0x80 || st == 0x90) {
      post_note(e->midi[1], 0);
    } else if (e->midi[0] == 0xB0 && e->midi[1] == 123) {
      panic_req++;
    }
    return;
  }
  if (e->type == VIBE_EV_PAD) {
    int p;
    if (!e->down) return;
    if (bank_page < 0) bank_page = 0;
    if (bank_page >= OB_BANK_PAGES) bank_page = OB_BANK_PAGES - 1;
    p = bank_page * OB_BANK_SLOTS + (int)e->id;
    if (p >= 0 && p < OB_PATCH_COUNT) set_param(P_PATCH, (float)p);
    return;
  }
  if (e->type == VIBE_EV_PARAM) {
    p = (int)e->id;
    if (p < 0 || p > P_COUNT) return;
    ui_vals[p] = e->value;
    if (p == P_PATCH) apply_patch((int)(e->value + 0.5f));
    return;
  }
  if (e->type == VIBE_EV_EDITOR_DATA) {
    const uint8_t *d8 = vibe_editor_data();
    if (e->value >= 2 && d8 && d8[0] == 0x50) {
      p = (int)d8[1];
      if (p >= 0 && p < OB_PATCH_COUNT) {
        bank_page = p / OB_BANK_SLOTS;
        set_param(P_PATCH, (float)p);
      }
    }
    return;
  }
  if (e->type == VIBE_EV_SAVE) { save_state(); return; }
  if (e->type == VIBE_EV_BUTTON && e->down) {
    switch ((int)e->id) {
      case VB_HOME: help = !help; return;
      case VB_RETURN: help = 0; page = PAGE_SOUND; return;
      case VB_F1: set_param(P_PATCH, ui_vals[P_PATCH] - 1.0f); return;
      case VB_F2: set_param(P_PATCH, ui_vals[P_PATCH] + 1.0f); return;
      case VB_F3: set_param(P_PATCH, (float)(vd_rand() % OB_PATCH_COUNT)); return;
      case VB_F4:
        applying = 1;
        for (d = 0; d < P_COUNT; d++) write_param(d, OB_DEFAULTS[d]);
        applying = 0;
        return;
      case VB_F5: bank_page = (bank_page + 1) % OB_BANK_PAGES; return;
      case VB_F6: panic_req++; return;
      case VB_K1: page = PAGE_SOUND; help = 0; return;
      case VB_K2: page = PAGE_ENV; help = 0; return;
      case VB_K3: page = PAGE_LFO; help = 0; return;
      case VB_K4: page = PAGE_FX; help = 0; return;
      case VB_K5: page = PAGE_BANK; help = 0; return;
      case VB_K6: page = PAGE_HELP; help = 1; return;
      default: return;
    }
  }
  if (e->type == VIBE_EV_ENCODER) {
    float step;
    if (e->id == VE_DATA) {
      if (!vf_active()) set_param(P_PATCH, ui_vals[P_PATCH] + e->value);
      return;
    }
    if (e->id == VE_A || e->id == VE_B) {
      int cnt = page_count(page), off = slot_off[page] + (e->id == VE_A ? -4 : 4);
      int maxoff = cnt - 4; if (maxoff < 0) maxoff = 0;
      if (off < 0) off = 0; if (off > maxoff) off = maxoff;
      slot_off[page] = off;
      return;
    }
    if (e->id <= VE_4 && page != PAGE_BANK && page != PAGE_HELP) {
      p = page_base(page) + slot_off[page] + (int)e->id;
      if (p >= page_base(page) + page_count(page)) return;
      step = PARAMS[p].steps > 1 ? 1.0f : (PARAMS[p].max - PARAMS[p].min) / 100.0f;
      set_param(p, ui_vals[p] + e->value * step);
    }
  }
}

static float block_l[VIBE_MAX_BLOCK], block_r[VIBE_MAX_BLOCK];
static int fxv[FX_COUNT];

void vibe_on_audio(const float *in, float *out_l, float *out_r, int frames)
{
  uint32_t w = qw, pr = panic_req;
  int i;
  ob_synth_ctrl c;
  (void)in;
  if (frames > VIBE_MAX_BLOCK) frames = VIBE_MAX_BLOCK;
  VIBE_ACQUIRE();
  if (pr != panic_done) { ob_synth_all_notes_off(); panic_done = pr; }
  for (uint32_t k = qr; k != w; k++) {
    int note = q[k % QN].note;
    int vel = q[k % QN].vel;
    if (vel > 0) ob_synth_note_on(note, (float)vel * (1.0f / 127.0f));
    else ob_synth_note_off(note);
  }
  VIBE_RELEASE();
  qr = w;

  c.osc1_wave = vibe_param_get(P_OSC1_WAVE);
  c.osc1_coarse = vibe_param_get(P_OSC1_COARSE);
  c.osc1_fine = vibe_param_get(P_OSC1_FINE);
  c.osc2_wave = vibe_param_get(P_OSC2_WAVE);
  c.osc2_coarse = vibe_param_get(P_OSC2_COARSE);
  c.osc2_fine = vibe_param_get(P_OSC2_FINE);
  c.osc_mix = vibe_param_get(P_OSC_MIX);
  c.detune = vibe_param_get(P_DETUNE);
  c.unison = vibe_param_get(P_UNISON);
  c.sync = vibe_param_get(P_SYNC);
  c.crossmod = vibe_param_get(P_CROSSMOD);
  c.noise = vibe_param_get(P_NOISE);
  c.vcf_cutoff = vibe_param_get(P_VCF_CUTOFF);
  c.vcf_reso = vibe_param_get(P_VCF_RESO);
  c.vcf_env = vibe_param_get(P_VCF_ENV);
  c.vcf_keytrack = vibe_param_get(P_VCF_KEYTRACK);
  c.vcf_type = vibe_param_get(P_VCF_TYPE);
  c.vcf_slope = vibe_param_get(P_VCF_SLOPE);
  c.amp_attack = vibe_param_get(P_AMP_ATTACK);
  c.amp_decay = vibe_param_get(P_AMP_DECAY);
  c.amp_sustain = vibe_param_get(P_AMP_SUSTAIN);
  c.amp_release = vibe_param_get(P_AMP_RELEASE);
  c.env_attack = vibe_param_get(P_ENV_ATTACK);
  c.env_decay = vibe_param_get(P_ENV_DECAY);
  c.env_sustain = vibe_param_get(P_ENV_SUSTAIN);
  c.env_release = vibe_param_get(P_ENV_RELEASE);
  c.lfo_wave = vibe_param_get(P_LFO_WAVE);
  c.lfo_rate = vibe_param_get(P_LFO_RATE);
  c.lfo_depth = vibe_param_get(P_LFO_DEPTH);
  c.lfo_dest = vibe_param_get(P_LFO_DEST);
  c.glide = vibe_param_get(P_GLIDE);
  c.bend = (float)bend_milli * 0.001f;
  c.vel_amp = vibe_param_get(P_VEL_AMP);
  c.vel_vcf = vibe_param_get(P_VEL_VCF);
  c.vibrato = vibe_param_get(P_VIBRATO);
  c.spread = vibe_param_get(P_SPREAD);
  c.volume = 0.85f;

  ob_synth_process(&c, block_l, block_r, frames);
  fill_fx_amounts(fxv);
  fx_process(block_l, block_r, frames, fxv);
  for (i = 0; i < frames; i++) {
    out_l[i] = vd_clamp(block_l[i], -1.0f, 1.0f);
    out_r[i] = vd_clamp(block_r[i], -1.0f, 1.0f);
  }
}

void vibe_on_draw(uint16_t *fb)
{
  int i, p;
  int patch = (int)(ui_vals[P_PATCH] + 0.5f);
  uint8_t msg[6];
  (void)fb;
  if (patch < 0) patch = 0; if (patch >= OB_PATCH_COUNT) patch = OB_PATCH_COUNT - 1;

  if (help) {
    vg_controls("OBI-WAN", HELP_ROWS, (int)(sizeof(HELP_ROWS) / sizeof(HELP_ROWS[0]) / 2));
    return;
  }
  vf_begin();
  vg_clear(C_BG);
  vg_rect(0, 0, 480, 52, C_PANEL);
  vg_rect(0, 50, 480, 2, C_AMBER);
  draw_starfield();
  /* A slim blue blade at the right edge of the header. */
  vg_rect(474, 7, 3, 36, C_SABER2);
  vg_rect(475, 9, 1, 32, C_SABER);
  vg_circle(475.5f, 6, 2, C_CREAM);
  vg_text("OBI-WAN", 14, 8, VG_BIG, C_GOLD, 0);
  vg_text(OB_PATCH_CATS[patch], 466, 10, VG_SMALL, C_AMBER, VG_RIGHT);
  vg_text(OB_PATCH_NAMES[patch], 466, 28, VG_BOLD, C_CREAM, VG_RIGHT);
  vg_text(page_name(page), 14, 56, VG_SMALL, C_AMBER, 0);
  for (i = 0; i < 6; i++) {
    vg_text(page_name(i), 14 + i * 76, 62, VG_SMALL,
            i == page ? C_GOLD : C_DIM, 0);
    vf_key(VB_K1 + i, 10 + i * 76, 56, 72, 18);
  }

  if (page == PAGE_BANK) draw_bank_page();
  else if (page == PAGE_HELP) {
    help = 1;
    vg_text("HELP", 18, 100, VG_BIG, C_CREAM, 0);
  } else draw_param_page(page);

  draw_soft_keys();
  for (i = 0; i < 6; i++) vf_key(VB_F1 + i, 8 + i * 78, 284, 74, 32);

  if (++status_tick % 12 == 0) {
    msg[0] = 0x4F;
    msg[1] = (uint8_t)patch;
    msg[2] = (uint8_t)cat_code(OB_PATCH_CATS[patch]);
    msg[3] = (uint8_t)ob_synth_active();
    msg[4] = (uint8_t)page;
    msg[5] = (uint8_t)bank_page;
    vibe_editor_post(msg, (int)sizeof(msg));
  }
  vf_end(C_AMBER);
  (void)p;
}
