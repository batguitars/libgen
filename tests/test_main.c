/*
 * libgen host tests
 *
 * Copyright (c) 2026 batguitars
 * SPDX-License-Identifier: MIT
 */

#include <stdio.h>
#include <string.h>
#include "gen.h"

static int failures;
static int checks;

#define CHECK(cond) do { \
    ++checks; \
    if( !(cond) ) { \
      ++failures; \
      printf("%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
    } \
  } while(0)

#define CHECK_EQ(a, b) do { \
    long long va_ = (long long)(a), vb_ = (long long)(b); \
    ++checks; \
    if( va_ != vb_ ) { \
      ++failures; \
      printf("%s:%d: CHECK_EQ failed: %s = %lld, %s = %lld\n", \
             __FILE__, __LINE__, #a, va_, #b, vb_); \
    } \
  } while(0)

/* pulses as a string of 'x' and '.', played steps 0..steps-1 */
static void pulse_string(const gen_track_t *t, char *out)
{
  unsigned i;
  for(i = 0; i < t->steps; ++i)
    out[i] = gen_is_pulse(t, (uint8_t)i) ? 'x' : '.';
  out[t->steps] = 0;
}

static gen_track_t make(int steps, int pulses)
{
  gen_track_t t;
  gen_track_init(&t);
  t.steps = (uint8_t)steps;
  t.pulses = (uint8_t)pulses;
  return t;
}

static void test_defaults(void)
{
  gen_track_t t;
  gen_track_t s;
  gen_track_init(&t);
  CHECK_EQ(t.steps, 16);
  CHECK_EQ(t.pulses, 0);
  CHECK_EQ(t.division, GEN_DIV_1_16);
  CHECK_EQ(t.velocity, 100);
  CHECK_EQ(t.sustain, 50);
  s = t;
  gen_track_sanitize(&s);
  CHECK(gen_track_equal(&s, &t));

  /* equality ignores padding bytes and detects every field */
  memset(&s, 0xaa, sizeof(s));
  gen_track_init(&s);
  CHECK(gen_track_equal(&s, &t));
  s.del_mask = 1;
  CHECK(!gen_track_equal(&s, &t));
  s = t; s.free_div++;  CHECK(!gen_track_equal(&s, &t));
  s = t; s.note++;      CHECK(!gen_track_equal(&s, &t));
  s = t; s.rotate++;    CHECK(!gen_track_equal(&s, &t));
}

static void test_euclid_patterns(void)
{
  char buf[GEN_MAX_STEPS + 1];
  gen_track_t t;

  t = make(16, 4);
  pulse_string(&t, buf);
  CHECK(strcmp(buf, "x...x...x...x...") == 0);

  t = make(8, 3);
  pulse_string(&t, buf);
  CHECK(strcmp(buf, "x..x..x.") == 0);

  t = make(16, 5);
  pulse_string(&t, buf);
  CHECK(strcmp(buf, "x...x..x..x..x..") == 0);

  t = make(16, 0);
  pulse_string(&t, buf);
  CHECK(strcmp(buf, "................") == 0);

  t = make(7, 7);
  pulse_string(&t, buf);
  CHECK(strcmp(buf, "xxxxxxx") == 0);
}

/* every steps/pulses combination yields exactly 'pulses' pulses, and the gaps
 * differ by at most one step (maximally even) */
static void test_euclid_counts(void)
{
  int steps, pulses, i;
  int bad_count = 0, bad_gap = 0;

  for(steps = 1; steps <= GEN_MAX_STEPS; ++steps) {
    for(pulses = 0; pulses <= steps; ++pulses) {
      gen_track_t t = make(steps, pulses);
      int n = 0, first = -1, last = -1, gmin = 1000, gmax = 0;
      for(i = 0; i < steps; ++i) {
        if( gen_is_pulse(&t, (uint8_t)i) ) {
          if( last >= 0 ) {
            int g = i - last;
            if( g < gmin ) gmin = g;
            if( g > gmax ) gmax = g;
          } else {
            first = i;
          }
          last = i;
          ++n;
        }
      }
      if( n != pulses )
        ++bad_count;
      if( n >= 2 ) {
        int g = steps - last + first; /* wrap-around gap */
        if( g < gmin ) gmin = g;
        if( g > gmax ) gmax = g;
        if( gmax - gmin > 1 )
          ++bad_gap;
      }
    }
  }
  CHECK_EQ(bad_count, 0);
  CHECK_EQ(bad_gap, 0);
}

