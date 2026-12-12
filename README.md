# libgen

Algorithmic "Gen" tracks for hardware sequencers: a track is described by a
small set of parameters (steps, Euclidean pulses, rotation, division, ...) and
generates its notes live, instead of playing programmed steps.

Portable C99, no dynamic memory, no floating point. Intended for the MIDIbox
SEQ V4+ and PER|FORMER forks; see `~/T1_algorithmic_tracks_plan.md` for the
plan.

## Status

- G0/G1 rhythm engine: 1-64 steps, Euclidean pulses, manual pulses (added and
  removed), rotate, 12 divisions + free division, sustain, velocity,
  versioned storage.
- G2 pitch: pitch menu of 1-8 notes (played as a chord), 7 scales + user
  scale, root, transpose in scale steps, harmony (moves one chord tone per
  step, smallest move first, round robin). Storage version 2 (version 1
  blocks still load).
- G3 voicing/style: voicing +/-16 inversion steps, styles Fixed, Ramp,
  Climb, Ramp up/down, Climb up/down, each poly (chord) or mono (arpeggio,
  up or down). Storage version 3.
- G5 note repeater: 0-48 or infinite repeats, time (division or free),
  velocity ramp, pace (accelerate/decelerate), choke or tail (up to 4
  chains), stop, preview. Storage version 4.
- G3 range/phrase: 4 cadence shapes (own design) and Saw/Tri/Sine/Pulse
  over 1-64 bars, range +/-24 scale steps added to the transpose.
  Storage version 5.
- G4 groove: accent +/-100 % with 4 step profiles (own) or Saw/Tri/Sine/
  Pulse over 1-64 bars, micro timing (every 2nd subdivision x1/x2/x4),
  delay +/-1/4, bipolar probability with phase. The generator decides
  ahead of time when notes move earlier (gen_lookahead()), events carry
  their offset. Storage version 6.
- G6 cycles: parameter IDs (gen_param_get/set/range/name), 1-16 cycle
  slots played one per loop of the track, up to 48 overrides shared by
  all slots, mute, clear, copy, store an edit of a slot
  (gen_cycle_store()), relative edits of all slots (gen_cycles_follow()),
  gen_tick_cycles(). gen_cycles_t has only bytes and is stored as it is
  (own version byte). Manual pulses and the user scale are not part of
  cycles.
- G8 random lanes: 15 targets, each with a 16-step lane (values 0..255
  from a seed), amount -100..100 (the sign selects the behaviour, e.g.
  mono/poly for note targets), phase, slew; evolution (chance of new
  values while playing) and rate per track. Cycle lanes (steps, pulses,
  cycles skip/repeat, division, velocity, pitch, scale) move per loop,
  rate lanes (sustain, repeats, time, voicing/style, range, accent,
  timing, channel) per rate division. The note targets (velocity, pitch, sustain,
  range, accent, timing) change the repeats of a pulse as well.
  gen_tick_full(); gen_random_t has only bytes.
  Timing only moves notes later (no extra lookahead). Lane lock
  (GEN_LANE_LOCK in gen_lane_t.target, gen_random_set_lock()): the lane
  keeps its values, no evolution and no new values from
  gen_random_reseed(); the other lanes evolve as without the lock.
  Channel lane (GEN_R_CHANNEL, version 2 of gen_random_t): sets
  gen_event_t.channel, an offset 0..15 the host adds to the track's MIDI
  channel; |amount| sets the number of channels (100 = 16), + per note,
  - per pulse, no slew. Repeats keep their pulse's channel,
  gen_fx_thru_key() returns the key's in *out_channel. Version 1 blocks
  (GEN_RANDOM_SIZE_V1 bytes, 14 lanes) are upgraded by
  gen_random_sanitize() / gen_random_upgrade(): the new lane starts off.
  Probability reload is a host action (a new prob_phase).
- G7 per-step locks and retrigger: up to 64 locked values shared by all
  steps (velocity, sustain, scale, root, transpose, style, flags,
  voicing, repeats, repeat time, ramp, pace, range, accent, probability
  and the pitch menu as a whole; not the rhythm structure, phrase/groove
  shapes, timing or delay), store/follow/copy/clear like cycles (shared
  code). A step's locks apply until the next step, and repeat chains keep
  the locks of their origin step. Retrigger steps restart the style, the
  phrase, the groove and the rate lanes (gen_rel_tick()). gen_tick_full()
  takes the locks; gen_locks_t has only bytes.
