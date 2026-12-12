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
  CHECK_EQ(t.sustain, 25);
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
  s = t; s.pitches[0]++; CHECK(!gen_track_equal(&s, &t));
  s = t; s.transpose--; CHECK(!gen_track_equal(&s, &t));
  s = t; s.user_scale ^= 2; CHECK(!gen_track_equal(&s, &t));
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
      CHECK_EQ(ev[0].length, 12); /* default sustain: half a 1/16 */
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
  t.num_pitches = 0;
  gen_pitch_toggle(&t, 36);  /* empty menu: {36} */
  gen_pitch_toggle(&t, 43);
  t.scale = GEN_SCALE_USER;
  t.root = 7;
  t.user_scale = 0x0a95;
  t.transpose = -13;
  t.harmony_next = 1;
  t.style = GEN_STYLE_CLIMB_UD;
  t.flags = GEN_FLAG_MONO | GEN_FLAG_DOWN;
  t.voicing = -5;
  t.repeats = 17;
  t.rep_division = GEN_DIV_FREE;
  t.rep_free_div = 299;
  t.ramp = -9;
  t.pace = 33;
  t.phrase = GEN_PHRASE_SINE;
  t.range = -7;
  t.phrase_bars = 13;
  t.groove = GEN_GROOVE_SINE;
  t.accent = -42;
  t.groove_bars = 9;
  t.timing = 37;
  t.timing_mult = 2;
  t.delay = -50;
  t.probability = -66;
  t.prob_phase = 201;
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
  CHECK_EQ(u.num_pitches, 1);     /* 255 pitches: invalid -> default */
  CHECK_EQ(u.pitches[0], GEN_DEFAULT_NOTE);
  CHECK_EQ(u.scale, GEN_SCALE_CHROMATIC);
  CHECK_EQ(u.root, 255 % 12);
  CHECK_EQ(u.user_scale, 0x0fff);
  CHECK_EQ(u.transpose, -1);
  CHECK_EQ(u.harmony_next, 0);
  CHECK_EQ(u.style, GEN_STYLE_FIXED);
  CHECK_EQ(u.flags, GEN_FLAG_MONO | GEN_FLAG_DOWN | GEN_FLAG_TAIL);
  CHECK_EQ(u.repeats, GEN_REPEATS_INF);
  CHECK_EQ(u.rep_division, GEN_DIV_1_32);
  CHECK_EQ(u.rep_free_div, GEN_FREE_DIV_MAX);
  CHECK_EQ(u.ramp, -1);
  CHECK_EQ(u.pace, -1);
  CHECK_EQ(u.phrase, GEN_PHRASE_CAD1);
  CHECK_EQ(u.range, -1);
  CHECK_EQ(u.phrase_bars, GEN_PHRASE_BARS_MAX);
  CHECK_EQ(u.groove, GEN_GROOVE_BEAT);
  CHECK_EQ(u.accent, -1);
  CHECK_EQ(u.groove_bars, GEN_GROOVE_BARS_MAX);
  CHECK_EQ(u.timing, -1);
  CHECK_EQ(u.timing_mult, GEN_TIMING_MULT_MAX);
  CHECK_EQ(u.delay, -1);
  CHECK_EQ(u.probability, -1);
  CHECK_EQ(u.prob_phase, 255);
  CHECK_EQ(u.voicing, -1);

  /* version 2 block: voicing/style get their defaults */
  {
    gen_track_t v;
    gen_track_init(&v);
    gen_pitch_toggle(&v, 64);
    v.scale = GEN_SCALE_MINOR;
    v.style = GEN_STYLE_RAMP;
    v.voicing = 3;
    gen_track_pack(&v, buf, sizeof(buf));
    buf[0] = 2;
    CHECK_EQ(gen_track_unpack(&u, buf, GEN_PACKED_SIZE_V2), 0);
    CHECK_EQ(u.num_pitches, 2);
    CHECK_EQ(u.scale, GEN_SCALE_MINOR);
    CHECK_EQ(u.style, GEN_STYLE_FIXED);
    CHECK_EQ(u.voicing, 0);
    buf[0] = 3;
    CHECK_EQ(gen_track_unpack(&u, buf, GEN_PACKED_SIZE_V2), -1); /* v3 needs 45 bytes */

    /* version 3 block: repeater gets its defaults */
    v.repeats = 5;
    v.ramp = 10;
    gen_track_pack(&v, buf, sizeof(buf));
    buf[0] = 3;
    CHECK_EQ(gen_track_unpack(&u, buf, GEN_PACKED_SIZE_V3), 0);
    CHECK_EQ(u.style, GEN_STYLE_RAMP);
    CHECK_EQ(u.voicing, 3);
    CHECK_EQ(u.repeats, 0);
    CHECK_EQ(u.ramp, 0);
    CHECK_EQ(u.rep_division, GEN_DIV_1_32);
    buf[0] = 4;
    CHECK_EQ(gen_track_unpack(&u, buf, GEN_PACKED_SIZE_V3), -1);

    /* version 4 block: phrase gets its defaults */
    v.range = 5;
    v.phrase = GEN_PHRASE_TRI;
    gen_track_pack(&v, buf, sizeof(buf));
    buf[0] = 4;
    CHECK_EQ(gen_track_unpack(&u, buf, GEN_PACKED_SIZE_V4), 0);
    CHECK_EQ(u.repeats, 5);
    CHECK_EQ(u.range, 0);
    CHECK_EQ(u.phrase, GEN_PHRASE_CAD1);
    CHECK_EQ(u.phrase_bars, 4);
    buf[0] = 5;
    CHECK_EQ(gen_track_unpack(&u, buf, GEN_PACKED_SIZE_V4), -1);

    /* version 5 block: groove gets its defaults */
    v.accent = 50;
    v.delay = 7;
    gen_track_pack(&v, buf, sizeof(buf));
    buf[0] = 5;
    CHECK_EQ(gen_track_unpack(&u, buf, GEN_PACKED_SIZE_V5), 0);
    CHECK_EQ(u.range, 5);
    CHECK_EQ(u.accent, 0);
    CHECK_EQ(u.delay, 0);
    CHECK_EQ(u.groove_bars, 4);
    buf[0] = 6;
    CHECK_EQ(gen_track_unpack(&u, buf, GEN_PACKED_SIZE_V5), -1);
  }

  /* version 1 block (27 bytes): note becomes the pitch menu */
  {
    static const uint8_t v1[GEN_PACKED_SIZE_V1] = {
      1, 16, 5, 2, GEN_DIV_1_8, 24, 0, 90, 40, 48, 0,
      0x04, 0, 0, 0, 0, 0, 0, 0,   0x01, 0, 0, 0, 0, 0, 0, 0 };
    CHECK_EQ(gen_track_unpack(&u, v1, sizeof(v1)), 0);
    CHECK_EQ(u.steps, 16);
    CHECK_EQ(u.pulses, 5);
    CHECK_EQ(u.rotate, 2);
    CHECK_EQ(u.division, GEN_DIV_1_8);
    CHECK_EQ(u.velocity, 90);
    CHECK_EQ(u.sustain, 40);
    CHECK_EQ(u.num_pitches, 1);
    CHECK_EQ(u.pitches[0], 48);
    CHECK_EQ(u.add_mask, 4);
    CHECK_EQ(u.del_mask, 1);
    CHECK_EQ(u.scale, GEN_SCALE_CHROMATIC);
    CHECK_EQ(u.transpose, 0);
  }
}

static void test_scales(void)
{
  gen_track_t t;
  gen_track_init(&t);

  CHECK_EQ(gen_scale_mask(&t), 0x0fff);
  t.scale = GEN_SCALE_MAJOR;
  CHECK_EQ(gen_scale_mask(&t), 0x0ab5);
  t.root = 2; /* D major: D E F# G A B C# */
  CHECK_EQ(gen_scale_mask(&t), (1<<2)|(1<<4)|(1<<6)|(1<<7)|(1<<9)|(1<<11)|(1<<1));
  t.root = 0;

  /* quantize moves down to the scale */
  CHECK_EQ(gen_quantize(&t, 60), 60);
  CHECK_EQ(gen_quantize(&t, 61), 60);
  CHECK_EQ(gen_quantize(&t, 66), 65);
  CHECK_EQ(gen_quantize(&t, 0), 0);
  t.root = 5; /* F major: lowest scale note is 0 (C) */
  CHECK_EQ(gen_quantize(&t, 0), 0);
  t.scale = GEN_SCALE_IWATO; t.root = 1; /* C# D F# G B: note 0 isn't in it */
  CHECK_EQ(gen_quantize(&t, 0), 1);
  t.scale = GEN_SCALE_MAJOR; t.root = 0;

  /* shifting in scale steps */
  CHECK_EQ(gen_scale_shift(&t, 60, 0), 60);
  CHECK_EQ(gen_scale_shift(&t, 60, 1), 62);
  CHECK_EQ(gen_scale_shift(&t, 60, 2), 64);
  CHECK_EQ(gen_scale_shift(&t, 60, 7), 72);
  CHECK_EQ(gen_scale_shift(&t, 60, -1), 59);
  CHECK_EQ(gen_scale_shift(&t, 60, -7), 48);
  CHECK_EQ(gen_scale_shift(&t, 61, 1), 62);  /* quantized to 60 first */
  CHECK_EQ(gen_scale_shift(&t, 127, 1), -1);
  CHECK_EQ(gen_scale_shift(&t, 0, -1), -1);
  t.scale = GEN_SCALE_PENTATONIC;
  CHECK_EQ(gen_scale_shift(&t, 60, 5), 72);

  /* user scale: root always included */
  t.scale = GEN_SCALE_USER;
  t.user_scale = (1<<4) | (1<<7);
  gen_track_sanitize(&t);
  CHECK_EQ(gen_scale_mask(&t), (1<<0)|(1<<4)|(1<<7));
  CHECK_EQ(gen_scale_shift(&t, 60, 3), 72);

  CHECK(strcmp(gen_scale_name(GEN_SCALE_MINOR), "Minor") == 0);
  CHECK(strcmp(gen_scale_name(GEN_SCALE_COUNT), "?") == 0);
  for(int i = 0; i < GEN_SCALE_COUNT; ++i)
    CHECK(strlen(gen_scale_name((uint8_t)i)) <= 5);
}

static void test_pitch_menu(void)
{
  gen_track_t t;
  uint8_t notes[GEN_MAX_PITCHES];
  gen_track_init(&t);

  CHECK_EQ(t.num_pitches, 1);
  CHECK(gen_pitch_in_menu(&t, 60));
  CHECK_EQ(gen_pitch_toggle(&t, 60), 0); /* last note stays */
  CHECK_EQ(gen_pitch_toggle(&t, 67), 1);
  CHECK_EQ(gen_pitch_toggle(&t, 64), 1);
  CHECK_EQ(t.num_pitches, 3);
  CHECK_EQ(t.pitches[0], 60);
  CHECK_EQ(t.pitches[1], 64);
  CHECK_EQ(t.pitches[2], 67);
  CHECK_EQ(gen_pitch_toggle(&t, 64), 1);
  CHECK_EQ(t.num_pitches, 2);
  CHECK_EQ(t.pitches[1], 67);
  CHECK_EQ(t.pitches[2], 0);
  CHECK_EQ(gen_pitch_toggle(&t, 128), 0);
  for(int i = 0; i < 10; ++i)
    gen_pitch_toggle(&t, (uint8_t)(70 + i));
  CHECK_EQ(t.num_pitches, GEN_MAX_PITCHES);
  CHECK_EQ(gen_pitch_toggle(&t, 100), 0); /* full */

  /* output: quantized and transposed in scale steps, duplicates dropped */
  gen_track_init(&t);
  gen_pitch_toggle(&t, 64);
  gen_pitch_toggle(&t, 67);
  t.scale = GEN_SCALE_MAJOR;
  CHECK_EQ(gen_pitch_notes(&t, notes), 3);
  CHECK_EQ(notes[0], 60); CHECK_EQ(notes[1], 64); CHECK_EQ(notes[2], 67);
  t.transpose = 1; /* C major triad -> D minor triad */
  CHECK_EQ(gen_pitch_notes(&t, notes), 3);
  CHECK_EQ(notes[0], 62); CHECK_EQ(notes[1], 65); CHECK_EQ(notes[2], 69);
  t.transpose = 0;
  gen_pitch_toggle(&t, 61); /* quantized to 60: dropped */
  CHECK_EQ(t.num_pitches, 4);
  CHECK_EQ(gen_pitch_notes(&t, notes), 3);
  /* notes beyond 127 are dropped */
  gen_track_init(&t);
  gen_pitch_toggle(&t, 125);
  t.transpose = 5;
  CHECK_EQ(gen_pitch_notes(&t, notes), 1);
  CHECK_EQ(notes[0], 65);

  /* playback: one event per note */
  {
    gen_state_t st;
    gen_event_t ev[GEN_MAX_PITCHES];
    gen_track_init(&t);
    t.pulses = 16;
    gen_pitch_toggle(&t, 64);
    gen_pitch_toggle(&t, 67);
    gen_state_reset(&st);
    CHECK_EQ(gen_tick(&t, &st, 0, ev, GEN_MAX_PITCHES), 3);
    CHECK_EQ(ev[2].note, 67);
    CHECK_EQ(ev[2].length, ev[0].length);
    CHECK_EQ(ev[1].velocity, t.velocity);
    CHECK_EQ(gen_tick(&t, &st, 24, ev, 2), 2); /* limited by max_events */
  }
}

/* notes of pulse p as a string like "60 64 67" */
static const char *pulse_str(const gen_track_t *t, uint32_t p)
{
  static char str[64];
  uint8_t notes[GEN_MAX_PITCHES];
  int i, n = gen_pulse_notes(t, p, notes), len = 0;
  str[0] = 0;
  for(i = 0; i < n; ++i)
    len += snprintf(str + len, sizeof(str) - (size_t)len, i ? " %d" : "%d", notes[i]);
  return str;
}

#define CHECK_PULSE(t, p, expected) do { \
    const char *got_ = pulse_str(t, p); \
    ++checks; \
    if( strcmp(got_, expected) != 0 ) { \
      ++failures; \
      printf("%s:%d: pulse %d: \"%s\", expected \"%s\"\n", __FILE__, __LINE__, (int)(p), got_, expected); \
    } \
  } while(0)

static void test_styles(void)
{
  gen_track_t t;
  gen_track_init(&t);
  gen_pitch_toggle(&t, 64);
  gen_pitch_toggle(&t, 67); /* C E G */

  /* defaults: the pitch menu as is */
  CHECK_PULSE(&t, 0, "60 64 67");
  CHECK_PULSE(&t, 5, "60 64 67");

  /* fixed: static inversions */
  t.voicing = 1;
  CHECK_PULSE(&t, 0, "64 67 72");
  CHECK_PULSE(&t, 9, "64 67 72");
  t.voicing = 2;
  CHECK_PULSE(&t, 0, "67 72 76");
  t.voicing = 3;
  CHECK_PULSE(&t, 0, "72 76 79");
  t.voicing = 4;
  CHECK_PULSE(&t, 0, "76 79 84");
  t.voicing = -1;
  CHECK_PULSE(&t, 0, "55 60 64");
  t.voicing = -3;
  CHECK_PULSE(&t, 0, "48 52 55");
  t.voicing = -4;
  CHECK_PULSE(&t, 0, "43 48 52");

  /* ramp: 0..voicing inversions over the pulses */
  t.style = GEN_STYLE_RAMP;
  t.voicing = 2;
  CHECK_PULSE(&t, 0, "60 64 67");
  CHECK_PULSE(&t, 1, "64 67 72");
  CHECK_PULSE(&t, 2, "67 72 76");
  CHECK_PULSE(&t, 3, "60 64 67");
  t.voicing = -1;
  CHECK_PULSE(&t, 0, "60 64 67");
  CHECK_PULSE(&t, 1, "55 60 64");
  CHECK_PULSE(&t, 2, "60 64 67");
  t.voicing = 0;
  CHECK_PULSE(&t, 7, "60 64 67");

  /* ramp up/down: 0 1 2 1 0 1 .. */
  t.style = GEN_STYLE_RAMP_UD;
  t.voicing = 2;
  CHECK_PULSE(&t, 0, "60 64 67");
  CHECK_PULSE(&t, 1, "64 67 72");
  CHECK_PULSE(&t, 2, "67 72 76");
  CHECK_PULSE(&t, 3, "64 67 72");
  CHECK_PULSE(&t, 4, "60 64 67");
  CHECK_PULSE(&t, 5, "64 67 72");

  /* climb: whole chord by octaves */
  t.style = GEN_STYLE_CLIMB;
  t.voicing = 2;
  CHECK_PULSE(&t, 0, "60 64 67");
  CHECK_PULSE(&t, 1, "72 76 79");
  CHECK_PULSE(&t, 2, "84 88 91");
  CHECK_PULSE(&t, 3, "60 64 67");
  t.style = GEN_STYLE_CLIMB_UD;
  t.voicing = -1;
  CHECK_PULSE(&t, 0, "60 64 67");
  CHECK_PULSE(&t, 1, "48 52 55");
  CHECK_PULSE(&t, 2, "60 64 67");

  /* mono fixed: arpeggio of the chord, up or down */
  t.style = GEN_STYLE_FIXED;
  t.voicing = 0;
  t.flags = GEN_FLAG_MONO;
  CHECK_PULSE(&t, 0, "60");
  CHECK_PULSE(&t, 1, "64");
  CHECK_PULSE(&t, 2, "67");
  CHECK_PULSE(&t, 3, "60");
  t.flags = GEN_FLAG_MONO | GEN_FLAG_DOWN;
  CHECK_PULSE(&t, 0, "67");
  CHECK_PULSE(&t, 1, "64");
  CHECK_PULSE(&t, 2, "60");
  t.voicing = 1;
  CHECK_PULSE(&t, 0, "72");

  /* mono ramp: next inversion on each pass through the chord */
  t.style = GEN_STYLE_RAMP;
  t.voicing = 2;
  t.flags = GEN_FLAG_MONO;
  {
    static const char *seq[] = { "60", "64", "67", "64", "67", "72", "67", "72", "76", "60" };
    for(uint32_t p = 0; p < 10; ++p)
      CHECK_PULSE(&t, p, seq[p]);
  }

  /* mono climb: octave arpeggio */
  t.style = GEN_STYLE_CLIMB;
  t.voicing = 1;
  {
    static const char *seq[] = { "60", "64", "67", "72", "76", "79", "60" };
    for(uint32_t p = 0; p < 7; ++p)
      CHECK_PULSE(&t, p, seq[p]);
  }

  /* range: folded back by octaves, duplicates dropped */
  gen_track_init(&t);
  t.pitches[0] = 120;
  gen_pitch_toggle(&t, 124);
  t.style = GEN_STYLE_CLIMB;
  t.voicing = 1;
  CHECK_PULSE(&t, 1, "120 124");   /* 132 136 -> 120 124 */
  gen_track_init(&t);
  t.pitches[0] = 5;
  gen_pitch_toggle(&t, 17);
  t.voicing = -1;                  /* 17 -> 5: duplicate */
  CHECK_PULSE(&t, 0, "5");

  /* gen_tick counts pulses for the style, not steps */
  {
    gen_state_t st;
    gen_event_t ev[GEN_MAX_PITCHES];
    gen_track_init(&t);
    gen_pitch_toggle(&t, 64);
    gen_pitch_toggle(&t, 67);
    t.flags = GEN_FLAG_MONO;
    t.pulses = 2;       /* x . . . . . . . x . . . . . . . */
    gen_state_reset(&st);
    uint8_t got[4];
    int k = 0;
    for(uint32_t tick = 0; tick < 4 * 16 * 24 && k < 4; tick += 24)
      if( gen_tick(&t, &st, tick, ev, GEN_MAX_PITCHES) == 1 )
        got[k++] = ev[0].note;
    CHECK_EQ(k, 4);
    CHECK_EQ(got[0], 60); CHECK_EQ(got[1], 64); CHECK_EQ(got[2], 67); CHECK_EQ(got[3], 60);
  }

  CHECK(strcmp(gen_style_name(GEN_STYLE_CLIMB_UD), "ClmUD") == 0);
  CHECK(strcmp(gen_style_name(GEN_STYLE_COUNT), "?") == 0);

  /* sanitize */
  t.style = 77; t.flags = 0xff; t.voicing = -100;
  gen_track_sanitize(&t);
  CHECK_EQ(t.style, GEN_STYLE_FIXED);
  CHECK_EQ(t.flags, GEN_FLAG_MONO | GEN_FLAG_DOWN | GEN_FLAG_TAIL);
  CHECK_EQ(t.voicing, -GEN_VOICING_MAX);
}