static void test_rotate(void)
{
  char buf[GEN_MAX_STEPS + 1];
  gen_track_t t = make(16, 4);

  t.rotate = 1;
  pulse_string(&t, buf);
  CHECK(strcmp(buf, ".x...x...x...x..") == 0);
  CHECK_EQ(gen_step_to_pos(&t, 1), 0);
  CHECK_EQ(gen_step_to_pos(&t, 0), 15);

  t.rotate = 15;
  pulse_string(&t, buf);
  CHECK(strcmp(buf, "...x...x...x...x") == 0);
}

static void test_manual_pulses(void)
{
  char buf[GEN_MAX_STEPS + 1];
  gen_track_t t = make(16, 4);

  gen_toggle_step(&t, 2);              /* add manual pulse */
  CHECK(gen_is_manual_pulse(&t, 2));
  CHECK(!gen_is_euclid_pulse(&t, 2));
  gen_toggle_step(&t, 0);              /* remove Euclidean pulse */
  pulse_string(&t, buf);
  CHECK(strcmp(buf, "..x.x...x...x...") == 0);

  /* changing the Euclidean pulses keeps the manual pulse */
  t.pulses = 2;
  pulse_string(&t, buf);
  CHECK(strcmp(buf, "..x.....x.......") == 0);

  /* rotation moves manual pulses too */
  t.rotate = 2;
  pulse_string(&t, buf);
  CHECK(strcmp(buf, "....x.....x.....") == 0);

  /* toggling the removed Euclidean step (played step 2 = pos 0) restores it */
  gen_toggle_step(&t, 2);
  pulse_string(&t, buf);
  CHECK(strcmp(buf, "..x.x.....x.....") == 0);

  /* removing a manual pulse */
  gen_toggle_step(&t, 4);
  pulse_string(&t, buf);
  CHECK(strcmp(buf, "..x.......x.....") == 0);

  gen_toggle_step(&t, 5);
  gen_clear_manual(&t);
  pulse_string(&t, buf);
  CHECK(strcmp(buf, "..x.......x.....") == 0);

  /* a manual pulse beyond the current step count reappears when extended */
  t = make(16, 0);
  t.steps = 32;
  gen_toggle_step(&t, 20);
  t.steps = 16;
  CHECK(!gen_is_pulse(&t, 4));
  t.steps = 32;
  CHECK(gen_is_pulse(&t, 20));
}

static void test_division_and_gate(void)
{
  gen_track_t t;
  gen_track_init(&t);

  CHECK_EQ(gen_division_ticks(&t), 24);
  t.division = GEN_DIV_1_1;  CHECK_EQ(gen_division_ticks(&t), 384);
  t.division = GEN_DIV_1_64; CHECK_EQ(gen_division_ticks(&t), 6);
  t.division = GEN_DIV_1_3;  CHECK_EQ(gen_division_ticks(&t), 128);
  t.division = GEN_DIV_1_48; CHECK_EQ(gen_division_ticks(&t), 8);
  t.division = GEN_DIV_FREE; t.free_div = 37;
  CHECK_EQ(gen_division_ticks(&t), 37);
  t.free_div = 0;            CHECK_EQ(gen_division_ticks(&t), 1);
  t.free_div = 1000;         CHECK_EQ(gen_division_ticks(&t), 384);

  t.division = GEN_DIV_1_16;
  t.sustain = 50;  CHECK_EQ(gen_gate_length(&t), 24);
  t.sustain = 25;  CHECK_EQ(gen_gate_length(&t), 12);
  t.sustain = 100; CHECK_EQ(gen_gate_length(&t), 384);
  t.sustain = 0;   CHECK_EQ(gen_gate_length(&t), 1);
  t.sustain = 75;  CHECK_EQ(gen_gate_length(&t), 24 + 24 * 15 / 2);
  t.division = GEN_DIV_1_1;
  t.sustain = 100; CHECK_EQ(gen_gate_length(&t), 384 * 16);
}

