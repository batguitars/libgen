/*
 * libgen - worst-case playback benchmark (host): time per generator tick of
 * busy tracks (all features on), to estimate the load on a sequencer.
 *
 * Copyright (c) 2026 batguitars
 * SPDX-License-Identifier: MIT
 */
#define _POSIX_C_SOURCE 199309L
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "gen.h"

#define TRACKS 16
#define TICKS  (64 * 4 * GEN_PPQN)  /* 64 bars */

static double now_ns(void)
{
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (double)ts.tv_sec * 1e9 + (double)ts.tv_nsec;
}

/* everything on: 1/64 steps, all pulses, 8-note chord, infinite tail
 * repeats at 1/64, groove, timing, early delay (lookahead), probability,
 * 16 cycles with overrides, locks on all steps, all random lanes with slew
 * and evolution */
static void busy_track(gen_track_t *t, gen_cycles_t *c, gen_locks_t *l, gen_random_t *r, int k)
{
  int i;
  gen_track_init(t);
  t->steps = 64; t->pulses = 64; t->division = GEN_DIV_1_64;
  t->num_pitches = 8;
  for(i = 0; i < 8; ++i) t->pitches[i] = (uint8_t)(48 + 3 * i + k % 3);
  t->scale = GEN_SCALE_MINOR; t->transpose = 2;
  t->style = GEN_STYLE_RAMP_UD; t->voicing = 7;
  t->repeats = GEN_REPEATS_INF; t->rep_division = GEN_DIV_1_64; t->flags = GEN_FLAG_TAIL;
  t->ramp = -3; t->pace = 20;
  t->phrase = GEN_PHRASE_SINE; t->range = 5;
  t->groove = GEN_GROOVE_FUNK; t->accent = 60; t->timing = -40; t->timing_mult = 1;
  t->delay = -20; t->probability = 30; t->prob_phase = (uint8_t)k;
  gen_track_sanitize(t);

  gen_cycles_init(c);
  c->num_cycles = 16;
  for(i = 0; i < 16; ++i) gen_cycle_set(c, (uint8_t)i, GEN_P_VELOCITY, 60 + 4 * i);
  for(i = 0; i < 16; ++i) gen_cycle_set(c, (uint8_t)i, GEN_P_TRANSPOSE, i % 5);

  gen_locks_init(l);
  for(i = 0; i < 64; ++i) gen_lock_set(l, (uint8_t)i, GEN_P_ACCENT, (i * 7) % 100 - 50);
  for(i = 0; i < 64; i += 8) gen_retrig_set(l, (uint8_t)i, 1);

  gen_random_init(r);
  gen_random_reseed(r, (uint16_t)(0x1000 + k));
  r->evolution = 50;
  for(i = 0; i < GEN_R_COUNT; ++i) {
    gen_random_set_amount(r, (uint8_t)i, (i & 1) ? 60 : -60);
    r->lane[i].slew = 50;
  }
}

int main(void)
{
  static gen_track_t t[TRACKS];
  static gen_cycles_t c[TRACKS];
  static gen_locks_t l[TRACKS];
  static gen_random_t r[TRACKS];
  static gen_state_t s[TRACKS];
  static gen_work_t w;
  gen_event_t ev[32];
  uint32_t tick;
  long events = 0;
  double worst = 0, first = 0, t0 = 0, total;
  uint32_t worst_tick = 0;
  int k;

  for(k = 0; k < TRACKS; ++k) {
    busy_track(&t[k], &c[k], &l[k], &r[k], k);
    gen_state_reset(&s[k]);
  }

  /* each tick 5 times from the same state, the fastest run counts (host
   * scheduling noise only makes runs slower) */
  total = 0;
  for(tick = 0; tick < TICKS; ++tick) {
    static gen_state_t s0[TRACKS];
    static gen_random_t r0[TRACKS];
    double best = 1e30;
    int rep, n = 0;
    memcpy(s0, s, sizeof(s));
    memcpy(r0, r, sizeof(r));
    for(rep = 0; rep < 5; ++rep) {
      double a, b;
      memcpy(s, s0, sizeof(s));
      memcpy(r, r0, sizeof(r));
      n = 0;
      a = now_ns();
      for(k = 0; k < TRACKS; ++k)
        n += gen_tick_work(&t[k], &c[k], &r[k], &l[k], &s[k], tick, ev, 32, &w);
      b = now_ns();
      if( b - a < best ) best = b - a;
    }
    events += n;
    total += best;
    if( tick == 0 ) {
      first = best; /* the start catches up the lookahead */
    } else if( best > worst ) {
      worst = best;
      worst_tick = tick;
    }
  }
  (void)t0;

  printf("%d busy tracks, %d generator ticks (64 bars), %ld notes\n", TRACKS, TICKS, events);
  printf("mean per tick, all tracks: %.2f us (%.3f us per track)\n",
         total / TICKS / 1e3, total / TICKS / TRACKS / 1e3);
  printf("first tick (start, catches up the lookahead): %.2f us\n", first / 1e3);
  printf("worst later tick, all tracks: %.2f us (tick %u)\n", worst / 1e3, (unsigned)worst_tick);
  return 0;
}