- Event buffer: one generator tick makes at most GEN_TICK_MAX_EVENTS (32)
  events. gen_tick*() stop before a lookahead tick (ahead of the current
  tick, e.g. the whole lookahead on the first call) whose events may not
  fit into max_events and go on with the next call, so a host buffer of
  GEN_TICK_MAX_EVENTS loses nothing (notes of a very busy lookahead may
  come a little late instead). Ticks due now or missed play at once.
- gen_tick_work(): gen_tick_full() with caller scratch memory
  (gen_work_t, ~250 bytes) for hosts with small task stacks; 152 bytes of
  stack on Cortex-M4 instead of 280.
- G9 track types (kind Note/CC/FX, storage version 7):
  CC tracks: 14 knobs (CC number, value, preset flag, random lane with
  amount -100..100, a negative amount inverts, phase, slew), rate and
  evolution; gen_cc_tick() sends the presets on the first call, then the
  lanes every 4 ticks, only changed values; gen_cc_touch() for a turned
  knob. gen_cc_t has only bytes.
  FX tracks: gen_fx_menu() makes the pitch menu from held notes (sorted,
  unique, max. 8); gen_fx_note() is a small note stack with hold for
  hosts without one. Pass-through (gen_fx_thru(): kind FX, Pulses 0, no
  manual pulses): gen_fx_thru_key() returns the note a key plays now
  (scale/root/transpose, accent, probability, cycle mute, step locks,
  note random lanes) and starts a repeat chain of that note, played by
  gen_tick*() (gen_repeat_t.note; GEN_REPEAT_MENU for pulse chains).
  Choke stops the chains on a new chord, tail keeps up to 4. The host
  sends the key's note off on release.
- Length and random start (storage version 8): gen_track_t.length (Off,
  1/16-1/2 bar, 1-64 bars, gen_length_ticks()/gen_length_name()) restarts
  the track after that time, also in the middle of its steps; each restart
  is a loop (the next cycle plays). gen_jump(): the next step is a random
  one, the length counts from there, the repeats stop. Not a parameter ID:
  the same in all cycles and steps.
- CC step locks: gen_locks_t.kind (was reserved, 0 = parameter locks)
  GEN_LOCKS_CC holds knob values per step instead (gen_cc_lock_set/get/
  unset()); the steps and division of a gen_track_t clock the steps
  (gen_cc_step()). gen_cc_tick_at(), gen_cc_output_at() and
  gen_cc_touch_at() play them: a locked knob sends the locked value on its
  step (its lane moves around it), then its own value again. A pool takes
  new entries of the other kind only when it is empty.
- Used by the MIDIbox SEQ V4+ and the PER|FORMER (vendored copies).

## Usage

```c
gen_track_t track;   /* persistent: save with gen_track_pack() */
gen_state_t state;   /* playback state */
gen_event_t ev[8];

gen_track_init(&track);
track.pulses = 5;
gen_state_reset(&state);

/* on every tick at GEN_PPQN (96) resolution, starting with tick 0 */
int n = gen_tick(&track, &state, tick, ev, 8);
/* ev[0..n-1]: note, velocity, gate length and offset in ticks */
```

## Build and test

```
make test   # host tests with ASan/UBSan
make arm    # compile check for Cortex-M4
make bench  # worst-case playback time per tick (host, -O2)
```

GitHub Actions runs `make test`, `make arm` and `make bench` on every push
and pull request (.github/workflows/ci.yml).

`make bench` plays 16 tracks with everything on (1/64 steps, all pulses,
8-note chords, infinite tail repeats at 1/64, groove, timing, delay,
probability, 16 cycles, locks on all steps, all random lanes with slew and
evolution) for 64 bars. Each tick is timed 5 times from the same state
(the fastest counts: host scheduling only makes runs slower). On the
development machine (ARM64 VM): 2.8 us per tick for all 16 tracks on
average, 12-18 us at worst; the first tick (catching up the lookahead)
about 65 us.

## Licence

MIT, see `LICENSE`.