/* runs a track for 'ticks' ticks and records the note-ons */
typedef struct { uint32_t tick; uint8_t note, velocity; uint16_t length; } rec_t;

static int record(const gen_track_t *t, gen_state_t *st, uint32_t from, uint32_t ticks,
                  rec_t *rec, int max)
{
  gen_event_t ev[32];
  int n = 0;
  for(uint32_t tick = from; tick < from + ticks; ++tick) {
    int k = gen_tick(t, st, tick, ev, 32);
    for(int i = 0; i < k && n < max; ++i) {
      rec[n].tick = tick + ev[i].offset; /* when it plays */
      rec[n].note = ev[i].note;
      rec[n].velocity = ev[i].velocity;
      rec[n].length = ev[i].length;
      ++n;
    }
  }
  return n;
}

static void test_repeater(void)
{
  gen_track_t t;
  gen_state_t st;
  rec_t r[256];
  int n, i;

  /* 1 pulse per bar (16 steps of 1/16 = 384 ticks), 3 repeats at 1/32 */
  gen_track_init(&t);
  t.pulses = 1;
  t.repeats = 3;
  CHECK_EQ(gen_repeat_ticks(&t), 12);
  gen_state_reset(&st);
  n = record(&t, &st, 0, 384, r, 256);
  CHECK_EQ(n, 4);
  for(i = 0; i < 4 && i < n; ++i) {
    CHECK_EQ(r[i].tick, 12u * (unsigned)i);
    CHECK_EQ(r[i].velocity, 100);
    CHECK_EQ(r[i].note, 60);
    CHECK_EQ(r[i].length, 6); /* default sustain: half the repeat interval */
  }
  CHECK_EQ(gen_repeats_active(&st), 0);

  /* no repeats: gate relative to the division as before */
  t.repeats = 0;
  gen_state_reset(&st);
  n = record(&t, &st, 0, 384, r, 256);
  CHECK_EQ(n, 1);
  CHECK_EQ(r[0].length, 12);

  /* velocity ramp: up to 127 and staying there, down to silence */
  t.repeats = 6;
  t.velocity = 29;
  t.ramp = 20;
  gen_state_reset(&st);
  n = record(&t, &st, 0, 384, r, 256);
  CHECK_EQ(n, 7);
  {
    static const int vel[7] = { 29, 49, 69, 89, 109, 127, 127 };
    for(i = 0; i < 7 && i < n; ++i)
      CHECK_EQ(r[i].velocity, vel[i]);
  }
  t.velocity = 50;
  t.ramp = -20;
  gen_state_reset(&st);
  n = record(&t, &st, 0, 384, r, 256);
  CHECK_EQ(n, 3);      /* 50 30 10, then 0 and below are silent */
  CHECK_EQ(r[2].velocity, 10);
  CHECK_EQ(r[2].tick, 24);

  /* pace: intervals grow by x1.5 (deceleration) or shrink by x0.5 */
  t.velocity = 100;
  t.ramp = 0;
  t.repeats = 4;
  t.rep_division = GEN_DIV_1_16; /* 24 ticks */
  t.pace = 100;
  gen_state_reset(&st);
  n = record(&t, &st, 0, 384, r, 256);
  CHECK_EQ(n, 5);
  {
    static const uint32_t at[5] = { 0, 24, 24+36, 24+36+54, 24+36+54+81 };
    for(i = 0; i < 5 && i < n; ++i)
      CHECK_EQ(r[i].tick, at[i]);
  }
  t.pace = -100;
  gen_state_reset(&st);
  n = record(&t, &st, 0, 384, r, 256);
  CHECK_EQ(n, 5);
  {
    static const uint32_t at[5] = { 0, 24, 24+12, 24+12+6, 24+12+6+3 };
    for(i = 0; i < 5 && i < n; ++i)
      CHECK_EQ(r[i].tick, at[i]);
  }
  /* small pace values still change the timing (fixed point interval) */
  t.pace = 10;
  t.repeats = 8;
  gen_state_reset(&st);
  n = record(&t, &st, 0, 384, r, 256);
  CHECK_EQ(n, 9);
  CHECK(r[8].tick - r[7].tick > 24);
  t.pace = 0;

  /* infinite repeats until the next pulse; choke cuts them */
  t.pulses = 2;          /* pulses on steps 0 and 8 (tick 0 and 192) */
  t.repeats = GEN_REPEATS_INF;
  t.rep_division = GEN_DIV_1_32;
  gen_state_reset(&st);
  n = record(&t, &st, 0, 384, r, 256);
  CHECK_EQ(n, 32);       /* one note every 12 ticks */
  for(i = 0; i < n; ++i)
    CHECK_EQ(r[i].tick, 12u * (unsigned)i);
  CHECK_EQ(gen_repeats_active(&st), 1);
  gen_repeats_stop(&st);
  CHECK_EQ(gen_repeats_active(&st), 0);

  /* choke vs tail: repeats at 1/16 * 3 = 72 ticks, 12 repeats each,
   * pulses every 192 ticks */
  t.rep_division = GEN_DIV_FREE;
  t.rep_free_div = 72;
  t.repeats = 12;
  gen_state_reset(&st);
  n = record(&t, &st, 0, 384, r, 256);
  /* choke: pulse 0, repeats 72, 144; pulse 192, repeats 264, 336 */
  CHECK_EQ(n, 6);
  t.flags = GEN_FLAG_TAIL;
  gen_state_reset(&st);
  n = record(&t, &st, 0, 384, r, 256);
  /* tail: the first chain goes on: 0 72 144 192 216 264 288 336 360 */
  CHECK_EQ(n, 9);
  CHECK_EQ(gen_repeats_active(&st), 2);
  /* more chains than slots: the oldest is replaced */
  n = record(&t, &st, 384, 3 * 384, r, 256);
  CHECK(gen_repeats_active(&st) <= GEN_MAX_TAILS);

  /* reducing the repeats ends running chains */
  t.repeats = 1;
  n = record(&t, &st, 4 * 384, 150, r, 256); /* every chain was due once */
  for(i = 0; i < GEN_MAX_TAILS; ++i)
    CHECK(!st.rep[i].active || st.rep[i].done < 1);

  /* style through the repeats: choke advances it, tail repeats the pulse */
  gen_track_init(&t);
  gen_pitch_toggle(&t, 64);
  gen_pitch_toggle(&t, 67);
  t.flags = GEN_FLAG_MONO;
  t.pulses = 1;
  t.repeats = 2;
  gen_state_reset(&st);
  n = record(&t, &st, 0, 384, r, 256);
  CHECK_EQ(n, 3);
  CHECK_EQ(r[0].note, 60); CHECK_EQ(r[1].note, 64); CHECK_EQ(r[2].note, 67);
  t.flags = GEN_FLAG_MONO | GEN_FLAG_TAIL;
  gen_state_reset(&st);
  n = record(&t, &st, 0, 384, r, 256);
  CHECK_EQ(n, 3);
  CHECK_EQ(r[0].note, 60); CHECK_EQ(r[1].note, 60); CHECK_EQ(r[2].note, 60);
  n = record(&t, &st, 384, 384, r, 256);
  CHECK_EQ(r[0].note, 64); CHECK_EQ(r[2].note, 64);

  /* max_events limits the output */
  gen_track_init(&t);
  gen_pitch_toggle(&t, 64);
  t.pulses = 16;
  t.repeats = 1;
  gen_state_reset(&st);
  {
    gen_event_t ev[4];
    CHECK_EQ(gen_tick(&t, &st, 0, ev, 1), 1);
    CHECK_EQ(gen_tick(&t, &st, 12, ev, 4), 2);
    CHECK_EQ(gen_tick(&t, &st, 24, ev, 0), 0);
  }

  /* preview matches the playback */
  {
    uint32_t off[8];
    uint8_t vel[8];
    gen_track_init(&t);
    t.pulses = 1;
    t.repeats = 5;
    t.rep_division = GEN_DIV_1_16;
    t.pace = 100;
    t.velocity = 40;
    t.ramp = -15;
    CHECK_EQ(gen_repeat_preview(&t, off, vel, 8), 5);
    CHECK_EQ(off[0], 24); CHECK_EQ(off[1], 60); CHECK_EQ(off[2], 114);
    CHECK_EQ(vel[0], 25); CHECK_EQ(vel[1], 10); CHECK_EQ(vel[2], 0);
    gen_state_reset(&st);
    n = record(&t, &st, 0, 384, r, 256);
    CHECK_EQ(n, 3); /* pulse + 2 audible repeats */
    CHECK_EQ(r[1].tick, off[0]);
    CHECK_EQ(r[2].tick, off[1]);
    CHECK_EQ(gen_repeat_preview(&t, off, vel, 3), 3);
    t.repeats = GEN_REPEATS_INF;
    CHECK_EQ(gen_repeat_preview(&t, off, vel, 8), 8);
    t.repeats = 0;
    CHECK_EQ(gen_repeat_preview(&t, off, vel, 8), 0);
  }

  /* repeats on a free division shorter than the minimum */
  t.rep_division = GEN_DIV_FREE;
  t.rep_free_div = 1;
  CHECK_EQ(gen_repeat_ticks(&t), GEN_REPEAT_MIN_TICKS);
}

static void test_phrase(void)
{
  gen_track_t t;
  int i;
  gen_track_init(&t);

  /* shapes: all start at 0 (cadence 4 at the top) and stay in 0..256 */
  for(uint8_t ph = 0; ph < GEN_PHRASE_COUNT; ++ph) {
    int lo = 999, hi = -999;
    for(uint32_t pos = 0; pos < GEN_PHRASE_RES; pos += 7) {
      int v = gen_phrase_shape(ph, pos);
      if( v < lo ) lo = v;
      if( v > hi ) hi = v;
    }
    CHECK(lo >= 0 && hi <= 256);
    CHECK(hi - lo >= 200);
    CHECK(strlen(gen_phrase_name(ph)) <= 5);
    if( ph != GEN_PHRASE_CAD4 )
      CHECK_EQ(gen_phrase_shape(ph, 0), 0);
  }
  CHECK_EQ(gen_phrase_shape(GEN_PHRASE_CAD4, 0), 256);
  CHECK_EQ(gen_phrase_shape(GEN_PHRASE_SAW, GEN_PHRASE_RES / 2), 128);
  CHECK_EQ(gen_phrase_shape(GEN_PHRASE_TRI, GEN_PHRASE_RES / 2), 256);
  CHECK_EQ(gen_phrase_shape(GEN_PHRASE_TRI, GEN_PHRASE_RES / 4), 128);
  CHECK_EQ(gen_phrase_shape(GEN_PHRASE_SINE, GEN_PHRASE_RES / 2), 256);
  CHECK_EQ(gen_phrase_shape(GEN_PHRASE_SINE, GEN_PHRASE_RES / 4), 128);
  CHECK(gen_phrase_shape(GEN_PHRASE_SINE, GEN_PHRASE_RES / 8) < 64);
  CHECK_EQ(gen_phrase_shape(GEN_PHRASE_PULSE, GEN_PHRASE_RES / 2 - 1), 0);
  CHECK_EQ(gen_phrase_shape(GEN_PHRASE_PULSE, GEN_PHRASE_RES / 2), 256);
  CHECK_EQ(gen_phrase_shape(GEN_PHRASE_SINE, GEN_PHRASE_RES), 0); /* wraps */
  CHECK(strcmp(gen_phrase_name(GEN_PHRASE_COUNT), "?") == 0);

  /* position: 4 bars of 384 ticks */
  CHECK_EQ(gen_phrase_pos(&t, 0), 0);
  CHECK_EQ(gen_phrase_pos(&t, 384), GEN_PHRASE_RES / 4);
  CHECK_EQ(gen_phrase_pos(&t, 4 * 384), 0);
  t.phrase_bars = 1;
  CHECK_EQ(gen_phrase_pos(&t, 192), GEN_PHRASE_RES / 2);
  t.phrase_bars = 64;
  CHECK_EQ(gen_phrase_pos(&t, 32 * 384), GEN_PHRASE_RES / 2);
  t.phrase_bars = 4;

  /* cadence 1 with range 4: I iii V I per bar */
  CHECK_EQ(gen_phrase_offset(&t, 0), 0);      /* range 0: off */
  t.range = 4;
  {
    static const int off[4] = { 0, 2, 4, 0 };
    for(i = 0; i < 4; ++i)
      CHECK_EQ(gen_phrase_offset(&t, (uint32_t)(i * 384 + 100)), off[i]);
  }
  t.range = -4;
  CHECK_EQ(gen_phrase_offset(&t, 2 * 384), -4);
  t.range = 3;
  CHECK_EQ(gen_phrase_offset(&t, 384), 2);    /* 1.5 rounds away from 0 */
  t.range = -3;
  CHECK_EQ(gen_phrase_offset(&t, 384), -2);

  /* notes: C major triad, cadence 2 with range 4: I IV V IV I */
  gen_track_init(&t);
  gen_pitch_toggle(&t, 64);
  gen_pitch_toggle(&t, 67);
  t.scale = GEN_SCALE_MAJOR;
  t.phrase = GEN_PHRASE_CAD2;
  t.range = 4;
  {
    static const uint32_t at[5] = { 0, 384, 2 * 384, 3 * 384, 3 * 384 + 192 };
    static const char *chord[5] = { "60 64 67", "65 69 72", "67 71 74", "65 69 72", "60 64 67" };
    for(i = 0; i < 5; ++i) {
      uint8_t notes[GEN_MAX_PITCHES];
      char str[64];
      int n = gen_pulse_notes_at(&t, 0, at[i], notes), len = 0;
      str[0] = 0;
      for(int j = 0; j < n; ++j)
        len += snprintf(str + len, sizeof(str) - (size_t)len, j ? " %d" : "%d", notes[j]);
      ++checks;
      if( strcmp(str, chord[i]) != 0 ) {
        ++failures;
        printf("%s:%d: cadence 2 at %u: \"%s\", expected \"%s\"\n", __FILE__, __LINE__, (unsigned)at[i], str, chord[i]);
      }
    }
  }

  /* playback: a pulse on every bar plays the progression */
  {
    gen_state_t st;
    rec_t r[64];
    t.steps = 16;
    t.pulses = 1;
    gen_state_reset(&st);
    int n = record(&t, &st, 0, 4 * 384, r, 64);
    CHECK_EQ(n, 12);
    CHECK_EQ(r[0].note, 60);
    CHECK_EQ(r[3].note, 65);
    CHECK_EQ(r[6].note, 67);
    CHECK_EQ(r[9].note, 65);
  }

  /* sanitize */
  t.phrase = 99; t.range = 100; t.phrase_bars = 0;
  gen_track_sanitize(&t);
  CHECK_EQ(t.phrase, GEN_PHRASE_CAD1);
  CHECK_EQ(t.range, GEN_RANGE_MAX);
  CHECK_EQ(t.phrase_bars, 1);
}