static void test_playback(void)
{
  gen_track_t t = make(16, 4);
  gen_state_t s;
  gen_event_t ev[4];
  uint32_t tick;
  int on_ticks[8], n_on = 0;

  gen_state_reset(&s);
  for(tick = 0; tick < 16 * 24; ++tick) {
    int n = gen_tick(&t, &s, tick, ev, 4);
    if( n ) {
      CHECK_EQ(n, 1);
      CHECK_EQ(ev[0].note, 60);
      CHECK_EQ(ev[0].velocity, 100);
      CHECK_EQ(ev[0].length, 24);
      CHECK_EQ(ev[0].offset, 0);
      if( n_on < 8 )
        on_ticks[n_on] = (int)tick;
      ++n_on;
    }
  }
  CHECK_EQ(n_on, 4);
  CHECK_EQ(on_ticks[0], 0);
  CHECK_EQ(on_ticks[1], 96);
  CHECK_EQ(on_ticks[2], 192);
  CHECK_EQ(on_ticks[3], 288);
  CHECK_EQ(s.pos, 15);
  CHECK_EQ(s.loops, 0);

  /* next tick starts the second pass */
  CHECK_EQ(gen_tick(&t, &s, 16 * 24, ev, 4), 1);
  CHECK_EQ(s.pos, 0);
  CHECK_EQ(s.loops, 1);

  /* shrinking the step count while playing wraps to step 0 */
  s.pos = 12;
  t.steps = 8;
  gen_tick(&t, &s, 17 * 24, ev, 4);
  CHECK_EQ(s.pos, 0);
  CHECK_EQ(s.loops, 2);

  /* no room for events */
  gen_state_reset(&s);
  CHECK_EQ(gen_tick(&t, &s, 0, ev, 0), 0);
}

static void test_storage(void)
{
  gen_track_t t, u;
  uint8_t buf[64];
  size_t n;

  gen_track_init(&t);
  t.steps = 48;
  t.pulses = 11;
  t.rotate = 5;
  t.division = GEN_DIV_FREE;
  t.free_div = 301;
  t.velocity = 77;
  t.sustain = 93;
  t.note = 36;
  t.add_mask = 0x8000000000000001ull;
  t.del_mask = 0x0123456789abcdefull & ((1ull << 48) - 1);

  CHECK_EQ(gen_track_pack(&t, buf, GEN_PACKED_SIZE - 1), 0);
  n = gen_track_pack(&t, buf, sizeof(buf));
  CHECK_EQ(n, GEN_PACKED_SIZE);
  memset(&u, 0x55, sizeof(u));
  CHECK_EQ(gen_track_unpack(&u, buf, n), 0);
  CHECK(gen_track_equal(&t, &u));

  /* wrong version and short buffer give defaults */
  buf[0] = 99;
  CHECK_EQ(gen_track_unpack(&u, buf, n), -1);
  gen_track_init(&t);
  CHECK(gen_track_equal(&t, &u));
  buf[0] = GEN_PACK_VERSION;
  CHECK_EQ(gen_track_unpack(&u, buf, n - 1), -1);

  /* out-of-range values are clamped */
  memset(buf, 0xff, sizeof(buf));
  buf[0] = GEN_PACK_VERSION;
  CHECK_EQ(gen_track_unpack(&u, buf, n), 0);
  CHECK_EQ(u.steps, GEN_MAX_STEPS);
  CHECK_EQ(u.pulses, GEN_MAX_STEPS);
  CHECK_EQ(u.rotate, 255 % GEN_MAX_STEPS);
  CHECK_EQ(u.division, GEN_DIV_1_16);
  CHECK_EQ(u.free_div, GEN_FREE_DIV_MAX);
  CHECK_EQ(u.velocity, 127);
  CHECK_EQ(u.sustain, GEN_SUSTAIN_MAX);
  CHECK_EQ(u.note, 127);
}

int main(void)
{
  test_defaults();
  test_euclid_patterns();
  test_euclid_counts();
  test_rotate();
  test_manual_pulses();
  test_division_and_gate();
  test_playback();
  test_storage();

  printf("%d checks, %d failures\n", checks, failures);
  return failures ? 1 : 0;
}
