/* OBI-WAN -- clean-room OB-style analog polyphonic engine.
 *
 * This is original C, not a port of OB-Xd / OB-Xf.  It uses only the VIBE FM
 * SDK's allocation-free DSP primitives.  Everything in this file belongs to
 * the audio flow: no host calls, no storage, no drawing, no logging.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "vibe_dsp.h"
#include "synth.h"

typedef struct {
  int note_id;
  unsigned age;
  float vel, vel_amp_scale;
  float cur_note, target_note;
  float dt1[OB_UNISON_MAX], dt2[OB_UNISON_MAX];
  float phase1[OB_UNISON_MAX], phase2[OB_UNISON_MAX];
  vd_noise noise[OB_UNISON_MAX];
  vd_env aenv, fenv;
  vd_svf f1, f2;
  vd_svf_c c1, c2;
  float pan_rand, level_rand;
  float base_hz;
} ob_voice;

static ob_voice V[OB_VOICES];
static float SR = 48000.0f;
static unsigned age_counter;
static float lfo_phase, lfo_hold;

static unsigned hash_note(int note, unsigned age)
{
  unsigned h = (unsigned)(note + 61) * 0x9E3779B9u + age * 0x85EBCA6Bu;
  h ^= h >> 13; h *= 0x85EBCA6Bu; h ^= h >> 16;
  return h;
}

static float unit(unsigned h) { return (float)(h & 0xFFFFu) * (1.0f / 65535.0f); }

static float osc_wave(int w, float ph, float dt)
{
  float p2;
  if (w == 1) {                       /* triangle */
    float d = ph - 0.5f; if (d < 0) d = -d;
    return 1.0f - 4.0f * d;
  }
  if (w == 2) {                       /* narrow pulse: difference of two saws */
    p2 = ph + 0.25f; if (p2 >= 1.0f) p2 -= 1.0f;
    return 0.7f * (vd_saw(ph, dt) - vd_saw(p2, dt));
  }
  if (w == 3) return vd_square(ph, dt);
  return vd_saw(ph, dt);               /* saw */
}

static float lfo_hold_value(void) { return lfo_hold; }

static float lfo_value(float rate, int wave)
{
  float ph = lfo_phase;
  if (wave == 1) {
    float d = ph - 0.5f; if (d < 0) d = -d;
    return 1.0f - 4.0f * d;
  }
  if (wave == 2) return ph < 0.5f ? 1.0f : -1.0f;
  if (wave == 3) return lfo_hold_value();
  return vd_sin(ph);
}

static void lfo_advance(float rate)
{
  float inc = (0.05f + 4.0f * rate * rate + rate * 2.0f) / SR;
  lfo_phase += inc;
  if (lfo_phase >= 1.0f) {
    lfo_phase -= 1.0f;
    lfo_hold = 2.0f * unit((unsigned)(vd_rand() & 0xFFFFu)) - 1.0f;
  }
}

void ob_synth_init(float sample_rate)
{
  int i, k;
  SR = sample_rate > 1000.0f ? sample_rate : 48000.0f;
  lfo_phase = 0.0f; lfo_hold = 0.0f;
  for (i = 0; i < OB_VOICES; i++) {
    V[i].note_id = -1; V[i].age = 0; V[i].vel = 0.0f;
    V[i].cur_note = 60.0f; V[i].target_note = 60.0f;
    V[i].pan_rand = 0.0f; V[i].level_rand = 0.5f; V[i].base_hz = 0.0f;
    for (k = 0; k < OB_UNISON_MAX; k++) {
      V[i].phase1[k] = unit((unsigned)(i * 31 + k * 97 + 1));
      V[i].phase2[k] = unit((unsigned)(i * 17 + k * 53 + 7));
      V[i].noise[k].s = (unsigned)(i * 7919 + k * 104729 + 12345);
      V[i].dt1[k] = V[i].dt2[k] = 0.0f;
    }
    V[i].aenv.level = 0.0f; V[i].aenv.stage = 0;
    V[i].fenv.level = 0.0f; V[i].fenv.stage = 0;
    V[i].f1.ic1 = V[i].f1.ic2 = 0.0f;
    V[i].f2.ic1 = V[i].f2.ic2 = 0.0f;
  }
}