static void test_groove(void)
{
  gen_track_t t;
  gen_state_t st;
  rec_t r[1100];
  int n, i;

  gen_track_init(&t);

  /* accent: off by default */
  CHECK_EQ(gen_accent_velocity(&t, 0, 0), 100);
  CHECK_EQ(gen_groove_shape(&t, 0, 0), 256);  /* beat: 1st step high */
  CHECK_EQ(gen_groove_shape(&t, 1, 0), 32);
  CHECK_EQ(gen_groove_shape(&t, 17, 0), 32);  /* 16-step profile */
  t.accent = 100;
  CHECK_EQ(gen_accent_velocity(&t, 0, 0), 127);
  CHECK_EQ(gen_accent_velocity(&t, 1, 0), 5);   /* 100 - 95.25 */
  t.velocity = 60;
  t.accent = 50;
  CHECK_EQ(gen_accent_velocity(&t, 0, 0), 124); /* 60 + 63.5 */
  t.accent = -100;
  CHECK_EQ(gen_accent_velocity(&t, 0, 0), 1);
  t.velocity = 100;

  /* waves over groove_bars */
  t.groove = GEN_GROOVE_SAW;
  t.groove_bars = 1;
  t.accent = 100;
  CHECK_EQ(gen_groove_shape(&t, 5, 192), 128);
  CHECK_EQ(gen_accent_velocity(&t, 5, 192), 100);
  CHECK_EQ(gen_accent_velocity(&t, 5, 0), 1);
  t.groove_bars = 2;
  CHECK_EQ(gen_groove_shape(&t, 5, 384), 128);
  for(i = 0; i < GEN_GROOVE_COUNT; ++i)
    CHECK(strlen(gen_groove_name((uint8_t)i)) <= 5);
  CHECK(strcmp(gen_groove_name(GEN_GROOVE_COUNT), "?") == 0);

  /* timing: every 2nd 16th (24 ticks) moves up to 12 ticks */
  gen_track_init(&t);
  CHECK_EQ(gen_timing_shift(&t, 24), 0);
  t.timing = 100;
  CHECK_EQ(gen_timing_shift(&t, 24), 12);
  CHECK_EQ(gen_timing_shift(&t, 48), 0);
  CHECK_EQ(gen_timing_shift(&t, 72), 12);
  t.timing = -50;
  CHECK_EQ(gen_timing_shift(&t, 24), -6);
  t.timing_mult = 1;  /* x2: every 2nd 8th */
  CHECK_EQ(gen_timing_shift(&t, 24), 0);
  CHECK_EQ(gen_timing_shift(&t, 48), -12);
  t.timing_mult = 0;

  /* lookahead: only for early moves */
  t.timing = 100;
  CHECK_EQ(gen_lookahead(&t), 0);
  t.timing = -100;
  CHECK_EQ(gen_lookahead(&t), 12);
  t.delay = -10;
  CHECK_EQ(gen_lookahead(&t), 22);
  t.timing = 0;
  t.delay = 20;
  CHECK_EQ(gen_lookahead(&t), 0);

  /* playback: swing late, swing early, delay */
  t.delay = 0;
  t.pulses = 16;
  t.timing = 100;
  gen_state_reset(&st);
  n = record(&t, &st, 0, 96, r, 64);
  CHECK_EQ(n, 4);
  CHECK_EQ(r[0].tick, 0); CHECK_EQ(r[1].tick, 36); CHECK_EQ(r[2].tick, 48); CHECK_EQ(r[3].tick, 84);
  t.timing = -100;
  gen_state_reset(&st);
  n = record(&t, &st, 0, 96, r, 64);
  CHECK(n >= 4);
  CHECK_EQ(r[0].tick, 0); CHECK_EQ(r[1].tick, 12); CHECK_EQ(r[2].tick, 48); CHECK_EQ(r[3].tick, 60);
  t.timing = 0;
  t.delay = 10;
  gen_state_reset(&st);
  n = record(&t, &st, 0, 96, r, 64);
  CHECK_EQ(n, 4);
  CHECK_EQ(r[0].tick, 10); CHECK_EQ(r[1].tick, 34);
  t.delay = -10;
  gen_state_reset(&st);
  n = record(&t, &st, 0, 96, r, 64);
  CHECK_EQ(r[0].tick, 0);   /* the first note can't be earlier than the start */
  CHECK_EQ(r[1].tick, 14);
  CHECK_EQ(r[2].tick, 38);
  /* lookahead shrinks while playing: no doubled or lost steps */
  t.delay = -10;
  gen_state_reset(&st);
  n = record(&t, &st, 0, 48, r, 64);
  t.delay = 0;
  n += record(&t, &st, 48, 48, r + n, 64);
  CHECK_EQ(n, 4);
  CHECK_EQ(r[2].tick, 38); CHECK_EQ(r[3].tick, 72); /* 48 was decided early */
  t.delay = 0;

  /* probability: deterministic, about the right share, phase selects */
  t.probability = 100;
  gen_state_reset(&st);
  CHECK_EQ(record(&t, &st, 0, 384, r, 64), 0);
  t.probability = -100;
  gen_state_reset(&st);
  CHECK_EQ(record(&t, &st, 0, 384, r, 64), 0);
  t.probability = 30;
  {
    int silenced = 0, differ = 0;
    for(uint32_t p = 0; p < 1000; ++p) {
      int a = gen_prob_silenced(&t, p, 0);
      silenced += a;
      t.prob_phase = 1;
      differ += a != gen_prob_silenced(&t, p, 0);
      t.prob_phase = 0;
      CHECK_EQ(a, gen_prob_silenced(&t, p, 0));
    }
    CHECK(silenced > 250 && silenced < 350);
    CHECK(differ > 100);
  }

  /* negative probability silences the pulse with its repeats, positive
   * silences notes one by one */
  t.repeats = 1;
  t.rep_division = GEN_DIV_1_32;
  t.pulses = 1;
  for(int sign = -1; sign <= 1; sign += 2) {
    int pulses_heard = 0, repeats_heard = 0, orphan = 0;
    t.probability = (int8_t)(50 * sign);
    gen_state_reset(&st);
    n = record(&t, &st, 0, 200 * 384, r, 1100);
    /* pulses on bar starts, repeats 12 ticks later */
    for(i = 0; i < n; ++i) {
      if( r[i].tick % 384 == 0 ) {
        ++pulses_heard;
      } else {
        ++repeats_heard;
        if( i == 0 || r[i-1].tick != r[i].tick - 12 )
          ++orphan; /* repeat without its pulse */
      }
    }
    CHECK(pulses_heard > 70 && pulses_heard < 130);
    if( sign < 0 )
      CHECK_EQ(orphan, 0);
    else
      CHECK(orphan > 20);
    CHECK(repeats_heard > 40);
  }

  /* repeats take the accented velocity of their pulse */
  gen_track_init(&t);
  t.pulses = 16;
  t.repeats = 1;
  t.rep_division = GEN_DIV_1_32;
  t.accent = 100;
  gen_state_reset(&st);
  n = record(&t, &st, 0, 48, r, 64);
  CHECK_EQ(n, 4);
  CHECK_EQ(r[0].velocity, 127); CHECK_EQ(r[1].velocity, 127);
  CHECK_EQ(r[2].velocity, 5);   CHECK_EQ(r[3].velocity, 5);

  /* skipped ticks are caught up */
  gen_track_init(&t);
  t.pulses = 16;
  gen_state_reset(&st);
  {
    gen_event_t ev[32];
    CHECK_EQ(gen_tick(&t, &st, 0, ev, 32), 1);
    CHECK_EQ(gen_tick(&t, &st, 72, ev, 32), 3); /* steps at 24, 48, 72 */
    CHECK_EQ(gen_tick(&t, &st, 100000, ev, 32), 32); /* limited catch up */
  }

  /* sanitize */
  t.groove = 99; t.accent = 120; t.groove_bars = 0; t.timing = -120;
  t.timing_mult = 9; t.delay = 127; t.probability = -128;
  gen_track_sanitize(&t);
  CHECK_EQ(t.groove, GEN_GROOVE_BEAT);
  CHECK_EQ(t.accent, GEN_ACCENT_MAX);
  CHECK_EQ(t.groove_bars, 1);
  CHECK_EQ(t.timing, -GEN_TIMING_MAX);
  CHECK_EQ(t.timing_mult, GEN_TIMING_MULT_MAX);
  CHECK_EQ(t.delay, GEN_DELAY_MAX);
  CHECK_EQ(t.probability, -GEN_PROB_MAX);
}

static void test_params(void)
{
  gen_track_t t, u;
  gen_track_init(&t);
  for(uint8_t id = 0; id < GEN_P_COUNT; ++id) {
    int min, max;
    gen_param_range(id, &min, &max);
    CHECK(min < max);
    CHECK(strlen(gen_param_name(id)) <= 5 && strcmp(gen_param_name(id), "?") != 0);
    /* set/get round trip at both ends */
    u = t;
    gen_param_set(&u, id, max);
    CHECK_EQ(gen_param_get(&u, id), max);
    gen_param_set(&u, id, min - 5);
    CHECK_EQ(gen_param_get(&u, id), min);
  }
  CHECK(strcmp(gen_param_name(GEN_P_COUNT), "?") == 0);
  CHECK_EQ(gen_param_get(&t, GEN_P_PITCH0), 60);
  CHECK_EQ(gen_param_get(&t, GEN_P_COUNT), 0);
  gen_param_set(&t, GEN_P_COUNT, 5); /* ignored */
  CHECK_EQ(sizeof(gen_cycles_t), 6 + 3 * GEN_MAX_CYCLE_EDITS);
}

static void test_cycles(void)
{
  gen_track_t t, e, before, after;
  gen_cycles_t c;
  gen_state_t st;
  rec_t r[256];
  int v, n, i;

  gen_track_init(&t);
  gen_cycles_init(&c);
  CHECK_EQ(c.num_cycles, GEN_DEFAULT_CYCLES);

  /* overrides */
  CHECK_EQ(gen_cycle_get(&c, 1, GEN_P_TRANSPOSE, &v), 0);
  CHECK_EQ(gen_cycle_set(&c, 1, GEN_P_TRANSPOSE, -3), 0);
  CHECK_EQ(gen_cycle_get(&c, 1, GEN_P_TRANSPOSE, &v), 1);
  CHECK_EQ(v, -3);
  CHECK_EQ(gen_cycle_set(&c, 1, GEN_P_TRANSPOSE, 99), 0); /* clamped */
  gen_cycle_get(&c, 1, GEN_P_TRANSPOSE, &v);
  CHECK_EQ(v, GEN_TRANSPOSE_MAX);
  CHECK_EQ(c.count, 1);
  CHECK_EQ(gen_cycle_set(&c, 16, GEN_P_STEPS, 3), -1);
  CHECK_EQ(gen_cycle_set(&c, 0, GEN_P_COUNT, 3), -1);
  gen_cycle_set(&c, 1, GEN_P_TRANSPOSE, 2);

  /* apply */
  CHECK_EQ(gen_cycle_apply(&t, &c, 0, &e), 0);
  CHECK(gen_track_equal(&e, &t));
  CHECK_EQ(gen_cycle_apply(&t, &c, 1, &e), 1);
  CHECK_EQ(e.transpose, 2);
  gen_cycle_set(&c, 2, GEN_P_PULSES, 60); /* sanitized against the steps */
  gen_cycle_apply(&t, &c, 2, &e);
  CHECK_EQ(e.pulses, 16);

  /* playback: one pulse per bar, 4 cycles: notes 60, 62 (+2 steps
   * chromatic), muted, 60 */
  gen_cycle_clear(&c, 2);
  CHECK_EQ(gen_cycle_edits(&c, 2), 0);
  gen_cycle_mute(&c, 2, 1);
  CHECK(gen_cycle_muted(&c, 2));
  CHECK(!gen_cycle_muted(&c, 3));
  t.pulses = 1;
  gen_state_reset(&st);
  {
    gen_event_t ev[8];
    uint8_t notes[16];
    int k = 0;
    for(uint32_t tick = 0; tick < 8 * 384; ++tick) {
      n = gen_tick_cycles(&t, &c, &st, tick, ev, 8);
      for(i = 0; i < n && k < 16; ++i)
        notes[k++] = ev[i].note;
    }
    CHECK_EQ(k, 6);
    CHECK_EQ(notes[0], 60); CHECK_EQ(notes[1], 62); CHECK_EQ(notes[2], 60);
    CHECK_EQ(notes[3], 60); CHECK_EQ(notes[4], 62); CHECK_EQ(notes[5], 60);
    CHECK_EQ(gen_cycle_current(&c, &st), 3);
  }
  gen_cycle_mute(&c, 2, 0);
  CHECK(!gen_cycle_muted(&c, 2));

  /* number of cycles: 2 -> slots 0 1 0 1 */
  c.num_cycles = 2;
  gen_state_reset(&st);
  n = record(&t, &st, 0, 4 * 384, r, 64);  /* without cycles */
  CHECK_EQ(n, 4);
  for(i = 0; i < n; ++i)
    CHECK_EQ(r[i].note, 60);
  gen_state_reset(&st);
  {
    gen_event_t ev[8];
    int k = 0, notes[8];
    for(uint32_t tick = 0; tick < 4 * 384; ++tick) {
      n = gen_tick_cycles(&t, &c, &st, tick, ev, 8);
      for(i = 0; i < n && k < 8; ++i)
        notes[k++] = ev[i].note;
    }
    CHECK_EQ(k, 4);
    CHECK_EQ(notes[1], 62); CHECK_EQ(notes[3], 62);
  }
  c.num_cycles = 4;

  /* a cycle with other steps and division */
  gen_cycles_init(&c);
  gen_cycle_set(&c, 1, GEN_P_STEPS, 8);
  gen_cycle_set(&c, 1, GEN_P_PULSES, 8);
  gen_state_reset(&st);
  {
    gen_event_t ev[8];
    int ons[4] = { 0, 0, 0, 0 };
    for(uint32_t tick = 0; tick < 384 + 8 * 24 + 384; ++tick) {
      uint8_t slot = gen_cycle_current(&c, &st);
      n = gen_tick_cycles(&t, &c, &st, tick, ev, 8);
      (void)slot;
      ons[gen_cycle_current(&c, &st)] += n;
    }
    CHECK_EQ(ons[0], 1);
    CHECK_EQ(ons[1], 8);  /* 8 steps with 8 pulses */
    CHECK_EQ(ons[2], 1);
  }

  /* store: edit in a slot */
  gen_cycles_init(&c);
  gen_track_init(&t);
  gen_cycle_apply(&t, &c, 3, &before);
  after = before;
  after.velocity = 80;
  after.flags = GEN_FLAG_MONO;
  CHECK_EQ(gen_cycle_store(&c, 3, &t, &before, &after), 0);
  CHECK_EQ(gen_cycle_edits(&c, 3), 2);
  gen_cycle_apply(&t, &c, 3, &e);
  CHECK(gen_track_equal(&e, &after));
  /* back to the track's value removes the override */
  before = e;
  after = e;
  after.velocity = 100;
  gen_cycle_store(&c, 3, &t, &before, &after);
  CHECK_EQ(gen_cycle_edits(&c, 3), 1);
  /* pitch menu: stored as a whole, removed as a whole */
  gen_cycle_apply(&t, &c, 3, &before);
  after = before;
  gen_pitch_toggle(&after, 64);
  gen_pitch_toggle(&after, 67);
  gen_cycle_store(&c, 3, &t, &before, &after);
  CHECK_EQ(gen_cycle_edits(&c, 3), 1 + 1 + GEN_MAX_PITCHES);
  gen_cycle_apply(&t, &c, 3, &e);
  CHECK_EQ(e.num_pitches, 3);
  CHECK_EQ(e.pitches[2], 67);
  CHECK_EQ(gen_cycle_copy(&c, 3, 5), 0);
  before = e;
  after = e;
  after.num_pitches = 1;
  after.pitches[1] = after.pitches[2] = 0;
  gen_cycle_store(&c, 3, &t, &before, &after);
  CHECK_EQ(gen_cycle_edits(&c, 3), 1);
  CHECK_EQ(gen_cycle_edits(&c, 5), 1 + 1 + GEN_MAX_PITCHES); /* the copy stays */
  /* harmony in a slot: chord changes only there */
  gen_cycle_apply(&t, &c, 5, &before);
  after = before;
  gen_harmony(&after, 1);
  gen_cycle_store(&c, 5, &t, &before, &after);
  gen_cycle_apply(&t, &c, 5, &e);
  CHECK_EQ(e.pitches[0], 61);  /* chromatic: C -> C# */
  gen_cycle_apply(&t, &c, 0, &e);
  CHECK_EQ(e.num_pitches, 1);

  /* follow: relative edit outside of cycle edit */
  gen_cycles_init(&c);
  gen_track_init(&t);
  gen_cycle_set(&c, 1, GEN_P_VELOCITY, 120);
  gen_cycle_set(&c, 2, GEN_P_VELOCITY, 50);
  gen_cycle_set(&c, 2, GEN_P_FLAGS, GEN_FLAG_DOWN);
  gen_cycle_set(&c, 2, GEN_P_TRANSPOSE, -5);
  before = t;
  t.velocity = 110;
  t.flags = GEN_FLAG_MONO;
  t.transpose = -2;
  gen_cycles_follow(&c, &before, &t);
  gen_cycle_get(&c, 1, GEN_P_VELOCITY, &v); CHECK_EQ(v, 127);  /* clamped */
  gen_cycle_get(&c, 2, GEN_P_VELOCITY, &v); CHECK_EQ(v, 60);
  gen_cycle_get(&c, 2, GEN_P_FLAGS, &v);    CHECK_EQ(v, GEN_FLAG_DOWN | GEN_FLAG_MONO);
  gen_cycle_get(&c, 2, GEN_P_TRANSPOSE, &v); CHECK_EQ(v, -7);

  /* clear a parameter in all slots */
  gen_cycle_clear_param(&c, GEN_P_VELOCITY);
  CHECK_EQ(gen_cycle_get(&c, 1, GEN_P_VELOCITY, &v), 0);
  CHECK_EQ(gen_cycle_get(&c, 2, GEN_P_VELOCITY, &v), 0);
  CHECK_EQ(gen_cycle_edits(&c, 2), 2);

  /* pool limits */
  gen_cycles_init(&c);
  for(i = 0; i < GEN_MAX_CYCLE_EDITS; ++i)
    CHECK_EQ(gen_cycle_set(&c, (uint8_t)(i % 16), (uint8_t)(i / 16), 1), 0);
  CHECK_EQ(gen_cycle_set(&c, 0, GEN_P_DELAY, 1), -1);
  CHECK_EQ(gen_cycle_set(&c, 0, GEN_P_STEPS, 9), 0);  /* existing: ok */
  CHECK_EQ(gen_cycle_copy(&c, 0, 1), 0);               /* same size */
  gen_cycle_clear(&c, 2);
  gen_cycle_clear(&c, 3);
  CHECK_EQ(c.count, GEN_MAX_CYCLE_EDITS - 6);
  CHECK_EQ(gen_cycle_copy(&c, 0, 2), 0);
  CHECK_EQ(gen_cycle_copy(&c, 0, 3), 0);
  CHECK_EQ(gen_cycle_copy(&c, 0, 3), 0);
  gen_cycle_clear(&c, 4);
  CHECK_EQ(gen_cycle_set(&c, 4, GEN_P_DELAY, 1), 0);
  CHECK_EQ(gen_cycle_set(&c, 5, GEN_P_DELAY, 1), 0);
  CHECK_EQ(gen_cycle_set(&c, 6, GEN_P_DELAY, 1), 0);
  CHECK_EQ(gen_cycle_copy(&c, 0, 4), -1);              /* 3 more needed, 2 free */

  /* sanitize: garbage from storage */
  memset(&c, 0xee, sizeof(c));
  gen_cycles_sanitize(&c);
  CHECK_EQ(c.version, GEN_CYCLES_VERSION);
  CHECK_EQ(c.count, 0);
  CHECK_EQ(c.num_cycles, GEN_DEFAULT_CYCLES);
  gen_cycles_init(&c);
  c.num_cycles = 0;
  c.count = 3;
  c.edit[0][0] = 1;  c.edit[0][1] = GEN_P_STEPS; c.edit[0][2] = 4;
  c.edit[1][0] = 17; c.edit[1][1] = GEN_P_STEPS; c.edit[1][2] = 4;
  c.edit[2][0] = 2;  c.edit[2][1] = 200;         c.edit[2][2] = 4;
  gen_cycles_sanitize(&c);
  CHECK_EQ(c.num_cycles, 1);
  CHECK_EQ(c.count, 1);
  /* playback is safe with unsanitized data */
  memset(&c, 0xff, sizeof(c));
  gen_track_init(&t);
  t.pulses = 4;
  gen_state_reset(&st);
  {
    gen_event_t ev[8];
    for(uint32_t tick = 0; tick < 2000; ++tick)
      gen_tick_cycles(&t, &c, &st, tick, ev, 8);
  }
}

