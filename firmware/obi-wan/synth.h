/* OBI-WAN -- clean-room analog polyphonic voice engine.
 *
 * No code from OB-Xd, OB-Xf or any other synth has been copied.  The control
 * names follow the familiar OB panel language, but the DSP is original C
 * written for the VIBE FM SDK: band-limited oscillators, two ADSRs, a
 * two-/four-pole multimode SVF, three-way unison, ring/cross modulation,
 * oscillator sync and deterministic per-voice stereo variation.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef OB_X_VIBE_SYNTH_H
#define OB_X_VIBE_SYNTH_H

#include "vibe.h"

#define OB_VOICES 12
#define OB_UNISON_MAX 3

typedef struct {
  /* oscillators */
  float osc1_wave, osc1_coarse, osc1_fine;
  float osc2_wave, osc2_coarse, osc2_fine;
  float osc_mix, detune, unison, sync, crossmod, noise;
  /* filter */
  float vcf_cutoff, vcf_reso, vcf_env, vcf_keytrack, vcf_type, vcf_slope;
  /* envelopes */
  float amp_attack, amp_decay, amp_sustain, amp_release;
  float env_attack, env_decay, env_sustain, env_release;
  /* modulation / feel */
  float lfo_wave, lfo_rate, lfo_depth, lfo_dest;
  float glide, bend, vel_amp, vel_vcf, vibrato, spread;
  /* global */
  float volume;
} ob_synth_ctrl;

void ob_synth_init(float sample_rate);
void ob_synth_note_on(int note, float vel);
void ob_synth_note_off(int note);
void ob_synth_all_notes_off(void);
void ob_synth_process(const ob_synth_ctrl *c, float *l, float *r, int frames);
int  ob_synth_active(void);

#endif /* OB_X_VIBE_SYNTH_H */