void ob_synth_note_on(int note, float vel)
{
  int pick = 0, i, k;
  unsigned h;
  ob_voice *v;
  if (note < 0) note = 0;
  if (note > 127) note = 127;
  if (vel < 0.0f) vel = 0.0f;
  if (vel > 1.0f) vel = 1.0f;
  for (i = 0; i < OB_VOICES; i++) {
    if (V[i].aenv.stage == 0) { pick = i; break; }
    if (V[i].age < V[pick].age) pick = i;
  }
  v = &V[pick];
  h = hash_note(note, ++age_counter);
  v->note_id = note; v->age = age_counter; v->vel = vel;
  v->target_note = (float)note;
  if (v->aenv.stage == 0) v->cur_note = (float)note;
  v->vel_amp_scale = 0.25f + 0.75f * vel;
  v->pan_rand = 2.0f * unit(h) - 1.0f;
  v->level_rand = unit(h >> 8);
  v->aenv.level = 0.0f; v->fenv.level = 0.0f;
  v->aenv.stage = 0; v->fenv.stage = 0;
  v->f1.ic1 = v->f1.ic2 = 0.0f; v->f2.ic1 = v->f2.ic2 = 0.0f;
  for (k = 0; k < OB_UNISON_MAX; k++) {
    v->phase1[k] = unit(h ^ (unsigned)(k * 2654435761u));
    v->phase2[k] = unit(h ^ (unsigned)(k * 40503u + 99991u));
  }
  vd_env_gate(&v->aenv, 1);
  vd_env_gate(&v->fenv, 1);
}

void ob_synth_note_off(int note)
{
  int i;
  for (i = 0; i < OB_VOICES; i++)
    if (V[i].note_id == note && V[i].aenv.stage && V[i].aenv.stage != 3) {
      vd_env_gate(&V[i].aenv, 0);
      vd_env_gate(&V[i].fenv, 0);
    }
}

void ob_synth_all_notes_off(void)
{
  int i;
  for (i = 0; i < OB_VOICES; i++) {
    if (V[i].aenv.stage) { vd_env_gate(&V[i].aenv, 0); vd_env_gate(&V[i].fenv, 0); }
  }
}

int ob_synth_active(void)
{
  int i, n = 0;
  for (i = 0; i < OB_VOICES; i++) if (V[i].aenv.stage) n++;
  return n;
}