typedef struct { uint32_t tick, loops; uint8_t note, velocity; uint16_t length; } rrec_t;

static int record_full(const gen_track_t *t, const gen_cycles_t *c, gen_random_t *r,
                       gen_state_t *st, uint32_t ticks, rrec_t *rec, int max)
{
  gen_event_t ev[32];
  int n = 0;
  for(uint32_t tick = 0; tick < ticks; ++tick) {
    int k = gen_tick_full(t, c, r, NULL, st, tick, ev, 32);
    for(int i = 0; i < k && n < max; ++i) {
      rec[n].tick = tick + ev[i].offset;
      rec[n].loops = st->loops;
      rec[n].note = ev[i].note;
      rec[n].velocity = ev[i].velocity;
      rec[n].length = ev[i].length;
      ++n;
    }
  }
  return n;
}

static void test_random(void)
{
  static gen_random_t r, r2;
  static rrec_t a[512], b[512];
  gen_track_t t;
  gen_state_t st;
  gen_cycles_t c;
  int n, m, i;

  gen_random_init(&r);
  CHECK_EQ(r.version, GEN_RANDOM_VERSION);
  CHECK_EQ(r.rate, GEN_DIV_1_16);
  CHECK_EQ(gen_random_active(&r), 0);
  CHECK_EQ(sizeof(gen_random_t), 6 + GEN_R_COUNT * (4 + GEN_LANE_STEPS));
  for(uint8_t k = 0; k < GEN_R_COUNT; ++k) {
    CHECK(strlen(gen_random_name(k)) <= 5);
    CHECK_EQ(r.lane[k].target, k);
  }
  CHECK(strcmp(gen_random_name(GEN_R_COUNT), "?") == 0);
  CHECK(gen_random_is_cycle(GEN_R_SCALE) && !gen_random_is_cycle(GEN_R_SUSTAIN));

  /* lanes from the seed: deterministic, other seed -> other values */
  gen_random_init(&r2);
  CHECK(memcmp(&r, &r2, sizeof(r)) == 0);
  gen_random_reseed(&r2, 77);
  CHECK(memcmp(r.lane[0].value, r2.lane[0].value, GEN_LANE_STEPS) != 0);
  {
    int lo = 0, hi = 0; /* values spread over the range */
    for(i = 0; i < GEN_LANE_STEPS * GEN_R_COUNT; ++i) {
      uint8_t v = r.lane[i / GEN_LANE_STEPS].value[i % GEN_LANE_STEPS];
      lo += v < 64;
      hi += v >= 192;
    }
    CHECK(lo > 20 && hi > 20);
  }

  /* amount, phase */
  gen_random_set_amount(&r, GEN_R_PITCH, 150);
  CHECK_EQ(gen_random_amount(&r, GEN_R_PITCH), 100);
  gen_random_set_amount(&r, GEN_R_PITCH, -150);
  CHECK_EQ(gen_random_amount(&r, GEN_R_PITCH), -100);
  CHECK_EQ(gen_random_active(&r), 1);
  gen_random_set_amount(&r, GEN_R_PITCH, 0);
  CHECK_EQ(gen_random_active(&r), 0);
  r.lane[GEN_R_PITCH].phase = 3;
  CHECK_EQ(gen_random_value(&r, GEN_R_PITCH, 0), r.lane[GEN_R_PITCH].value[3]);
  CHECK_EQ(gen_random_value(&r, GEN_R_PITCH, 14), r.lane[GEN_R_PITCH].value[1]);
  r.lane[GEN_R_PITCH].phase = 0;

  /* without active lanes: the same as gen_tick() */
  gen_track_init(&t);
  t.pulses = 5;
  gen_state_reset(&st);
  n = record_full(&t, NULL, &r, &st, 4 * 384, a, 512);
  gen_state_reset(&st);
  m = record_full(&t, NULL, NULL, &st, 4 * 384, b, 512);
  CHECK_EQ(n, m);
  for(i = 0; i < n && i < m; ++i)
    CHECK(a[i].tick == b[i].tick && a[i].note == b[i].note && a[i].velocity == b[i].velocity);

  /* velocity, mono (-): all notes of a loop the same, from the lane value */
  gen_track_init(&t);
  t.pulses = 4;
  gen_pitch_toggle(&t, 64);
  gen_pitch_toggle(&t, 67);
  gen_random_init(&r);
  gen_random_set_amount(&r, GEN_R_VELOCITY, -100);
  gen_state_reset(&st);
  n = record_full(&t, NULL, &r, &st, 4 * 384, a, 512);
  CHECK_EQ(n, 4 * 4 * 3);
  for(i = 0; i < n; ++i) {
    int v = r.lane[GEN_R_VELOCITY].value[a[i].loops];
    int expect = 100 - 100 * v * 100 / 25500;
    if( expect < 1 ) expect = 1;
    CHECK_EQ(a[i].velocity, expect);
  }
  /* poly (+): the notes of a chord differ */
  gen_random_set_amount(&r, GEN_R_VELOCITY, 100);
  gen_state_reset(&st);
  n = record_full(&t, NULL, &r, &st, 4 * 384, a, 512);
  {
    int differ = 0;
    for(i = 0; i + 2 < n; i += 3)
      differ += a[i].velocity != a[i+1].velocity || a[i].velocity != a[i+2].velocity;
    CHECK(differ > 8);
  }
  /* the same again: deterministic */
  gen_state_reset(&st);
  m = record_full(&t, NULL, &r, &st, 4 * 384, b, 512);
  CHECK_EQ(n, m);
  for(i = 0; i < n && i < m; ++i)
    CHECK_EQ(a[i].velocity, b[i].velocity);

  /* pitch, mono: chord moved by the same scale steps (chromatic) */
  gen_random_set_amount(&r, GEN_R_VELOCITY, 0);
  gen_random_set_amount(&r, GEN_R_PITCH, -100);
  gen_state_reset(&st);
  n = record_full(&t, NULL, &r, &st, 4 * 384, a, 512);
  CHECK_EQ(n, 48);
  for(i = 0; i < n; i += 3) {
    int sh = (r.lane[GEN_R_PITCH].value[a[i].loops] - 128) * 100 * 7 / (128 * 100);
    CHECK_EQ(a[i].note, 60 + sh);
    CHECK_EQ(a[i+1].note, 64 + sh);
    CHECK_EQ(a[i+2].note, 67 + sh);
  }

  /* steps (-): the loops get shorter, 16 pulses -> one note per step */
  gen_track_init(&t);
  t.pulses = 16;
  gen_random_init(&r);
  gen_random_set_amount(&r, GEN_R_STEPS, -100);
  gen_state_reset(&st);
  n = record_full(&t, NULL, &r, &st, 6 * 384, a, 512);
  {
    int per_loop[8] = { 0 };
    for(i = 0; i < n; ++i)
      if( a[i].loops < 8 )
        ++per_loop[a[i].loops];
    for(i = 0; i < 4; ++i) {
      int v = r.lane[GEN_R_STEPS].value[i];
      CHECK_EQ(per_loop[i], 16 - v * 100 * 15 / 25500);
    }
  }

  /* timing (rate lane, +): notes later by up to 1/32, never earlier;
   * sustain: shorter */
  gen_track_init(&t);
  t.pulses = 16;
  gen_random_init(&r);
  gen_random_set_amount(&r, GEN_R_TIMING, 100);
  gen_random_set_amount(&r, GEN_R_SUSTAIN, -100);
  gen_state_reset(&st);
  n = record_full(&t, NULL, &r, &st, 2 * 384, a, 512);
  CHECK_EQ(n, 32);
  {
    int later = 0, shorter = 0;
    for(i = 0; i < n; ++i) {
      int dt = (int)a[i].tick - i * 24;
      CHECK(dt >= 0 && dt <= GEN_PPQN / 8);
      later += dt > 0;
      shorter += a[i].length < gen_gate_length(&t);
      /* mono sustain: lane step i (rate 1/16) */
      CHECK_EQ(a[i].length, (uint16_t)(gen_gate_length(&t) - gen_gate_length(&t) * r.lane[GEN_R_SUSTAIN].value[i % 16] * 100 / 25500 < 1 ? 1 :
                gen_gate_length(&t) - gen_gate_length(&t) * r.lane[GEN_R_SUSTAIN].value[i % 16] * 100 / 25500));
    }
    CHECK(later > 16 && shorter > 16);
  }

  /* accent with slew: rate 1/4, steps of 1/16 glide from the previous lane
   * value to the current one */
  gen_random_init(&r);
  r.rate = GEN_DIV_1_4;
  gen_random_set_amount(&r, GEN_R_ACCENT, -100);
  r.lane[GEN_R_ACCENT].slew = 100;
  memset(r.lane[GEN_R_ACCENT].value, 128, GEN_LANE_STEPS); /* +0 */
  t.velocity = 60;
  r.lane[GEN_R_ACCENT].value[1] = 255;                      /* +63 */
  gen_state_reset(&st);
  n = record_full(&t, NULL, &r, &st, 384, a, 512);
  CHECK_EQ(n, 16);
  CHECK_EQ(a[0].velocity, 60); CHECK_EQ(a[3].velocity, 60);
  CHECK_EQ(a[4].velocity, 60);                  /* glide starts at the old value */
  CHECK_EQ(a[5].velocity, 60 + 15);
  CHECK_EQ(a[6].velocity, 60 + 31);
  CHECK_EQ(a[7].velocity, 60 + 47);
  CHECK_EQ(a[8].velocity, 60 + 63);             /* lane step 2 starts at 255 */
  CHECK(a[9].velocity < a[8].velocity);         /* and glides back to 128 */

  /* evolution: 0 = lanes stay, 100 = new values while playing */
  gen_random_init(&r);
  gen_random_set_amount(&r, GEN_R_ACCENT, 50);
  r2 = r;
  gen_state_reset(&st);
  record_full(&t, NULL, &r, &st, 4 * 384, a, 512);
  CHECK(memcmp(&r, &r2, sizeof(r)) == 0);
  r.evolution = 100;
  r2 = r;
  gen_state_reset(&st);
  n = record_full(&t, NULL, &r, &st, 4 * 384, a, 512);
  CHECK(memcmp(r.lane[GEN_R_ACCENT].value, r2.lane[GEN_R_ACCENT].value, GEN_LANE_STEPS) != 0);
  CHECK(memcmp(r.lane[GEN_R_PITCH].value, r2.lane[GEN_R_PITCH].value, GEN_LANE_STEPS) == 0); /* inactive */
  /* reproducible from the same start */
  {
    gen_random_t r3 = r2;
    gen_state_reset(&st);
    m = record_full(&t, NULL, &r3, &st, 4 * 384, b, 512);
    CHECK_EQ(n, m);
    for(i = 0; i < n && i < m; ++i)
      CHECK_EQ(a[i].velocity, b[i].velocity);
    CHECK(memcmp(&r3, &r, sizeof(r)) == 0);
  }

  /* cycles: + always skip (values 255): slots 0 2 0 2; - repeat: 0 0 0 0 */
  gen_track_init(&t);
  t.pulses = 1;
  gen_cycles_init(&c);
  for(uint8_t k = 0; k < 4; ++k)
    gen_cycle_set(&c, k, GEN_P_TRANSPOSE, k);
  for(int pass = 0; pass < 2; ++pass) {
    gen_random_init(&r);
    gen_random_set_amount(&r, GEN_R_CYCLES, pass ? -100 : 100);
    memset(r.lane[GEN_R_CYCLES].value, 255, GEN_LANE_STEPS);
    gen_state_reset(&st);
    n = record_full(&t, &c, &r, &st, 4 * 384, a, 512);
    CHECK_EQ(n, 4);
    for(i = 0; i < n; ++i)
      CHECK_EQ(a[i].note, 60 + (pass ? 0 : (i & 1) * 2));
  }

  /* division (+, values 255): x2 or /2 each loop; (-): straight <-> triplet */
  gen_track_init(&t);
  t.pulses = 16;
  gen_random_init(&r);
  gen_random_set_amount(&r, GEN_R_DIVISION, -100);
  memset(r.lane[GEN_R_DIVISION].value, 255, GEN_LANE_STEPS);
  gen_state_reset(&st);
  n = record_full(&t, NULL, &r, &st, 2 * 384, a, 512);
  CHECK(n >= 17);
  CHECK_EQ(a[1].tick - a[0].tick, GEN_PPQN / 6);  /* 1/16 -> 1/24 */
  gen_random_set_amount(&r, GEN_R_DIVISION, 100);
  gen_state_reset(&st);
  n = record_full(&t, NULL, &r, &st, 4 * 384, a, 512);
  {
    /* within a loop all steps have the same length, x2 or /2 */
    int fast = 0, slow = 0;
    uint32_t len = 0;
    for(i = 0; i + 1 < n; ++i) {
      uint32_t d = a[i+1].tick - a[i].tick;
      if( a[i].loops != a[i+1].loops ) {
        len = 0;
        continue;
      }
      if( len == 0 ) {
        len = d;
        CHECK(d == GEN_PPQN / 8 || d == GEN_PPQN / 2);
        fast += d == GEN_PPQN / 8;
        slow += d == GEN_PPQN / 2;
      }
      CHECK_EQ(d, len);
    }
    CHECK(fast > 0 && slow > 0);
  }

  /* scale (-, 255): C major -> A minor */
  gen_track_init(&t);
  t.scale = GEN_SCALE_MAJOR;
  t.pulses = 1;
  gen_random_init(&r);
  gen_random_set_amount(&r, GEN_R_SCALE, -100);
  memset(r.lane[GEN_R_SCALE].value, 255, GEN_LANE_STEPS);
  gen_random_set_amount(&r, GEN_R_PITCH, -100);
  memset(r.lane[GEN_R_PITCH].value, 128 + 37, GEN_LANE_STEPS); /* +2 scale steps */
  gen_state_reset(&st);
  n = record_full(&t, NULL, &r, &st, 384, a, 512);
  CHECK_EQ(n, 1);
  CHECK_EQ(a[0].note, 63);  /* C minor (parallel key); +2 steps: D, Eb */

  /* minor -> parallel major: C minor, +2 steps from C: D, E (minor: Eb) */
  t.scale = GEN_SCALE_MINOR;
  gen_state_reset(&st);
  n = record_full(&t, NULL, &r, &st, 384, a, 512);
  CHECK_EQ(n, 1);
  CHECK_EQ(a[0].note, 64);
  /* the change is audible: chords with the lane differ from without */
  {
    gen_random_t r_off = r;
    rrec_t off_rec[512];
    int nb, differ = 0;
    t.scale = GEN_SCALE_MAJOR;
    t.pulses = 16;
    t.num_pitches = 3;
    t.pitches[0] = 60; t.pitches[1] = 64; t.pitches[2] = 69;
    gen_random_set_amount(&r_off, GEN_R_SCALE, 0);
    gen_state_reset(&st);
    n = record_full(&t, NULL, &r, &st, 384, a, 512);
    gen_state_reset(&st);
    nb = record_full(&t, NULL, &r_off, &st, 384, off_rec, 512);
    CHECK_EQ(n, nb);
    for(i = 0; i < n && i < nb; ++i)
      differ += a[i].note != off_rec[i].note;
    CHECK(differ > 0);
    t.pulses = 1;
    t.num_pitches = 1;
  }

  /* repeats (+): more repeats; voicing (+) */
  gen_track_init(&t);
  t.pulses = 1;
  t.repeats = 1;
  gen_random_init(&r);
  gen_random_set_amount(&r, GEN_R_REPEATS, 100);
  memset(r.lane[GEN_R_REPEATS].value, 255, GEN_LANE_STEPS);
  gen_state_reset(&st);
  n = record_full(&t, NULL, &r, &st, 384, a, 512);
  CHECK_EQ(n, 1 + 1 + 16);

  /* garbage */
  memset(&r, 0xff, sizeof(r));
  gen_random_sanitize(&r);
  CHECK_EQ(r.version, GEN_RANDOM_VERSION);
  CHECK_EQ(gen_random_active(&r), 0);
  memset(&r, 0xff, sizeof(r));
  r.version = GEN_RANDOM_VERSION;
  gen_random_sanitize(&r);
  CHECK_EQ(gen_random_amount(&r, 0), -1);
  CHECK(r.lane[3].phase < 16 && r.lane[3].slew <= 100 && r.rate == GEN_DIV_1_16 && r.evolution == 100);
  /* playback is safe with unsanitized data */
  memset(&r, 0x9c, sizeof(r));
  gen_track_init(&t);
  t.pulses = 7;
  t.repeats = 3;
  gen_cycles_init(&c);
  gen_state_reset(&st);
  record_full(&t, &c, &r, &st, 3000, a, 512);
}

static int record_locks(const gen_track_t *t, const gen_locks_t *l, gen_state_t *st,
                        uint32_t ticks, rrec_t *rec, int max)
{
  gen_event_t ev[32];
  int n = 0;
  for(uint32_t tick = 0; tick < ticks; ++tick) {
    int k = gen_tick_full(t, NULL, NULL, l, st, tick, ev, 32);
    for(int i = 0; i < k && n < max; ++i) {
      rec[n].tick = tick + ev[i].offset;
      rec[n].loops = (uint32_t)st->pos;   /* the step */
      rec[n].note = ev[i].note;
      rec[n].velocity = ev[i].velocity;
      rec[n].length = ev[i].length;
      ++n;
    }
  }
  return n;
}

static void test_locks(void)
{
  static gen_locks_t l;
  static rrec_t a[512];
  gen_track_t t, e, before, after;
  gen_state_t st;
  int n, i, v;

  CHECK_EQ(sizeof(gen_locks_t), 4 + GEN_MAX_STEPS / 8 + 3 * GEN_MAX_LOCKS);
  gen_locks_init(&l);
  CHECK_EQ(l.version, GEN_LOCKS_VERSION);

  /* lockable parameters */
  CHECK(gen_lockable(GEN_P_VELOCITY) && gen_lockable(GEN_P_TRANSPOSE) && gen_lockable(GEN_P_PITCH0 + 7));
  CHECK(gen_lockable(GEN_P_NUM_PITCHES) && gen_lockable(GEN_P_REPEATS));
  CHECK(!gen_lockable(GEN_P_STEPS) && !gen_lockable(GEN_P_DIVISION) && !gen_lockable(GEN_P_TIMING));
  CHECK(!gen_lockable(GEN_P_DELAY) && !gen_lockable(GEN_P_PHRASE) && !gen_lockable(GEN_P_COUNT));
  CHECK_EQ(gen_lock_set(&l, 3, GEN_P_STEPS, 4), -2);
  CHECK_EQ(gen_lock_set(&l, 64, GEN_P_VELOCITY, 4), -1);
  CHECK_EQ(l.count, 0);

  /* step 4 louder and transposed, step 8 a chord */
  gen_track_init(&t);
  t.pulses = 16;
  CHECK_EQ(gen_lock_set(&l, 4, GEN_P_VELOCITY, 30), 0);
  CHECK_EQ(gen_lock_set(&l, 4, GEN_P_TRANSPOSE, 5), 0);
  gen_lock_apply(&t, &l, 8, &before);
  after = before;
  gen_pitch_toggle(&after, 64);
  CHECK_EQ(gen_lock_store(&l, 8, &t, &before, &after), 0);
  CHECK_EQ(gen_lock_count(&l, 4), 2);
  CHECK_EQ(gen_lock_count(&l, 8), 1 + GEN_MAX_PITCHES);
  CHECK(gen_lock_get(&l, 4, GEN_P_VELOCITY, &v) && v == 30);
  gen_state_reset(&st);
  n = record_locks(&t, &l, &st, 384, a, 512);
  CHECK_EQ(n, 17);
  for(i = 0; i < n; ++i) {
    int step = (int)a[i].loops;
    if( step == 4 ) {
      CHECK_EQ(a[i].velocity, 30);
      CHECK_EQ(a[i].note, 65);
    } else if( step == 8 ) {
      CHECK(a[i].note == 60 || a[i].note == 64);
      CHECK_EQ(a[i].velocity, 100);
    } else {
      CHECK_EQ(a[i].velocity, 100);
      CHECK_EQ(a[i].note, 60);
    }
  }

  /* not lockable: not stored, -2 */
  gen_lock_apply(&t, &l, 2, &before);
  after = before;
  after.steps = 8;
  after.sustain = 10;
  CHECK_EQ(gen_lock_store(&l, 2, &t, &before, &after), -2);
  CHECK_EQ(gen_lock_count(&l, 2), 1);
  gen_lock_apply(&t, &l, 2, &e);
  CHECK_EQ(e.steps, 16);
  CHECK_EQ(e.sustain, 10);

  /* repeats of a locked step use its locks until the next step */
  gen_locks_init(&l);
  gen_track_init(&t);
  t.pulses = 4;              /* steps 0 4 8 12 */
  gen_lock_set(&l, 0, GEN_P_REPEATS, 3);
  gen_lock_set(&l, 0, GEN_P_REP_DIVISION, GEN_DIV_1_32);
  gen_state_reset(&st);
  n = record_locks(&t, &l, &st, 384, a, 512);
  CHECK_EQ(n, 4 + 3);
  CHECK_EQ(a[1].tick, 12); CHECK_EQ(a[3].tick, 36); CHECK_EQ(a[4].tick, 96);

  /* follow, copy, clear */
  gen_locks_init(&l);
  gen_track_init(&t);
  gen_lock_set(&l, 1, GEN_P_VELOCITY, 50);
  before = t;
  t.velocity = 90;
  gen_locks_follow(&l, &before, &t);
  gen_lock_get(&l, 1, GEN_P_VELOCITY, &v);
  CHECK_EQ(v, 40);
  CHECK_EQ(gen_lock_copy(&l, 1, 9), 0);
  CHECK_EQ(gen_lock_count(&l, 9), 1);
  gen_lock_clear(&l, 1);
  CHECK_EQ(gen_lock_count(&l, 1), 0);
  gen_lock_clear_param(&l, GEN_P_VELOCITY);
  CHECK_EQ(l.count, 0);

  /* retrigger: step 8 restarts the style (Ramp over a 4-note menu) */
  gen_locks_init(&l);
  gen_track_init(&t);
  t.pulses = 16;
  t.style = GEN_STYLE_RAMP;
  t.flags = GEN_FLAG_MONO;
  gen_pitch_toggle(&t, 62);
  gen_pitch_toggle(&t, 64);
  gen_pitch_toggle(&t, 67);
  gen_retrig_set(&l, 6, 1);
  CHECK(gen_retrig(&l, 6) && !gen_retrig(&l, 5));
  gen_state_reset(&st);
  n = record_locks(&t, &l, &st, 2 * 384, a, 512);
  CHECK_EQ(n, 32);
  CHECK_EQ(a[6].note, a[0].note);
  CHECK_EQ(a[7].note, a[1].note);
  CHECK_EQ(a[22].note, a[6].note);   /* again in loop 2 */
  {
    int differ = 0;  /* without the retrigger the ramp goes on */
    gen_locks_init(&l);
    gen_state_reset(&st);
    record_locks(&t, &l, &st, 384, a + 64, 64);
    for(i = 6; i < 16; ++i)
      differ += a[64 + i].note != a[i].note;
    CHECK(differ > 0);
  }
  gen_retrig_set(&l, 6, 1);
  gen_retrig_set(&l, 6, 0);
  CHECK(!gen_retrig(&l, 6));

  /* retrigger restarts the phrase: offsets of steps 8.. = those of 0.. */
  gen_track_init(&t);
  t.pulses = 16;
  t.phrase = GEN_PHRASE_SAW;
  t.range = 7;
  t.phrase_bars = 1;
  gen_locks_init(&l);
  gen_retrig_set(&l, 8, 1);
  gen_state_reset(&st);
  n = record_locks(&t, &l, &st, 384, a, 512);
  CHECK_EQ(n, 16);
  CHECK(a[7].note > a[0].note);
  for(i = 0; i < 8; ++i)
    CHECK_EQ(a[8 + i].note, a[i].note);
  CHECK_EQ(gen_rel_tick(&st, 400), 400u - 8u * 24u);

  /* garbage */
  memset(&l, 0xff, sizeof(l));
  gen_locks_sanitize(&l);
  CHECK_EQ(l.version, GEN_LOCKS_VERSION);
  CHECK_EQ(l.count, 0);
  gen_locks_init(&l);
  l.count = 3;
  l.lock[0][0] = 1;  l.lock[0][1] = GEN_P_VELOCITY; l.lock[0][2] = 9;
  l.lock[1][0] = 1;  l.lock[1][1] = GEN_P_STEPS;    l.lock[1][2] = 9;  /* not lockable */
  l.lock[2][0] = 99; l.lock[2][1] = GEN_P_VELOCITY; l.lock[2][2] = 9;  /* no step */
  gen_locks_sanitize(&l);
  CHECK_EQ(l.count, 1);
  memset(&l, 0xa7, sizeof(l));
  gen_track_init(&t);
  t.pulses = 9;
  gen_state_reset(&st);
  record_locks(&t, &l, &st, 3000, a, 512);
}

static void test_kind_storage(void)
{
  gen_track_t t, u;
  uint8_t buf[GEN_PACKED_SIZE];
  gen_track_init(&t);
  CHECK_EQ(t.kind, GEN_KIND_NOTE);
  t.kind = GEN_KIND_FX;
  u = t;
  u.kind = GEN_KIND_CC;
  CHECK(!gen_track_equal(&t, &u));
  CHECK_EQ(gen_track_pack(&t, buf, sizeof(buf)), GEN_PACKED_SIZE);
  CHECK_EQ(buf[0], GEN_PACK_VERSION);
  CHECK_EQ(gen_track_unpack(&u, buf, sizeof(buf)), 0);
  CHECK(gen_track_equal(&t, &u));
  /* version 6 blocks: note tracks */
  buf[0] = 6;
  CHECK_EQ(gen_track_unpack(&u, buf, GEN_PACKED_SIZE_V6), 0);
  CHECK_EQ(u.kind, GEN_KIND_NOTE);
  buf[0] = 7;
  CHECK_EQ(gen_track_unpack(&u, buf, GEN_PACKED_SIZE_V6), -1);
  buf[62] = 9;
  CHECK_EQ(gen_track_unpack(&u, buf, sizeof(buf)), 0);
  CHECK_EQ(u.kind, GEN_KIND_NOTE);
}

static int cc_run(gen_cc_t *c, gen_cc_state_t *st, uint32_t from, uint32_t to,
                  gen_cc_event_t *all, int max, uint32_t *ticks)
{
  gen_cc_event_t ev[GEN_CC_KNOBS];
  int n = 0;
  for(uint32_t tick = from; tick < to; ++tick) {
    int k = gen_cc_tick(c, st, tick, ev, GEN_CC_KNOBS);
    for(int i = 0; i < k && n < max; ++i) {
      if( ticks ) ticks[n] = tick;
      all[n++] = ev[i];
    }
  }
  return n;
}

static void test_cc(void)
{
  static gen_cc_t c, c2;
  static gen_cc_event_t ev[1024];
  static uint32_t at[1024];
  gen_cc_state_t st;
  int n, i;

  CHECK_EQ(sizeof(gen_cc_t), 6 + GEN_CC_KNOBS * (3 + 4 + GEN_LANE_STEPS));
  gen_cc_init(&c);
  CHECK_EQ(c.knob[0].cc, 70);
  CHECK_EQ(c.knob[13].cc, 83);
  CHECK_EQ(c.knob[5].value, 64);

  /* nothing to send without presets and lanes */
  gen_cc_state_reset(&st);
  CHECK_EQ(cc_run(&c, &st, 0, 2 * 384, ev, 1024, NULL), 0);

  /* presets: sent once at the start */
  c.knob[2].flags = GEN_CC_PRESET;
  c.knob[2].value = 100;
  c.knob[9].flags = GEN_CC_PRESET;
  c.knob[9].cc = 7;
  c.knob[9].value = 3;
  gen_cc_state_reset(&st);
  n = cc_run(&c, &st, 0, 384, ev, 1024, NULL);
  CHECK_EQ(n, 2);
  CHECK(ev[0].cc == 72 && ev[0].value == 100);
  CHECK(ev[1].cc == 7 && ev[1].value == 3);

  /* a lane: a new value per rate step (1/16 = 24 ticks), +/-64 at 100 % */
  gen_cc_init(&c);
  c.knob[0].lane.amount = 100;
  gen_cc_state_reset(&st);
  n = cc_run(&c, &st, 0, 384, ev, 1024, at);
  CHECK(n >= 12 && n <= 16);
  for(i = 0; i < n; ++i) {
    int lv = c.knob[0].lane.value[at[i] / 24 % 16];
    int expect = 64 + (lv - 128) * 100 * 64 / 12800;
    CHECK_EQ(ev[i].cc, 70);
    CHECK_EQ(ev[i].value, expect < 0 ? 0 : (expect > 127 ? 127 : expect));
    CHECK_EQ(at[i] % 24, 0u);
  }
  /* inverted (-): mirrored around the knob value (+/-1 rounding) */
  {
    int up, down;
    c.knob[0].lane.amount = 50;
    up = gen_cc_output(&c, &st, 0, 0);
    c.knob[0].lane.amount = (uint8_t)(int8_t)-50;
    down = gen_cc_output(&c, &st, 0, 0);
    CHECK(up != 64);
    CHECK(up - 64 == 64 - down || up - 64 == 64 - down + 1 || up - 64 == 64 - down - 1);
  }
  /* slew: values in between, at most every GEN_CC_RES ticks */
  gen_cc_init(&c);
  c.knob[1].lane.amount = 100;
  c.knob[1].lane.slew = 100;
  gen_cc_state_reset(&st);
  n = cc_run(&c, &st, 0, 384, ev, 1024, at);
  CHECK(n > 40);
  for(i = 1; i < n; ++i)
    CHECK(at[i] - at[i-1] >= GEN_CC_RES);
  /* touch: the value to send now, not sent again by the lane */
  gen_cc_init(&c);
  gen_cc_state_reset(&st);
  c.knob[4].value = 99;
  CHECK_EQ(gen_cc_touch(&c, &st, 4, 0), 99);
  CHECK_EQ(st.last[4], 99);
  CHECK_EQ(gen_cc_touch(&c, &st, 14, 0), 0);
  /* evolution: deterministic, 0 = unchanged */
  gen_cc_init(&c);
  c.knob[3].lane.amount = 80;
  c2 = c;
  gen_cc_state_reset(&st);
  cc_run(&c, &st, 0, 4 * 384, ev, 1024, NULL);
  CHECK(memcmp(&c, &c2, sizeof(c)) == 0);
  c.evolution = 100;
  c2 = c;
  gen_cc_state_reset(&st);
  cc_run(&c, &st, 0, 4 * 384, ev, 1024, NULL);
  CHECK(memcmp(c.knob[3].lane.value, c2.knob[3].lane.value, 16) != 0);
  CHECK(memcmp(c.knob[2].lane.value, c2.knob[2].lane.value, 16) == 0);
  /* reseed */
  memcpy(&c2, &c, sizeof(c));
  gen_cc_reseed(&c, 999);
  CHECK(memcmp(c.knob[0].lane.value, c2.knob[0].lane.value, 16) != 0);
  /* garbage */
  memset(&c, 0xff, sizeof(c));
  gen_cc_sanitize(&c);
  CHECK_EQ(c.version, GEN_CC_VERSION);
  CHECK_EQ(c.knob[0].cc, 70);
  memset(&c, 0xe7, sizeof(c));
  c.version = GEN_CC_VERSION;
  gen_cc_sanitize(&c);
  CHECK(c.knob[1].cc < 128 && c.knob[1].value < 128 && c.rate == GEN_DIV_1_16 && c.evolution == 100);
  CHECK_EQ(c.knob[1].flags, GEN_CC_PRESET);
  memset(&c, 0x91, sizeof(c));
  gen_cc_state_reset(&st);
  n = cc_run(&c, &st, 0, 3000, ev, 1024, NULL);
  for(i = 0; i < n; ++i)
    CHECK(ev[i].cc < 128 && ev[i].value < 128);
  /* catch up after a jump */
  gen_cc_init(&c);
  c.knob[0].lane.amount = 100;
  gen_cc_state_reset(&st);
  gen_cc_tick(&c, &st, 0, ev, 14);
  n = gen_cc_tick(&c, &st, 100000, ev, 14);
  CHECK(n <= 14);
}