void ob_synth_process(const ob_synth_ctrl *c, float *l, float *r, int frames)
{
  int i, n, k, un, dest, mode, slope, w1, w2;
  float lfo_block, glide_coef, base_cut, pitch_lfo, pitch_factor;
  float lfo_rate, lfo_depth, base_pan, base_level, q, fc;
  ob_voice *v;
  vd_svf_out o;

  if (!c || !l || !r || frames <= 0) return;
  un = (int)(c->unison + 0.5f);
  if (un < 1) un = 1; if (un > OB_UNISON_MAX) un = OB_UNISON_MAX;
  dest = (int)(c->lfo_dest + 0.5f);
  mode = (int)(c->vcf_type + 0.5f);
  slope = (int)(c->vcf_slope + 0.5f);
  w1 = (int)(c->osc1_wave + 0.5f); w2 = (int)(c->osc2_wave + 0.5f);
  lfo_rate = c->lfo_rate;
  lfo_depth = c->lfo_depth;
  lfo_block = lfo_value(lfo_rate, (int)(c->lfo_wave + 0.5f));
  glide_coef = c->glide > 0.001f ? vd_coef(c->glide, SR) : 1.0f;
  base_cut = 40.0f * vd_exp2(9.0f * c->vcf_cutoff);
  pitch_lfo = 0.0f;

  for (n = 0; n < frames; n++) { l[n] = 0.0f; r[n] = 0.0f; }

  for (i = 0; i < OB_VOICES; i++) {
    v = &V[i];
    if (!v->aenv.stage) continue;
    vd_env_set(&v->aenv, c->amp_attack, c->amp_decay, c->amp_sustain, c->amp_release, SR);
    vd_env_set(&v->fenv, c->env_attack, c->env_decay, c->env_sustain, c->env_release, SR);

    v->vel_amp_scale = vd_pow(v->vel, 0.5f + 2.0f * c->vel_amp) *
                       (0.25f + 0.75f * c->vel_amp);
    if (v->vel_amp_scale > 1.0f) v->vel_amp_scale = 1.0f;

    for (k = 0; k < un; k++) {
      float det = (float)k - 0.5f * (float)(un - 1);
      float d1 = det * c->detune * 0.16f;
      float d2 = -det * c->detune * 0.16f;
      float n1 = v->cur_note + c->osc1_coarse + c->osc1_fine * 0.01f + d1;
      float n2 = v->cur_note + c->osc2_coarse + c->osc2_fine * 0.01f + d2;
      v->dt1[k] = vd_clamp(vd_mtof(n1) / SR, 0.0f, 0.49f);
      v->dt2[k] = vd_clamp(vd_mtof(n2) / SR, 0.0f, 0.49f);
    }

    base_pan = v->pan_rand * c->spread * 0.85f;
    base_level = 1.0f - v->level_rand * c->spread * 0.22f;
    if (dest == 3) base_pan = vd_clamp(base_pan + lfo_block * lfo_depth * 0.9f, -1.0f, 1.0f);

    {
      float velcut = vd_exp2(c->vel_vcf * (v->vel - 0.5f) * 1.4f);
      float key = vd_exp2(c->vcf_keytrack * (v->cur_note - 60.0f) * 0.05f);
      float envmod = vd_exp2(v->fenv.level * c->vcf_env * 4.0f);
      float lfomod = dest == 0 ? vd_exp2(lfo_block * lfo_depth * 2.0f) : 1.0f;
      fc = vd_clamp(base_cut * velcut * key * envmod * lfomod, 20.0f, SR * 0.45f);
    }
    q = 0.7f + c->vcf_reso * (slope ? 5.0f : 8.0f);
    if (q > 14.0f) q = 14.0f;
    vd_svf_set(&v->c1, fc, q, SR);
    if (slope) vd_svf_set(&v->c2, fc, q * 0.7f, SR);

    for (n = 0; n < frames; n++) {
      float amt = c->vibrato * 0.10f + (dest == 2 ? lfo_depth * 0.5f : 0.0f);
      float lv = lfo_value(lfo_rate, (int)(c->lfo_wave + 0.5f));
      float vca = dest == 1 ? (1.0f + lv * lfo_depth * 0.5f) : 1.0f;
      float env = vd_env_next(&v->aenv);
      float fenv = vd_env_next(&v->fenv);
      float mix = 0.0f, pan = base_pan;
      float gl, gr;
      if (v->aenv.stage == 0) { v->note_id = -1; break; }
      if (glide_coef < 1.0f) v->cur_note += (v->target_note - v->cur_note) * (1.0f - glide_coef);
      else v->cur_note = v->target_note;
      pitch_lfo = lv * amt + c->bend;
      pitch_factor = vd_exp2(pitch_lfo / 12.0f);
      if (dest == 3) pan = vd_clamp(pan + lv * lfo_depth * 0.9f, -1.0f, 1.0f);
      gl = vd_sqrt(0.5f * (1.0f - pan));
      gr = vd_sqrt(0.5f * (1.0f + pan));

      (void)fenv;
      for (k = 0; k < un; k++) {
        float ph1 = v->phase1[k], ph2 = v->phase2[k];
        float dt1 = v->dt1[k] * pitch_factor, dt2 = v->dt2[k] * pitch_factor;
        float o1, o2, s, nz;
        ph1 += dt1;
        while (ph1 >= 1.0f) ph1 -= 1.0f;
        ph2 += dt2;
        while (ph2 >= 1.0f) {
          ph2 -= 1.0f;
          if (c->sync > 0.5f) ph1 = 0.0f;
        }
        v->phase1[k] = ph1; v->phase2[k] = ph2;
        o1 = osc_wave(w1, ph1, dt1);
        o2 = osc_wave(w2, ph2, dt2);
        if (c->crossmod > 0.0f) o2 = o2 * (1.0f - c->crossmod + c->crossmod * o1);
        s = (1.0f - c->osc_mix) * o1 + c->osc_mix * o2;
        nz = vd_noise_next(&v->noise[k]) * c->noise * 0.5f;
        s = (s + nz) * (1.0f / (float)un);
        o = mode ? vd_svf_tick(&v->f2, &v->c2, s) : vd_svf_tick(&v->f1, &v->c1, s);
        if (slope) {
          vd_svf_out o2f = mode ? vd_svf_tick(&v->f1, &v->c1, o.hp)
                                : vd_svf_tick(&v->f2, &v->c2, o.lp);
          mix += mode ? o2f.hp : o2f.lp;
        } else {
          mix += mode ? o.hp : o.lp;
        }
      }
      mix *= env * v->vel_amp_scale * base_level * vca * 0.22f;
      l[n] += mix * gl;
      r[n] += mix * gr;
      lfo_advance(lfo_rate);
    }
  }

  for (n = 0; n < frames; n++) {
    l[n] = vd_tanh(l[n] * c->volume);
    r[n] = vd_tanh(r[n] * c->volume);
  }
}