static void test_fx(void)
{
  gen_fx_t fx;
  gen_track_t t, e;
  gen_state_t st;
  gen_event_t ev[32];
  uint8_t notes[12] = { 67, 60, 64, 60, 72, 74, 76, 77, 79, 81, 83, 84 };
  int n;

  gen_fx_reset(&fx);
  gen_fx_note(&fx, 60, 1, 0);
  gen_fx_note(&fx, 64, 1, 0);
  gen_fx_note(&fx, 64, 1, 0);   /* twice */
  CHECK_EQ(fx.count, 2);
  gen_fx_note(&fx, 60, 0, 0);
  CHECK_EQ(fx.count, 1);
  CHECK_EQ(fx.notes[0], 64);
  gen_fx_note(&fx, 64, 0, 0);
  gen_fx_note(&fx, 64, 0, 0);
  CHECK_EQ(fx.count, 0);
  CHECK_EQ(fx.down, 0);
  /* hold: stays after release, a new chord replaces it */
  gen_fx_note(&fx, 60, 1, 1);
  gen_fx_note(&fx, 63, 1, 1);
  gen_fx_note(&fx, 60, 0, 1);
  gen_fx_note(&fx, 63, 0, 1);
  CHECK_EQ(fx.count, 2);
  gen_fx_note(&fx, 50, 1, 1);
  CHECK_EQ(fx.count, 1);
  CHECK_EQ(fx.notes[0], 50);
  gen_fx_note(&fx, 52, 1, 1);  /* added while 50 is held */
  CHECK_EQ(fx.count, 2);
  for(int i = 0; i < 12; ++i)
    gen_fx_note(&fx, notes[i], 1, 0);
  CHECK_EQ(fx.count, GEN_MAX_PITCHES);

  /* menu: sorted, unique, max. 8 */
  gen_track_init(&t);
  CHECK_EQ(gen_fx_menu(&t, notes, 0, &e), 0);
  CHECK(gen_track_equal(&t, &e));
  n = gen_fx_menu(&t, notes, 12, &e);
  CHECK_EQ(n, 8);
  CHECK_EQ(e.num_pitches, 8);
  CHECK_EQ(e.pitches[0], 60); CHECK_EQ(e.pitches[1], 64); CHECK_EQ(e.pitches[2], 67);
  CHECK_EQ(e.pitches[7], 79);
  n = gen_fx_menu(&t, notes, 3, &e);
  CHECK_EQ(n, 3);
  CHECK_EQ(e.pitches[3], 0);

  /* played as the chord of the pulses */
  t.pulses = 4;
  gen_fx_menu(&t, notes, 3, &e);
  gen_state_reset(&st);
  n = 0;
  for(uint32_t tick = 0; tick < 96; ++tick) {
    int k = gen_tick(&e, &st, tick, ev, 32);
    for(int i = 0; i < k; ++i) {
      CHECK(ev[i].note == 60 || ev[i].note == 64 || ev[i].note == 67);
      ++n;
    }
  }
  CHECK_EQ(n, 3);
}

static void test_harmony(void)
{
  gen_track_t t, before;
  gen_track_init(&t);
  t.scale = GEN_SCALE_MAJOR;
  gen_pitch_toggle(&t, 64);
  gen_pitch_toggle(&t, 67); /* C E G */

  /* up: all tones move 2 semitones except E -> F (1): E moves */
  CHECK_EQ(gen_harmony(&t, 1), 1);
  CHECK_EQ(t.pitches[0], 60); CHECK_EQ(t.pitches[1], 65); CHECK_EQ(t.pitches[2], 67);

  /* down right away doesn't undo: round robin starts after F, at G
   * (G -> E, 3 semitones, F is taken), then C -> B (1), F -> E (1):
   * C moves, the first tone with the smallest move */
  before = t;
  CHECK_EQ(gen_harmony(&t, -1), 1);
  CHECK(!gen_track_equal(&t, &before));
  CHECK_EQ(t.num_pitches, 3);
  CHECK_EQ(t.pitches[0], 59); CHECK_EQ(t.pitches[1], 65); CHECK_EQ(t.pitches[2], 67);

  /* tones stay unique and in the scale over many steps */
  gen_track_init(&t);
  t.scale = GEN_SCALE_MINOR;
  t.root = 9;
  gen_pitch_toggle(&t, 57);
  gen_pitch_toggle(&t, 64);
  gen_pitch_toggle(&t, 72);
  for(int i = 0; i < 200; ++i) {
    gen_harmony(&t, (i / 7) % 2 ? -1 : 1);
    CHECK_EQ(t.num_pitches, 4);
    for(int j = 0; j < t.num_pitches; ++j) {
      CHECK(gen_quantize(&t, t.pitches[j]) == t.pitches[j]);
      if( j )
        CHECK(t.pitches[j] > t.pitches[j-1]);
    }
  }

  /* a single tone moves like transpose, and stops at the top */
  gen_track_init(&t);
  t.pitches[0] = 126;
  CHECK_EQ(gen_harmony(&t, 1), 1);
  CHECK_EQ(t.pitches[0], 127);
  CHECK_EQ(gen_harmony(&t, 1), 0);
  CHECK_EQ(gen_harmony(&t, 0), 0);
}

/* raising the number of notes by ID gives the new slots real notes */
static void test_num_pitches_grow(void)
{
  gen_track_t t, p;
  uint8_t notes[GEN_MAX_PITCHES];
  int i, n;

  gen_track_init(&t);                         /* menu: 60 */
  gen_param_set(&t, GEN_P_NUM_PITCHES, 3);
  CHECK_EQ(t.num_pitches, 3);
  CHECK_EQ(t.pitches[1], 72);                 /* an octave above the highest */
  CHECK_EQ(t.pitches[2], 84);
  p = t;
  gen_track_sanitize(&p);
  n = gen_pulse_notes(&p, 0, notes);
  CHECK_EQ(n, 3);                             /* no C-1, nothing dropped */
  for(i = 0; i < n; ++i)
    CHECK(notes[i] != 0);

  /* smaller, then larger again: the notes left in the slots come back */
  t.pitches[1] = 64;
  gen_param_set(&t, GEN_P_NUM_PITCHES, 1);
  gen_param_set(&t, GEN_P_NUM_PITCHES, 2);
  CHECK_EQ(t.pitches[1], 64);

  /* near the top: an octave below the lowest */
  gen_track_init(&t);
  t.pitches[0] = 120;
  gen_param_set(&t, GEN_P_NUM_PITCHES, 2);
  CHECK_EQ(t.pitches[1], 108);

  /* a slot with a duplicate of an earlier note gets a new note */
  gen_track_init(&t);
  t.pitches[1] = 60;
  gen_param_set(&t, GEN_P_NUM_PITCHES, 2);
  CHECK_EQ(t.pitches[1], 72);

  /* all 8 notes distinct, also from a wide menu */
  gen_track_init(&t);
  t.num_pitches = 2; t.pitches[0] = 5; t.pitches[1] = 125;
  gen_param_set(&t, GEN_P_NUM_PITCHES, GEN_MAX_PITCHES);
  p = t;
  gen_track_sanitize(&p);
  CHECK_EQ(p.num_pitches, GEN_MAX_PITCHES);

  /* a cycle storing a larger menu plays the stored notes */
  {
    gen_cycles_t c;
    gen_track_t before, after, out;
    gen_cycles_init(&c);
    gen_track_init(&t);
    before = t;
    after = t;
    gen_param_set(&after, GEN_P_NUM_PITCHES, 2);
    gen_param_set(&after, GEN_P_PITCH0 + 1, 67);
    CHECK_EQ(gen_cycle_store(&c, 1, &t, &before, &after), 0);
    CHECK_EQ(gen_cycle_apply(&t, &c, 1, &out), 1);
    CHECK_EQ(out.num_pitches, 2);
    CHECK_EQ(out.pitches[0], 60);
    CHECK_EQ(out.pitches[1], 67);
  }
}

/* the per-note random lanes change the repeats like their pulse */
static void test_random_repeats(void)
{
  gen_track_t t;
  gen_random_t r;
  gen_state_t s;
  gen_event_t ev[32];
  uint32_t tick;
  int i, n, pulses = 0, mode;

  for(mode = 0; mode < 2; ++mode) {           /* choke, tail */
    gen_track_init(&t);
    t.steps = 4; t.pulses = 1; t.division = GEN_DIV_1_4;
    t.repeats = 3; t.rep_division = GEN_DIV_1_16;
    if( mode )
      t.flags |= GEN_FLAG_TAIL;
    gen_random_init(&r);
    gen_random_set_amount(&r, GEN_R_PITCH, -100);    /* all notes equally */
    gen_random_set_amount(&r, GEN_R_VELOCITY, -100);
    gen_state_reset(&s);
    {
      int pulse_note = -1, pulse_vel = -1;
      for(tick = 0; tick < 4 * 4 * GEN_PPQN; ++tick) {
        n = gen_tick_full(&t, NULL, &r, NULL, &s, tick, ev, 32);
        for(i = 0; i < n; ++i) {
          if( tick % GEN_PPQN == 0 && tick % (4 * GEN_PPQN) == 0 ) {
            pulse_note = ev[i].note;       /* the pulse of the loop */
            pulse_vel = ev[i].velocity;
            ++pulses;
          } else {
            /* cycle lanes: the same value for the whole loop */
            CHECK_EQ(ev[i].note, pulse_note);
            CHECK_EQ(ev[i].velocity, pulse_vel);
          }
        }
      }
    }
  }
  CHECK_EQ(pulses, 8);

  /* without lanes the repeats are unchanged */
  gen_track_init(&t);
  t.steps = 4; t.pulses = 1; t.division = GEN_DIV_1_4;
  t.repeats = 2; t.rep_division = GEN_DIV_1_16;
  gen_random_init(&r);
  gen_state_reset(&s);
  for(tick = 0; tick < 2 * GEN_PPQN; ++tick) {
    n = gen_tick_full(&t, NULL, &r, NULL, &s, tick, ev, 32);
    for(i = 0; i < n; ++i) {
      CHECK_EQ(ev[i].note, 60);
      CHECK_EQ(ev[i].velocity, 100);
    }
  }
}


/* steps played on the step ticks from 'from' to 'to' (pos after each step
 * tick), and the loops at the end */
static int step_trace(const gen_track_t *t, const gen_cycles_t *c, gen_state_t *s,
                      uint32_t from, uint32_t to, int16_t *pos, int max)
{
  gen_event_t ev[32];
  int n = 0;
  uint32_t div = gen_division_ticks(t);
  for(uint32_t tick = from; tick < to; ++tick) {
    gen_tick_full(t, c, NULL, NULL, s, tick, ev, 32);
    if( tick % div == 0 && n < max )
      pos[n++] = s->pos;
  }
  return n;
}

static void test_length(void)
{
  gen_track_t t, u;
  gen_state_t s;
  gen_cycles_t c;
  gen_event_t ev[32];
  int16_t pos[64];
  char name[6];
  uint8_t buf[GEN_PACKED_SIZE];
  int i, n;

  CHECK_EQ(gen_length_ticks(GEN_LENGTH_OFF), 0);
  CHECK_EQ(gen_length_ticks(1), GEN_PPQN / 4);
  CHECK_EQ(gen_length_ticks(2), GEN_PPQN / 2);
  CHECK_EQ(gen_length_ticks(3), GEN_PPQN);
  CHECK_EQ(gen_length_ticks(4), 2 * GEN_PPQN);
  CHECK_EQ(gen_length_ticks(5), 4 * GEN_PPQN);
  CHECK_EQ(gen_length_ticks(GEN_LENGTH_MAX), 64 * 4 * GEN_PPQN);
  CHECK_EQ(gen_length_ticks(GEN_LENGTH_MAX + 1), 0);
  gen_length_name(0, name);
  CHECK(strcmp(name, "Off") == 0);
  gen_length_name(1, name);
  CHECK(strcmp(name, "1/16") == 0);
  gen_length_name(4, name);
  CHECK(strcmp(name, "1/2") == 0);
  gen_length_name(5, name);
  CHECK(strcmp(name, "1") == 0);
  gen_length_name(GEN_LENGTH_MAX, name);
  CHECK(strcmp(name, "64") == 0);

  /* 16 steps of 1/16, length 1/4 bar: steps 0-3 again and again, each
   * restart is a loop */
  t = make(16, 16);
  t.length = 3;
  gen_state_reset(&s);
  n = step_trace(&t, NULL, &s, 0, 4 * GEN_PPQN, pos, 64);
  CHECK_EQ(n, 16);
  for(i = 0; i < n; ++i)
    CHECK_EQ(pos[i], i % 4);
  CHECK_EQ(s.loops, 3);

  /* off: all 16 steps */
  t.length = GEN_LENGTH_OFF;
  gen_state_reset(&s);
  n = step_trace(&t, NULL, &s, 0, 4 * GEN_PPQN, pos, 64);
  for(i = 0; i < n; ++i)
    CHECK_EQ(pos[i], i);

  /* longer than the steps: the steps loop, the length restarts them */
  t = make(3, 3);
  t.length = 3; /* 4 steps of 1/16 */
  gen_state_reset(&s);
  n = step_trace(&t, NULL, &s, 0, 2 * GEN_PPQN, pos, 64);
  {
    static const int16_t expect[8] = { 0, 1, 2, 0, 0, 1, 2, 0 };
    CHECK_EQ(n, 8);
    for(i = 0; i < n; ++i)
      CHECK_EQ(pos[i], expect[i]);
  }

  /* shorter than a step (1/16 bar, steps of 1/8): step 0 on each step */
  t = make(8, 8);
  t.division = GEN_DIV_1_8;
  t.length = 1;
  gen_state_reset(&s);
  n = step_trace(&t, NULL, &s, 0, 4 * GEN_PPQN, pos, 64);
  CHECK_EQ(n, 8);
  for(i = 0; i < n; ++i)
    CHECK_EQ(pos[i], 0);

  /* each restart plays the next cycle */
  t = make(16, 16);
  t.length = 3;
  gen_cycles_init(&c);
  c.num_cycles = 2;
  CHECK_EQ(gen_cycle_set(&c, 1, GEN_P_VELOCITY, 30), 0);
  gen_state_reset(&s);
  for(uint32_t tick = 0; tick < 4 * GEN_PPQN; ++tick) {
    n = gen_tick_full(&t, &c, NULL, NULL, &s, tick, ev, 32);
    for(i = 0; i < n; ++i)
      CHECK_EQ(ev[i].velocity, ((tick / GEN_PPQN) % 2) ? 30 : 100);
  }

  /* storage, equal, sanitize */
  t = make(16, 5);
  t.length = 17;
  u = t;
  u.length = 18;
  CHECK(!gen_track_equal(&t, &u));
  CHECK_EQ(gen_track_pack(&t, buf, sizeof(buf)), GEN_PACKED_SIZE);
  CHECK_EQ(gen_track_unpack(&u, buf, sizeof(buf)), 0);
  CHECK_EQ(u.length, 17);
  buf[0] = 7; /* older blocks: off */
  CHECK_EQ(gen_track_unpack(&u, buf, GEN_PACKED_SIZE_V7), 0);
  CHECK_EQ(u.length, GEN_LENGTH_OFF);
  buf[0] = 8;
  CHECK_EQ(gen_track_unpack(&u, buf, GEN_PACKED_SIZE_V7), -1);
  t.length = GEN_LENGTH_MAX + 1;
  gen_track_sanitize(&t);
  CHECK_EQ(t.length, GEN_LENGTH_OFF);
}

static void test_jump(void)
{
  gen_track_t t;
  gen_state_t s, s2;
  gen_event_t ev[32];
  int16_t pos[64];
  int i, n, seen = 0, differs = 0;
  uint32_t seed;

  /* the next step is a random one; the same seed gives the same step */
  t = make(16, 16);
  for(seed = 1; seed <= 64; ++seed) {
    gen_state_reset(&s);
    step_trace(&t, NULL, &s, 0, 50, pos, 64); /* steps 0, 1, 2 */
    s2 = s;
    gen_jump(&t, &s, seed);
    gen_jump(&t, &s2, seed);
    step_trace(&t, NULL, &s, 50, 73, pos, 64);
    step_trace(&t, NULL, &s2, 50, 73, pos + 1, 63);
    CHECK_EQ(pos[0], pos[1]);
    CHECK(pos[0] >= 0 && pos[0] < 16);
    seen |= 1 << pos[0];
    differs += pos[0] != 3;
    /* then on from there */
    step_trace(&t, NULL, &s, 73, 97, pos + 2, 62);
    CHECK_EQ(pos[2], (pos[0] + 1) % 16);
  }
  CHECK(differs > 40);
  CHECK(seen > 0x1000);

  /* the length counts from the step the jump plays on */
  t.length = 3; /* 4 steps */
  gen_state_reset(&s);
  step_trace(&t, NULL, &s, 0, 50, pos, 64);
  gen_jump(&t, &s, 7);
  n = step_trace(&t, NULL, &s, 50, 50 + 8 * 24, pos, 64);
  CHECK_EQ(n, 8);
  for(i = 1; i < 4; ++i)
    CHECK_EQ(pos[i], (pos[0] + i) % 16);
  for(i = 4; i < 8; ++i)
    CHECK_EQ(pos[i], i - 4);

  /* repeats stop */
  t = make(4, 1);
  t.division = GEN_DIV_1_4;
  t.repeats = GEN_REPEATS_INF;
  gen_state_reset(&s);
  for(uint32_t tick = 0; tick < 10; ++tick)
    gen_tick(&t, &s, tick, ev, 32);
  CHECK(gen_repeats_active(&s));
  gen_jump(&t, &s, 1);
  CHECK(!gen_repeats_active(&s));
}

static void test_lane_lock(void)
{
  gen_track_t t;
  gen_random_t r, r2;
  gen_state_t s, s2;
  gen_event_t ev[32];
  uint8_t pitch[GEN_LANE_STEPS];
  int i, changed = 0;

  t = make(16, 16);
  gen_random_init(&r);
  r.evolution = 100;
  gen_random_set_amount(&r, GEN_R_PITCH, 50);
  gen_random_set_amount(&r, GEN_R_VELOCITY, 50);
  r2 = r;
  CHECK(!gen_random_locked(&r, GEN_R_PITCH));
  gen_random_set_lock(&r, GEN_R_PITCH, 1);
  CHECK(gen_random_locked(&r, GEN_R_PITCH));
  CHECK(!gen_random_locked(&r, GEN_R_VELOCITY));
  CHECK(!gen_random_locked(&r, GEN_R_COUNT));
  memcpy(pitch, r.lane[GEN_R_PITCH].value, sizeof(pitch));

  gen_state_reset(&s);
  gen_state_reset(&s2);
  for(uint32_t tick = 0; tick < 64 * GEN_PPQN; ++tick) {
    gen_tick_full(&t, NULL, &r, NULL, &s, tick, ev, 32);
    gen_tick_full(&t, NULL, &r2, NULL, &s2, tick, ev, 32);
  }
  /* the locked lane kept its values, the others evolve as without the lock */
  CHECK(memcmp(pitch, r.lane[GEN_R_PITCH].value, sizeof(pitch)) == 0);
  CHECK(memcmp(pitch, r2.lane[GEN_R_PITCH].value, sizeof(pitch)) != 0);
  CHECK(memcmp(r.lane[GEN_R_VELOCITY].value, r2.lane[GEN_R_VELOCITY].value, GEN_LANE_STEPS) == 0);
  for(i = 0; i < GEN_LANE_STEPS; ++i)
    changed += r.lane[GEN_R_VELOCITY].value[i] != r2.lane[GEN_R_STEPS].value[i];
  CHECK(changed > 0);

  /* new values: not for the locked lane; sanitize keeps the lock */
  gen_random_reseed(&r, 0x5555);
  CHECK(memcmp(pitch, r.lane[GEN_R_PITCH].value, sizeof(pitch)) == 0);
  gen_random_reseed(&r2, 0x5555);
  CHECK(memcmp(r.lane[GEN_R_VELOCITY].value, r2.lane[GEN_R_VELOCITY].value, GEN_LANE_STEPS) == 0);
  gen_random_sanitize(&r);
  CHECK(gen_random_locked(&r, GEN_R_PITCH));
  CHECK_EQ(r.lane[GEN_R_PITCH].target & 0x7f, GEN_R_PITCH);
  gen_random_set_lock(&r, GEN_R_PITCH, 0);
  CHECK(!gen_random_locked(&r, GEN_R_PITCH));
  CHECK_EQ(r.lane[GEN_R_PITCH].target, GEN_R_PITCH);
  gen_random_reseed(&r, 0x5555);
  CHECK(memcmp(r.lane[GEN_R_PITCH].value, r2.lane[GEN_R_PITCH].value, GEN_LANE_STEPS) == 0);

  /* CC lanes keep the lock bit as well */
  {
    gen_cc_t c;
    uint8_t v[GEN_LANE_STEPS];
    gen_cc_init(&c);
    c.knob[3].lane.target |= GEN_LANE_LOCK;
    memcpy(v, c.knob[3].lane.value, sizeof(v));
    gen_cc_reseed(&c, 0x7777);
    gen_cc_sanitize(&c);
    CHECK(c.knob[3].lane.target & GEN_LANE_LOCK);
    CHECK(memcmp(v, c.knob[3].lane.value, sizeof(v)) == 0);
    CHECK(memcmp(c.knob[4].lane.value, c.knob[3].lane.value, sizeof(v)) != 0);
  }
}

static void test_cc_locks(void)
{
  gen_locks_t l;
  gen_cc_t c;
  gen_cc_state_t st;
  gen_track_t t, out;
  gen_cc_event_t ev[GEN_CC_KNOBS];
  int value = -1, n;
  uint32_t tick;

  /* pool kinds */
  gen_locks_init(&l);
  CHECK_EQ(l.kind, GEN_LOCKS_PARAM);
  CHECK_EQ(gen_lock_set(&l, 1, GEN_P_VELOCITY, 50), 0);
  CHECK_EQ(gen_cc_lock_set(&l, 1, 0, 100), -3);
  CHECK(!gen_cc_lock_get(&l, 1, GEN_P_VELOCITY, &value));
  gen_lock_clear(&l, 1);
  CHECK_EQ(gen_cc_lock_set(&l, 2, 0, 100), 0);
  CHECK_EQ(l.kind, GEN_LOCKS_CC);
  CHECK_EQ(gen_lock_set(&l, 1, GEN_P_VELOCITY, 50), -3);
  CHECK(!gen_lock_get(&l, 2, 0, &value));
  CHECK_EQ(gen_lock_count(&l, 2), 1);
  t = make(4, 4);
  CHECK_EQ(gen_lock_apply(&t, &l, 2, &out), 0);
  CHECK(gen_track_equal(&t, &out));
  out.velocity = 10;
  CHECK_EQ(gen_lock_store(&l, 2, &t, &t, &out), -3);
  CHECK_EQ(gen_lock_store(&l, 2, &t, &t, &t), 0);
  CHECK(gen_cc_lock_get(&l, 2, 0, &value));
  CHECK_EQ(value, 100);
  CHECK_EQ(gen_cc_lock_set(&l, 2, 0, 200), 0);
  CHECK(gen_cc_lock_get(&l, 2, 0, &value));
  CHECK_EQ(value, 127);
  CHECK_EQ(gen_cc_lock_set(&l, 2, GEN_CC_KNOBS, 1), -1);
  CHECK_EQ(gen_cc_lock_set(&l, GEN_MAX_STEPS, 0, 1), -1);
  CHECK_EQ(gen_cc_lock_set(&l, 3, 5, 7), 0);
  CHECK_EQ(gen_lock_copy(&l, 3, 9), 0);
  CHECK(gen_cc_lock_get(&l, 9, 5, &value));
  CHECK_EQ(value, 7);
  gen_cc_lock_unset(&l, 9, 5);
  CHECK(!gen_cc_lock_get(&l, 9, 5, &value));
  gen_lock_clear(&l, 3);
  CHECK_EQ(l.count, 1);

  /* sanitize: bad entries go, the kind stays */
  l.lock[1][0] = 4; l.lock[1][1] = GEN_CC_KNOBS; l.lock[1][2] = 1;
  l.lock[2][0] = 5; l.lock[2][1] = 1; l.lock[2][2] = 0xff;
  l.count = 3;
  gen_locks_sanitize(&l);
  CHECK_EQ(l.kind, GEN_LOCKS_CC);
  CHECK_EQ(l.count, 2);
  CHECK(gen_cc_lock_get(&l, 5, 1, &value));
  CHECK_EQ(value, 127);
  l.kind = 7; /* unknown: parameter locks */
  gen_locks_sanitize(&l);
  CHECK_EQ(l.kind, GEN_LOCKS_PARAM);

  /* output: knob 1 is 100 on step 2 of 4 (1/16: ticks 48-71) */
  gen_locks_init(&l);
  CHECK_EQ(gen_cc_lock_set(&l, 2, 1, 100), 0);
  gen_cc_init(&c);
  t = make(4, 0);
  CHECK_EQ(gen_cc_step(&t, 47), 1);
  CHECK_EQ(gen_cc_step(&t, 48), 2);
  CHECK_EQ(gen_cc_step(&t, 96), 0);
  CHECK_EQ(gen_cc_output_at(&c, &t, &l, 1, 47), 64);
  CHECK_EQ(gen_cc_output_at(&c, &t, &l, 1, 48), 100);
  CHECK_EQ(gen_cc_output_at(&c, &t, &l, 1, 71), 100);
  CHECK_EQ(gen_cc_output_at(&c, &t, &l, 1, 72), 64);
  CHECK_EQ(gen_cc_output_at(&c, &t, &l, 0, 48), 64);
  CHECK_EQ(gen_cc_output_at(&c, NULL, &l, 1, 48), 64);

  /* tick: the locked value on the step, then the knob again */
  gen_cc_state_reset(&st);
  {
    int sent100 = 0, sent64 = 0;
    for(tick = 0; tick < 2 * GEN_PPQN; ++tick) {
      n = gen_cc_tick_at(&c, &st, &t, &l, tick, ev, GEN_CC_KNOBS);
      for(int i = 0; i < n; ++i) {
        CHECK_EQ(ev[i].cc, GEN_CC_FIRST + 1);
        if( ev[i].value == 100 ) {
          CHECK_EQ(tick % 96, 48);
          ++sent100;
        } else {
          CHECK_EQ(ev[i].value, 64);
          CHECK_EQ(tick % 96, 72);
          ++sent64;
        }
      }
    }
    CHECK_EQ(sent100, 2);
    CHECK_EQ(sent64, 2);
  }

  /* with a lane: around the locked value */
  gen_cc_init(&c);
  c.knob[1].lane.amount = 50;
  for(tick = 48; tick < 72; ++tick) {
    int v = gen_cc_output_at(&c, &t, &l, 1, tick);
    CHECK(v >= 100 - 16 && v <= 100 + 16);
  }
  /* touch: the locked value as well */
  gen_cc_state_reset(&st);
  CHECK_EQ(gen_cc_touch_at(&c, &st, &t, &l, 1, 50), gen_cc_output_at(&c, &t, &l, 1, 50));

  /* note tracks ignore a CC pool */
  {
    gen_track_t nt = make(4, 4);
    gen_state_t s1, s2;
    gen_event_t e1[32], e2[32];
    gen_locks_init(&l);
    CHECK_EQ(gen_cc_lock_set(&l, 0, GEN_P_VELOCITY, 3), 0);
    gen_state_reset(&s1);
    gen_state_reset(&s2);
    for(tick = 0; tick < 200; ++tick) {
      int n1 = gen_tick_full(&nt, NULL, NULL, &l, &s1, tick, e1, 32);
      int n2 = gen_tick_full(&nt, NULL, NULL, NULL, &s2, tick, e2, 32);
      CHECK_EQ(n1, n2);
      for(int i = 0; i < n1 && i < n2; ++i)
        CHECK_EQ(e1[i].velocity, e2[i].velocity);
    }
  }
}

/* FX pass-through: Pulses 0 on an FX track */
static int thru_count(const rec_t *r, int n, uint8_t note)
{
  int i, k = 0;
  for(i = 0; i < n; ++i)
    k += r[i].note == note;
  return k;
}

static void test_fx_thru(void)
{
  gen_track_t t;
  gen_state_t st;
  gen_cycles_t c;
  gen_work_t w;
  gen_event_t ev[32];
  rec_t r[256];
  uint8_t vel = 0;
  int n, i, note;

  gen_track_init(&t);
  CHECK(!gen_fx_thru(&t));          /* a note track */
  t.kind = GEN_KIND_FX;
  CHECK(gen_fx_thru(&t));           /* Pulses 0 */
  t.pulses = 4;
  CHECK(!gen_fx_thru(&t));
  t.pulses = 0;
  gen_toggle_step(&t, 3);           /* a pulse added by hand */
  CHECK(!gen_fx_thru(&t));
  gen_clear_manual(&t);
  CHECK(gen_fx_thru(&t));

  /* a key: plays now, unchanged (chromatic, no transpose, no accent);
   * 3 repeats at 1/32 (12 ticks) from the key's tick, gate 6 (sustain 25) */
  t.repeats = 3;
  gen_state_reset(&st);
  for(i = 0; i <= 10; ++i)
    CHECK_EQ(gen_tick(&t, &st, (uint32_t)i, ev, 32), 0); /* no pulses: silent */
  note = gen_fx_thru_key(&t, NULL, NULL, NULL, &st, 10, 62, 90, 1, &vel, NULL, &w);
  CHECK_EQ(note, 62);
  CHECK_EQ(vel, 90);
  n = record(&t, &st, 11, 100, r, 256);
  CHECK_EQ(n, 3);
  for(i = 0; i < 3 && i < n; ++i) {
    CHECK_EQ(r[i].tick, 10u + 12u * (unsigned)(i + 1));
    CHECK_EQ(r[i].note, 62);
    CHECK_EQ(r[i].velocity, 90);
    CHECK_EQ(r[i].length, 6);
  }
  CHECK_EQ(gen_repeats_active(&st), 0);

  /* ramp and delay apply to the repeats */
  t.ramp = -20;
  t.delay = 5;
  gen_state_reset(&st);
  for(i = 0; i <= 10; ++i)
    gen_tick(&t, &st, (uint32_t)i, ev, 32);
  gen_fx_thru_key(&t, NULL, NULL, NULL, &st, 10, 62, 90, 1, &vel, NULL, &w);
  n = record(&t, &st, 11, 100, r, 256);
  CHECK_EQ(n, 3);
  for(i = 0; i < 3 && i < n; ++i) {
    CHECK_EQ(r[i].tick, 15u + 12u * (unsigned)(i + 1));
    CHECK_EQ(r[i].velocity, 90 - 20 * (i + 1));
  }
  t.ramp = 0;
  t.delay = 0;

  /* scale and transpose: C# quantized to C, one scale step up: D */
  t.scale = GEN_SCALE_MAJOR;
  t.root = 0;
  t.transpose = 1;
  gen_state_reset(&st);
  CHECK_EQ(gen_fx_thru_key(&t, NULL, NULL, NULL, &st, 0, 61, 100, 1, &vel, NULL, &w), 62);
  /* out of range: nothing now, no repeats */
  t.transpose = GEN_TRANSPOSE_MAX;
  gen_state_reset(&st);
  CHECK_EQ(gen_fx_thru_key(&t, NULL, NULL, NULL, &st, 0, 127, 100, 1, &vel, NULL, &w), -1);
  CHECK_EQ(gen_repeats_active(&st), 0);
  t.scale = 0;
  t.transpose = 0;
  CHECK_EQ(gen_scale_shift(&t, 61, 0), 61); /* chromatic again */

  /* choke: a key added to a held chord keeps the other repeats, a new
   * chord stops them */
  t.repeats = GEN_REPEATS_INF;
  gen_state_reset(&st);
  for(i = 0; i <= 10; ++i)
    gen_tick(&t, &st, (uint32_t)i, ev, 32);
  gen_fx_thru_key(&t, NULL, NULL, NULL, &st, 10, 60, 100, 1, &vel, NULL, &w);
  gen_fx_thru_key(&t, NULL, NULL, NULL, &st, 10, 64, 100, 0, &vel, NULL, &w);
  CHECK_EQ(gen_repeats_active(&st), 2);
  n = record(&t, &st, 11, 50, r, 256);
  CHECK(thru_count(r, n, 60) >= 4 && thru_count(r, n, 64) >= 4);
  gen_fx_thru_key(&t, NULL, NULL, NULL, &st, 60, 67, 100, 1, &vel, NULL, &w);
  CHECK_EQ(gen_repeats_active(&st), 1);
  n = record(&t, &st, 61, 50, r, 256);
  CHECK_EQ(thru_count(r, n, 60), 0);
  CHECK_EQ(thru_count(r, n, 64), 0);
  CHECK(thru_count(r, n, 67) >= 4);

  /* tail: a new chord keeps them; up to GEN_MAX_TAILS keys, then the
   * oldest is replaced */
  t.flags |= GEN_FLAG_TAIL;
  gen_state_reset(&st);
  for(i = 0; i < GEN_MAX_TAILS + 1; ++i)
    gen_fx_thru_key(&t, NULL, NULL, NULL, &st, 0, (uint8_t)(60 + i), 100, 1, &vel, NULL, &w);
  CHECK_EQ(gen_repeats_active(&st), GEN_MAX_TAILS);
  n = record(&t, &st, 1, 40, r, 256);
  CHECK_EQ(thru_count(r, n, 60), 0);   /* the oldest went */
  CHECK(thru_count(r, n, (uint8_t)(60 + GEN_MAX_TAILS)) >= 3);
  t.flags &= (uint8_t)~GEN_FLAG_TAIL;
  t.repeats = 3;

  /* probability -100: the key and its repeats are silent */
  t.probability = -GEN_PROB_MAX;
  gen_state_reset(&st);
  CHECK_EQ(gen_fx_thru_key(&t, NULL, NULL, NULL, &st, 0, 60, 100, 1, &vel, NULL, &w), -1);
  n = record(&t, &st, 1, 60, r, 256);
  CHECK_EQ(n, 0);
  /* +100: every single note is silent, also the repeats */
  t.probability = GEN_PROB_MAX;
  gen_state_reset(&st);
  CHECK_EQ(gen_fx_thru_key(&t, NULL, NULL, NULL, &st, 0, 60, 100, 1, &vel, NULL, &w), -1);
  n = record(&t, &st, 1, 60, r, 256);
  CHECK_EQ(n, 0);
  t.probability = 0;

  /* a muted cycle: nothing */
  gen_cycles_init(&c);
  gen_state_reset(&st);
  gen_cycle_mute(&c, gen_cycle_current(&c, &st), 1);
  CHECK_EQ(gen_fx_thru_key(&t, &c, NULL, NULL, &st, 0, 60, 100, 1, &vel, NULL, &w), -1);
  CHECK_EQ(gen_repeats_active(&st), 0);

  /* a normal pulse chain still plays the pitch menu */
  {
    gen_track_t u;
    gen_track_init(&u);
    u.pulses = 1;
    u.repeats = 1;
    gen_state_reset(&st);
    n = record(&u, &st, 0, 30, r, 256);
    CHECK_EQ(n, 2);
    CHECK_EQ(r[1].note, 60);
  }
}

/* random channel lane, version 1 -> 2 upgrade */
static void test_random_channel(void)
{
  gen_track_t t;
  gen_state_t st;
  gen_random_t r;
  gen_event_t ev[32];
  int i, k, n, total = 0, differ = 0, max = 0, used[16] = {0}, distinct = 0;

  CHECK_EQ(GEN_R_COUNT, 15);
  CHECK_EQ(sizeof(gen_random_t), 306);
  CHECK_EQ(GEN_RANDOM_SIZE_V1, 286);
  CHECK(strcmp(gen_random_name(GEN_R_CHANNEL), "Chan.") == 0);
  CHECK(!gen_random_is_cycle(GEN_R_CHANNEL));

  /* upgrade: the old lanes stay, the new one starts off */
  gen_random_init(&r);
  gen_random_set_amount(&r, GEN_R_PITCH, 40);
  gen_random_set_lock(&r, GEN_R_PITCH, 1);
  r.version = 1;
  memset(&r.lane[GEN_R_CHANNEL], 0x55, sizeof(gen_lane_t)); /* whatever was behind */
  gen_random_sanitize(&r);
  CHECK_EQ(r.version, GEN_RANDOM_VERSION);
  CHECK_EQ(gen_random_amount(&r, GEN_R_PITCH), 40);
  CHECK(gen_random_locked(&r, GEN_R_PITCH));
  CHECK_EQ(gen_random_amount(&r, GEN_R_CHANNEL), 0);
  CHECK(!gen_random_locked(&r, GEN_R_CHANNEL));
  CHECK_EQ(r.lane[GEN_R_CHANNEL].target, GEN_R_CHANNEL);
  CHECK_EQ(gen_random_upgrade(&r), 0); /* already version 2 */
  r.version = 7;
  gen_random_sanitize(&r);             /* unknown: init */
  CHECK_EQ(gen_random_amount(&r, GEN_R_PITCH), 0);

  /* off: channel 0 */
  gen_track_init(&t);
  t.pulses = 16;
  t.num_pitches = 3;
  t.pitches[0] = 60; t.pitches[1] = 64; t.pitches[2] = 67;
  gen_random_init(&r);
  gen_random_set_amount(&r, GEN_R_VELOCITY, 10); /* another lane on */
  gen_state_reset(&st);
  for(i = 0; i < 384; ++i) {
    n = gen_tick_full(&t, NULL, &r, NULL, &st, (uint32_t)i, ev, 32);
    for(k = 0; k < n; ++k)
      CHECK_EQ(ev[k].channel, 0);
  }

  /* +100: each note on its own, all 16 channels in use over time */
  gen_random_set_amount(&r, GEN_R_CHANNEL, 100);
  gen_state_reset(&st);
  for(i = 0; i < 4 * 384; ++i) {
    n = gen_tick_full(&t, NULL, &r, NULL, &st, (uint32_t)i, ev, 32);
    for(k = 0; k < n; ++k) {
      CHECK(ev[k].channel < 16);
      used[ev[k].channel] = 1;
      ++total;
    }
    if( n == 3 && !(ev[0].channel == ev[1].channel && ev[1].channel == ev[2].channel) )
      ++differ;
  }
  for(k = 0; k < 16; ++k)
    distinct += used[k];
  CHECK(total == 4 * 16 * 3);
  CHECK(distinct >= 12);
  CHECK(differ > 32);

  /* -100: all notes of a pulse together */
  gen_random_set_amount(&r, GEN_R_CHANNEL, -100);
  gen_state_reset(&st);
  memset(used, 0, sizeof(used));
  for(i = 0; i < 4 * 384; ++i) {
    n = gen_tick_full(&t, NULL, &r, NULL, &st, (uint32_t)i, ev, 32);
    if( n == 3 ) {
      CHECK(ev[0].channel == ev[1].channel && ev[1].channel == ev[2].channel);
      used[ev[0].channel] = 1;
    }
  }
  distinct = 0;
  for(k = 0; k < 16; ++k)
    distinct += used[k];
  CHECK(distinct >= 8);

  /* +25: 4 channels (offsets 0..3) */
  gen_random_set_amount(&r, GEN_R_CHANNEL, 25);
  gen_state_reset(&st);
  for(i = 0; i < 4 * 384; ++i) {
    n = gen_tick_full(&t, NULL, &r, NULL, &st, (uint32_t)i, ev, 32);
    for(k = 0; k < n; ++k)
      if( ev[k].channel > max )
        max = ev[k].channel;
  }
  CHECK_EQ(max, 3);

  /* repeats keep the channel of their pulse (choke and tail) */
  for(int tail = 0; tail < 2; ++tail) {
    int pulse_ch = -1, bad = 0, chans = 0, seen[16] = {0};
    t.pulses = 4;
    t.num_pitches = 1;
    t.repeats = 3;      /* 1/32 apart, within the 1/4 between pulses */
    t.flags = tail ? GEN_FLAG_TAIL : 0;
    gen_random_set_amount(&r, GEN_R_CHANNEL, -100);
    gen_state_reset(&st);
    for(i = 0; i < 8 * 384; ++i) {
      n = gen_tick_full(&t, NULL, &r, NULL, &st, (uint32_t)i, ev, 32);
      for(k = 0; k < n; ++k) {
        uint32_t when = (uint32_t)i + ev[k].offset;
        if( when % 96 == 0 ) {
          pulse_ch = ev[k].channel; /* a pulse (every 1/4) */
          seen[pulse_ch] = 1;
        } else if( (int)ev[k].channel != pulse_ch ) {
          ++bad;
        }
      }
    }
    for(k = 0; k < 16; ++k)
      chans += seen[k];
    CHECK_EQ(bad, 0);
    CHECK(chans >= 4);
  }
  t.repeats = 0;
  t.flags = 0;

  /* FX pass-through: the key and its repeats on the same channel */
  {
    gen_work_t w;
    uint8_t vel;
    int note, ch = -1, bad = 0, reps = 0;
    gen_track_init(&t);
    t.kind = GEN_KIND_FX;
    t.repeats = 3;
    gen_random_set_amount(&r, GEN_R_CHANNEL, -100);
    gen_state_reset(&st);
    gen_tick_full(&t, NULL, &r, NULL, &st, 0, ev, 32);
    {
      uint8_t key_ch = 0xff;
      int keys_seen[16] = {0}, kc = 0;
      note = gen_fx_thru_key(&t, NULL, &r, NULL, &st, 0, 62, 100, 1, &vel, &key_ch, &w);
      CHECK_EQ(note, 62);
      CHECK(key_ch < 16);
      ch = key_ch; /* the repeats follow the key's channel */
      /* other keys (other pulse numbers) land on other channels */
      for(i = 0; i < 32; ++i) {
        gen_state_t s2 = st;
        uint8_t c2 = 0;
        gen_fx_thru_key(&t, NULL, &r, NULL, &s2, 0, 62, 100, 1, &vel, &c2, &w);
        st.pulses++;
        if( !keys_seen[c2] ) { keys_seen[c2] = 1; ++kc; }
      }
      CHECK(kc == 1); /* -100: one channel per lane step, the same tick */
      st.pulses -= 32;
    }
    for(i = 1; i < 100; ++i) {
      n = gen_tick_full(&t, NULL, &r, NULL, &st, (uint32_t)i, ev, 32);
      for(k = 0; k < n; ++k) {
        if( ch < 0 )
          ch = ev[k].channel;
        else if( ev[k].channel != ch )
          ++bad;
        ++reps;
      }
    }
    CHECK_EQ(reps, 3);
    CHECK_EQ(bad, 0);
  }
}

/* branches found untested in the review (gcov) */
static void test_review_gaps(void)
{
  gen_track_t t;
  gen_state_t st;
  gen_random_t r;
  gen_locks_t l;
  rrec_t a[512];
  gen_event_t ev[32];
  int n, i;

  /* steps (+), lane 255: 16 -> 32 steps, 16 pulses spread over 32 */
  gen_track_init(&t);
  t.pulses = 16;
  gen_random_init(&r);
  gen_random_set_amount(&r, GEN_R_STEPS, 100);
  memset(r.lane[GEN_R_STEPS].value, 255, GEN_LANE_STEPS);
  gen_state_reset(&st);
  n = record_full(&t, NULL, &r, &st, 2 * 384, a, 512);
  CHECK_EQ(n, 16);
  for(i = 0; i < n; ++i)
    CHECK_EQ(a[i].tick, (uint32_t)i * 48);

  /* pulses (+), lane 255: 4 -> 16 pulses */
  gen_track_init(&t);
  t.pulses = 4;
  gen_random_init(&r);
  gen_random_set_amount(&r, GEN_R_PULSES, 100);
  memset(r.lane[GEN_R_PULSES].value, 255, GEN_LANE_STEPS);
  gen_state_reset(&st);
  CHECK_EQ(record_full(&t, NULL, &r, &st, 384, a, 512), 16);

  /* voicing (+), lane 255: +7 inversion steps; C E G -> E6 G6 C7 */
  gen_track_init(&t);
  t.pulses = 1;
  t.num_pitches = 3;
  t.pitches[0] = 60; t.pitches[1] = 64; t.pitches[2] = 67;
  gen_random_init(&r);
  gen_random_set_amount(&r, GEN_R_VOICING, 100);
  memset(r.lane[GEN_R_VOICING].value, 255, GEN_LANE_STEPS);
  gen_state_reset(&st);
  n = record_full(&t, NULL, &r, &st, 384, a, 512);
  CHECK_EQ(n, 3);
  CHECK(n == 3 && a[0].note == 88 && a[1].note == 91 && a[2].note == 96);

  /* repeats of a locked step with random lanes on: the chain plays with
   * the step's locks (repeats 3 only by the lock) */
  gen_track_init(&t);
  t.pulses = 1;
  gen_locks_init(&l);
  CHECK_EQ(gen_lock_set(&l, 0, GEN_P_REPEATS, 3), 0);
  CHECK_EQ(gen_lock_set(&l, 0, GEN_P_TRANSPOSE, 2), 0);
  gen_random_init(&r);
  gen_random_set_amount(&r, GEN_R_VELOCITY, -1); /* on, nearly no change */
  gen_state_reset(&st);
  n = 0;
  for(uint32_t tick = 0; tick < 384; ++tick) {
    int k = gen_tick_full(&t, NULL, &r, &l, &st, tick, ev, 32);
    for(i = 0; i < k; ++i) {
      CHECK_EQ(ev[i].note, 62);
      ++n;
    }
  }
  CHECK_EQ(n, 1 + 3);

  /* FX pass-through with a step lock (transpose +2 on step 1) */
  {
    gen_work_t w;
    uint8_t vel = 0, ch = 0xff;
    gen_track_init(&t);
    t.kind = GEN_KIND_FX;
    gen_locks_init(&l);
    gen_lock_set(&l, 0, GEN_P_TRANSPOSE, 2);
    gen_state_reset(&st);
    gen_tick_full(&t, NULL, NULL, &l, &st, 0, ev, 32);
    CHECK_EQ(gen_fx_thru_key(&t, NULL, NULL, &l, &st, 0, 60, 90, 1, &vel, &ch, &w), 62);
    CHECK_EQ(vel, 90);
    CHECK_EQ(ch, 0);
  }

  /* channel lane (+) on repeats in tail mode: each note keeps its channel */
  gen_track_init(&t);
  t.pulses = 2;
  t.num_pitches = 3;
  t.pitches[0] = 60; t.pitches[1] = 64; t.pitches[2] = 67;
  t.repeats = 3;
  t.flags = GEN_FLAG_TAIL;
  gen_random_init(&r);
  gen_random_set_amount(&r, GEN_R_CHANNEL, 100);
  gen_state_reset(&st);
  {
    int chan_of[128], bad = 0, spread = 0;
    for(i = 0; i < 128; ++i)
      chan_of[i] = -1;
    for(uint32_t tick = 0; tick < 4 * 384; ++tick) {
      int k = gen_tick_full(&t, NULL, &r, NULL, &st, tick, ev, 32);
      for(i = 0; i < k; ++i) {
        uint32_t when = tick + ev[i].offset;
        if( when % 192 == 0 ) {          /* a pulse */
          chan_of[ev[i].note] = ev[i].channel;
          spread |= 1 << ev[i].channel;
        } else if( chan_of[ev[i].note] != ev[i].channel ) {
          ++bad;
        }
      }
    }
    CHECK_EQ(bad, 0);
    CHECK(spread != 1);
  }
}

/* mutation test survivors (review): channel slew, thru accent, evolution
 * start */
static void test_review_mutants(void)
{
  gen_track_t t;
  gen_state_t st;
  gen_random_t r;
  gen_event_t ev[32];
  int i, k, n, ok;

  /* the channel lane doesn't glide: with slew 100 every channel is the
   * lane value of its lane step (- : v * 16 / 256) */
  gen_track_init(&t);
  t.pulses = 16;
  gen_random_init(&r);
  gen_random_set_amount(&r, GEN_R_CHANNEL, -100);
  r.lane[GEN_R_CHANNEL].slew = 100;
  gen_state_reset(&st);
  ok = 1;
  n = 0;
  for(uint32_t tick = 0; tick < 384; ++tick) {
    k = gen_tick_full(&t, NULL, &r, NULL, &st, tick, ev, 32);
    for(i = 0; i < k; ++i, ++n)
      ok &= ev[i].channel == r.lane[GEN_R_CHANNEL].value[(tick / 24) % 16] * 16 / 256;
  }
  CHECK_EQ(n, 16);
  CHECK(ok);

  /* FX pass-through: the accent moves the key's velocity like the
   * track's (Beat groove, step 1 = shape 256: +accent) */
  {
    gen_work_t w;
    uint8_t vel = 0;
    gen_track_init(&t);
    t.kind = GEN_KIND_FX;
    t.accent = 50;
    gen_state_reset(&st);
    gen_tick_full(&t, NULL, NULL, NULL, &st, 0, ev, 32);
    CHECK_EQ(gen_fx_thru_key(&t, NULL, NULL, NULL, &st, 0, 60, 80, 1, &vel, NULL, &w), 60);
    CHECK_EQ(vel, 80 + (gen_accent_velocity(&t, 0, 0) - t.velocity));
    CHECK(vel > 80);
  }

  /* evolution 100 %: a lane step gets a new value only after it was left;
   * the first visit plays the stored value */
  gen_track_init(&t);
  t.pulses = 16;
  gen_random_init(&r);
  r.evolution = 100;
  gen_random_set_amount(&r, GEN_R_CHANNEL, -100);
  {
    gen_random_t before = r;
    gen_state_reset(&st);
    ok = 1;
    for(uint32_t tick = 0; tick < 384; ++tick) {
      k = gen_tick_full(&t, NULL, &r, NULL, &st, tick, ev, 32);
      for(i = 0; i < k; ++i)
        ok &= ev[i].channel == before.lane[GEN_R_CHANNEL].value[(tick / 24) % 16] * 16 / 256;
    }
    CHECK(ok);
    CHECK(memcmp(before.lane[GEN_R_CHANNEL].value, r.lane[GEN_R_CHANNEL].value, GEN_LANE_STEPS) != 0);
  }
}

/* the lookahead at the start (negative delay) with a busy track: with 32
 * events per call nothing is lost (was: up to ~500 events in the first
 * call, the host's buffer took 32) */
static void test_lookahead_burst(void)
{
  gen_track_t t;
  gen_state_t a, b;
  gen_event_t ev[512];
  static uint32_t when_a[16384], when_b[16384];
  uint32_t max_late = 0;
  int na = 0, nb = 0, i, k, n, late = 0, early = 0, over = 0;

  gen_track_init(&t);
  t.steps = 50;
  t.pulses = 45;
  t.division = GEN_DIV_1_32;
  t.num_pitches = 8;
  for(i = 0; i < 8; ++i)
    t.pitches[i] = (uint8_t)(40 + i * 5);
  t.repeats = 32;
  t.rep_division = GEN_DIV_1_48;
  t.flags = GEN_FLAG_TAIL;
  t.pace = -39;
  t.delay = -GEN_DELAY_MAX;
  t.timing = -GEN_TIMING_MAX;
  CHECK(gen_lookahead(&t) > 48);
  gen_state_reset(&a);
  gen_state_reset(&b);
  for(uint32_t tick = 0; tick < 2 * 384; ++tick) {
    n = gen_tick(&t, &a, tick, ev, 512);
    for(k = 0; k < n && na < 16384; ++k)
      when_a[na++] = tick + ev[k].offset;
    n = gen_tick(&t, &b, tick, ev, GEN_TICK_MAX_EVENTS);
    over += n > GEN_TICK_MAX_EVENTS;
    for(k = 0; k < n && nb < 16384; ++k)
      when_b[nb++] = tick + ev[k].offset;
  }
  CHECK(na > 1000 && na < 16384);
  CHECK_EQ(over, 0);
  /* the same notes; the late ones only in the first beat */
  CHECK_EQ(nb, na);
  for(i = 0; i < na && i < nb; ++i) {
    if( when_b[i] > when_a[i] ) {
      ++late;
      CHECK(when_a[i] < GEN_PPQN);
      if( when_b[i] - when_a[i] > max_late )
        max_late = when_b[i] - when_a[i];
    }
    early += when_b[i] < when_a[i];
  }
  CHECK_EQ(early, 0);
  printf("lookahead burst: %d notes, %d of them late with 32 per call (at most %u ticks)\n",
         na, late, (unsigned)max_late);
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
  test_scales();
  test_pitch_menu();
  test_harmony();
  test_styles();
  test_repeater();
  test_phrase();
  test_groove();
  test_params();
  test_cycles();
  test_random();
  test_locks();
  test_kind_storage();
  test_cc();
  test_fx();
  test_num_pitches_grow();
  test_random_repeats();
  test_length();
  test_jump();
  test_lane_lock();
  test_cc_locks();
  test_fx_thru();
  test_random_channel();
  test_review_gaps();
  test_review_mutants();
  test_lookahead_burst();

  printf("%d checks, %d failures\n", checks, failures);
  return failures ? 1 : 0;
}
