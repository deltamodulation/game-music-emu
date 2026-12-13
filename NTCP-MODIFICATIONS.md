# nt-chiptune-player modifications

This is a fork of game-music-emu, forked from
https://github.com/libgme/game-music-emu at `fe8da4b` (upstream also lives at
https://bitbucket.org/mpyne/game-music-emu/). Maintained at
https://github.com/deltamodulation/game-music-emu on branch
`ntcp-hes-channel-state`, for use by
[nt-chiptune-player](https://github.com/deltamodulation/nt-chiptune-player).

game-music-emu is licensed under the **GNU Lesser General Public License,
version 2.1 or later (LGPL-2.1+)**. See `license.txt` in this repository for
the full license text. This file exists to satisfy LGPL-2.1 §2(b), which
requires prominent notice of, and a description of, any modified files.

Corresponding source for this fork (including this modification history) is
publicly available at the repository and branch named above. No upstream
rebase is planned for the v1 release; see nt-chiptune-player's
`docs/licenses-libgme-lgpl.md` for the consumer-side LGPL compliance
bookkeeping, the (future) upstream-tracking rebase procedure, and
rebuild/replacement instructions.

## Design rationale (why a minimal C API addition)

nt-chiptune-player's UI renders a fixed-layout binary "snapshot" of chip
state (the layout is defined by the consuming file format, not by the
engine) at 30-60Hz for visualization. For HES it needs, per channel: the
enable/DDA/noise flags, volume, pan (balance), and pitch (period/noise
frequency) -- but upstream `gme.h`/`gme.cpp` expose no per-channel state
accessor at all. Getting at it without modifying libgme was not possible: the
raw oscillator registers (`Hes_Apu::oscs[]`) are C++ `private`, the shared
library's default symbol visibility is `hidden`, and the linker version
script (`gme.exports`) additionally blocks any symbol not explicitly listed
-- a threefold barrier that persists even if any one layer is bypassed.
Two alternatives were considered and rejected: (a) estimating channel state
from the existing multi-channel PCM output -- rejected because pitch would
have to be guessed from waveform analysis, which is unreliable, and would
also require reworking the emulator's initialization path; (b) vendoring
libgme (dropping the submodule and committing a full copy) instead of
forking it -- rejected because it would forfeit tracking upstream security
and bug fixes. Forking with a minimal, additions-only C API (see the
modification history below) was chosen instead: it adds exactly one
read-only snapshot accessor, changes no existing behavior, and keeps the
modification surface small and auditable.

For the full design record and rejected-alternatives detail, see
nt-chiptune-player's ADR 0023 (secondary reference, if accessible --
https://github.com/deltamodulation/nt-chiptune-player/blob/main/docs/adr/0023-libgme-fork-minimal-c-api.md
-- that repository's visibility is not guaranteed, so this section is
written to stand on its own without it).

## Modification history

### 2026-08-17 -- Add read-only `gme_hes_channel_state` C API

Commit `ecfcf9e`. Adds a minimal, additions-only C API
(`gme_hes_channel_state` in `gme/gme.h`) that exposes a read-only snapshot of
a HES (PC Engine/HuC6280 PSG) oscillator's raw state: enable/DDA/noise flags,
channel volume, balance, period, noise frequency, and the already-synthesized
linear gain per stereo side. This is needed by nt-chiptune-player to
reconstruct per-channel pitch/pan/volume for a visualizer without duplicating
the chip's log-volume table or register decoding. Purely additive: no
existing behavior is changed.

Files touched: `gme/gme.h`, `gme/gme.exports`, `gme/Hes_Apu.h`,
`gme/Hes_Apu.cpp`, `gme/Hes_Emu.h`, `gme/Hes_Emu.cpp`.

### 2026-08-19 -- LGPL modification notices, cleanup, and documentation

- Added an in-file "Modified <dates> by nt-chiptune-player project" notice
  (LGPL-2.1 §2(b)) to the header of each file touched by the 2026-08-17
  change, and added this file.
- `gme/Hes_Emu.cpp`: replaced a C-style cast with `static_cast` in
  `gme_hes_channel_state()` for readability/consistency with the rest of the
  codebase's style; no behavior change.
- `gme/Hes_Emu.cpp`: added `BLARGG_EXPORT` to the *definition* of
  `gme_hes_channel_state()` to match its declaration in `gme/gme.h`. This is
  a **no-op**: the actual export/visibility control for this build is
  `gme/gme.exports` (a linker version script), and the symbol was already
  exported via that mechanism plus the declaration-side `BLARGG_EXPORT` in
  `gme.h` (which `Hes_Emu.cpp` includes). The change is purely for
  declaration/definition consistency and readability.
- `gme/gme.h`: repointed the `gme_hes_channel_state` doc comment's rationale
  reference from an internal `AGENTS.md`/README mention to this file's
  "Design rationale" section above (primary reference), with
  nt-chiptune-player's ADR 0023 kept as a secondary, may-not-be-accessible
  pointer for readers who want the full design record.
- `gme/gme.h`: added a one-line comment on `gme_hes_channel_state_t` noting
  its struct layout is frozen for ABI compatibility with the
  nt-chiptune-player JNI bridge (append-only; no reordering/removal).

No functional/behavioral change in this update; golden-test bit-exactness of
the HES decode path is preserved.

### 2026-08-30 -- Fix out-of-bounds `code_map` read on corrupted/malformed HES data (SEGV)

`gme/Hes_Cpu.cpp`, in `Hes_Cpu::run`: added `pc &= 0xFFFF;` immediately after the
`loop:` label. This is the **first behavior-changing patch in this fork** -- the
2026-08-17 and 2026-08-19 changes above were additions-only / no-op by design (see
their entries and the "Design rationale" section, both of which describe only
those two commits, not a blanket policy for all future changes to this fork).

Root cause: `pc` is declared `uint_fast16_t`, which is a 32-bit type on both MSVC
and Android NDK toolchains. It is masked back to 16 bits only on taken branches
and on `JMP`/`JSR`/`RTS`/`RTI`. Straight-line execution through corrupted or
out-of-spec instruction bytes -- including the pre-existing `default:` (illegal
opcode) case, which upstream already treats as a 1-byte/2-cycle NOP and continues
executing -- never touches those masking sites, so on malformed input `pc` can
grow past `0xFFFF` without bound. `state_t::code_map` has exactly 9 entries,
covering only address range `$00000`-`$11FFF`; once `pc >> page_shift` reaches 9,
the read indexes past the end of `code_map` into adjacent struct fields. On MSVC
x64 this reads `state_t::base`/`state_t::time` (an `int32_t` pair) as a pointer,
and the next instruction fetch dereferences it, producing a SEGV. This is
unrelated to opcode legality -- it reproduces even when the corrupted region is
filled entirely with `$EA` (real-hardware NOP); what matters is that execution
never re-enters a PC-masking site.

The fix mirrors real HuC6280 hardware, which wraps the program counter at 16
bits unconditionally, every cycle -- not only on branches/jumps.

Verified locally (nt-chiptune-player coordinator, pre-push):
- 18 corrupted-file repros + an 80-run fuzz sweep (98 runs total) against the
  pre-fix build reproduced the SEGV; against the post-fix build, 0/98 crashed.
- Well-formed files are bit-exact before and after: full-PCM-sample hashes for
  Final Soldier and Gradius across 12 tracks x 30.7s (24 runs) match exactly.
  This is expected -- well-formed HES data never drives `pc` past `$FFFF`, so the
  added mask is a no-op on any file this engine already played correctly.

Files touched: `gme/Hes_Cpu.cpp` (one-line fix + explanatory comment + in-file
LGPL-2.1 §2(b) modification notice).

### 2026-08-31 -- Fix `cpu_write` always dispatching on `mmr[0]` instead of the target page (Issue #192)

`gme/hes_cpu_io.h`, in `Hes_Emu::cpu_write` and the sibling `CPU_WRITE_FAST_`
macro: evaluate the target page (`addr >> page_shift`) *before* masking `addr`
down to a page-local offset, instead of after. This is a **behavior-changing
patch** (second one in this fork, after the 2026-08-30 SEGV fix above).

Root cause: both `cpu_write` and `CPU_WRITE_FAST_` computed `write_pages [addr
>> page_shift]` correctly (before masking), but then masked `addr &= page_size
- 1` and only afterwards evaluated `mmr [addr >> page_shift]` to decide whether
to dispatch to `cpu_write_()` (the special-I/O handler). Since the masked
`addr` is always `< page_size`, `addr >> page_shift` is always `0` after
masking, so the dispatch check always looked at `mmr[0]` regardless of which
page was actually being written. The sibling read path, `Hes_Emu::cpu_read`,
already gets this right -- it evaluates `mmr [addr >> page_shift]` before any
masking (in fact `cpu_read` never masks `addr` at all, since it does not need
a page-local offset). This was previously logged as a known-but-unfixed
upstream bug (see `Hes_Emu::cpu_write` entry removed from "Known upstream
bugs" below); memory safety was never at risk (`addr` stayed within the masked
page's bounds, and `mmr[0]` is a valid index), so this is a pure
correctness/dispatch fix, not a security fix.

The fix: compute `page = addr >> page_shift` once, before masking `addr`, and
use `page` (instead of the freshly-masked `addr >> page_shift`) in the `mmr[]`
lookup. This mirrors `cpu_read`'s order of operations.

Verified locally (nt-chiptune-player coordinator, pre-push):
- Real-data regression: rendered tracks 0-40 (41 tracks each, 8s @ 48kHz
  stereo) of Final Soldier and Gradius (82 renders total) with a pre-fix and a
  post-fix build of `spike_hes2wav`; all 82 output WAV files are byte-for-byte
  identical between the two builds (0/82 differ). This is consistent with the
  bug never having been observed to affect real HES data (see Issue #192):
  `write_pages[page]` being null (the precondition for the `mmr[]` check to
  even run) combined with `mmr[page] != 0xFF` while `mmr[0] == 0xFF` (or vice
  versa) apparently does not occur in these titles' actual mmr configurations.
- `ctest` (core host-debug preset): 243/243 passed, including the HES golden
  bit-exactness tests (`Golden.BitExactAgainstManifest` et al.), confirming no
  regression in the existing golden-test corpus either.

Files touched: `gme/hes_cpu_io.h` (four-line fix across `cpu_write` and
`CPU_WRITE_FAST_` + in-file LGPL-2.1 §2(b) modification notice -- this file had
no prior in-file notice, unlike its siblings, since it was untouched by the
2026-08-17/2026-08-19 additions-only changes).

### 2026-09-03 -- Rename `CPU_WRITE_FAST_`'s local `page_` to `hes_write_page_` (Issue #221)

`gme/hes_cpu_io.h`, in the `CPU_WRITE_FAST_` macro added by the 2026-08-31 patch
above: renamed the macro-local variable `page_` to `hes_write_page_`. This is a
**pure rename, no behavior change** -- naming cleanup only, deferred from PR #218
(Issue #192's review, Round 1 L-2) to be bundled with the next fork change rather
than spending a standalone fork commit on it.

Rationale: nt-chiptune-player's codebase convention reserves a trailing `_` for
member variables (e.g. `emu_track_ended_` / `warning_` / `ignore_silence_`), so a
macro-local variable shaped like `page_` misleads a reader into thinking it is a
member. `page_` is confined to the macro body -- confirmed via a fork-wide grep
that no other file (`Hes_Cpu.cpp` / `Hes_Cpu.h` etc.) references an identifier
named `page_`, so the rename cannot collide with or shadow anything.

Verified locally (nt-chiptune-player coordinator, pre-push): `ctest` (core
host-debug preset) full suite green, golden HES bit-exactness tests included --
expected, since a macro-local rename cannot change generated code.

Files touched: `gme/hes_cpu_io.h` (rename only, three occurrences within
`CPU_WRITE_FAST_`; updated the file's in-file modification-notice date list to
add 2026-09-03).

### 2026-09-04 -- Add opt-in `gme_hes_set_observe_interval_ms` C API (Issue #321)

Adds a minimal, **additions-only** C API that lets the caller shorten the internal
Blip_Buffer emulation-batch length of a HES emulator. Upstream fixes that batch at
`1000 / 20` ms (50 ms) in `Classic_Emu::set_sample_rate_`, and because the
emulator only advances the CPU/APU one whole batch at a time, 50 ms is also the
finest resolution at which the `gme_hes_channel_state` accessor added on
2026-08-17 can observe register state. nt-chiptune-player publishes its visualizer
snapshot at 60 Hz, so any register change faster than 50 ms (a fast arpeggio, for
instance) was structurally invisible to it.

Files touched (all additions, no existing line modified):

- `gme/Classic_Emu.h` / `gme/Classic_Emu.cpp`: new `protected` member
  `blargg_err_t Classic_Emu::set_buffer_length_ms( int msec )`. It calls
  `buf->set_sample_rate( sample_rate(), msec )`, which is safe to do *after* load
  because upstream's `Blip_Buffer::set_sample_rate()` preserves `clock_rate_` and
  clears the buffer. The member is `protected` on purpose: the public surface of
  this shared base class is unchanged for every `Classic_Emu`-derived format.
- `gme/Hes_Emu.h`: `Hes_Emu::set_observe_interval_ms( int )`, a one-line
  re-export of the base member -- the only public exposure of the new capability.
- `gme/Hes_Emu.cpp`: `extern "C" gme_hes_set_observe_interval_ms( Music_Emu*, int )`.
  The type check uses `gme_type_t` (`me->type() != Hes_Emu::static_type()`), not
  `dynamic_cast`, because libgme is built with RTTI disabled.
- `gme/gme.h`: declaration and contract comment.
- `gme/gme.exports`: the new symbol, required by the linker version script when
  building the shared library (`GME_BUILD_SHARED=ON`).

Range check: `msec` outside `1..1000` is rejected with an error string before it
reaches upstream code. Upstream's `Blip_Buffer::set_sample_rate()` computes
`(new_rate * (msec + 1) + 999) / 1000` in `long`, which overflows where `long` is
32-bit (MSVC / LLP64), and guards the result only with `assert( 0 )` -- a no-op
under `NDEBUG`, where it would silently over-allocate instead.

**The default is untouched.** A caller that never invokes this API gets exactly
upstream's 50 ms batch; nothing in the existing code paths reads any new state,
because the patch stores none.

The per-file LGPL-2.1 §2(b) modification notice is added here as a **new** line
rather than by extending the existing `Modified <dates>` line, so that this patch
keeps its additions-only property (see the verification below).

Verified locally (nt-chiptune-player, MSVC x64):

- Additions-only: `git diff --numstat 71199af..HEAD` deletion column is `0` for
  all six files.
- **Default behavior unchanged**: with this patch applied to the submodule and the
  consuming project *not* calling the new API, nt-chiptune-player's
  `ctest --preset host-debug` was green at **298/298**, including
  `Golden.BitExactAgainstManifest` (bit-exact PCM against the pre-existing golden
  hashes for both HES and MDX reference renderings) and `Golden.ChunkSizeInvariance`.
  This is a one-shot experiment: once the consuming project starts calling the API
  the HES golden hashes change by design, so the evidence is recorded here.
- Effect when opted in: on `PL91001` (Magical Chase) track 12, counting distinct
  `period` values observed on channel index 1 over the 18-24 s window, the default
  50 ms batch yields **3** transitions while a 16 ms batch yields **359** -- the
  latter matching the ground truth measured by instrumenting register writes
  directly.
- Range rejection: `msec` of `0`, `-1`, `1001` and `100000` all return
  `"Invalid buffer length"` and never reach `Blip_Buffer::set_sample_rate()`.

### 2026-09-12: `gme_nsf_channel_state` + `gme_nsf_set_observe_interval_ms` (Issue #558)

Same rationale as the HES additions above (ADR 0023 region 1, additions-only):
nt-chiptune-player's NSF engine needs read-only per-channel state (2A03 APU +
optional VRC6/VRC7/FDS/MMC5/N163/S5B expansion chips) for the same 30-60Hz
visualization snapshot HES already gets. Files touched (all additions-only --
new methods/structs/exports, no existing behavior changed):

- `gme/gme.h`: `gme_nsf_channel_state_t` struct (field composition mirrors
  `gme_hes_channel_state_t`) and the two new C API declarations.
- `gme/Nes_Apu.h`/`.cpp`: `Nes_Apu::get_osc_state()` -- covers the base 2A03
  channels (square1/2, triangle, noise, dmc) via the existing `length_counter`/
  `Nes_Envelope::volume()`/`period()` accessors, reused unmodified by MMC5 (see
  below).
- `gme/Nes_Vrc6_Apu.h`/`.cpp`, `gme/Nes_Vrc7_Apu.h`/`.cpp`: `get_osc_state()`
  decoding the documented VRC6/VRC7 register layout (see the getter's own
  comment for the bit layout, taken from each chip's existing `write_osc`/
  `write_data`/`run_square`/`run_saw` implementations).
- `gme/Nes_Mmc5_Apu.h`: `get_osc_state()` -- thin index-remapping wrapper over
  `Nes_Apu::get_osc_state()` (same remap `osc_output()` already does), header-
  only like the rest of this class.
- `gme/Nes_Namco_Apu.h`/`.cpp`, `gme/Nes_Fme7_Apu.h`/`.cpp`,
  `gme/Nes_Fds_Apu.h`/`.cpp`: `get_osc_state()`. **ponytail-scoped**: Namco
  (N163) and FDS use a reduced heuristic (last synthesized amplitude /
  envelope gain as the sole enabled/volume signal) rather than a full register
  decode, because their channel-to-register mapping is either
  runtime-configured (N163: channel count read from a control register) or
  spread across an LFO+sweep pair with no single pitch register (FDS). FME-7/
  S5B gets a full register decode (its register file has one fixed layout).
  See the ponytail comment on each getter for the precise ceiling and the
  upgrade path if per-chip pitch display accuracy for N163/FDS is needed.
- `gme/Nsf_Emu.h`/`.cpp`: `Nsf_Emu::channel_state()` dispatches to whichever
  chip owns voice `i`, replicating `set_voice()`'s existing index-subtraction
  chain (including the VRC6 "put saw first" reindexing) so that
  `gme_nsf_channel_state`'s index always names the same voice
  `gme_voice_count()`/`gme_voice_name()` do. `Nsf_Emu::set_observe_interval_ms`
  re-exports the already-shared `Classic_Emu::set_buffer_length_ms` (see the
  2026-09-04 entry above) the same way `Hes_Emu::set_observe_interval_ms` does
  -- no new logic, same range check and call-order contract (after load,
  before `gme_start_track`).
- `gme/gme.exports`: the two new symbols.

**The default is untouched.** A caller that never invokes
`gme_nsf_set_observe_interval_ms` gets exactly upstream's 50 ms batch, same as
NSF always has; `gme_nsf_channel_state` only reads existing oscillator state,
it writes nothing.

Verified locally (nt-chiptune-player, MSVC x64): with this patch applied and
the consuming project's NSF engine wired to call these APIs,
`ctest --preset host-release` golden hashes for the pre-existing HES and MDX
reference renderings are unchanged (see the PR that references this commit for
the exact run). Additions-only is `git diff --stat <old-pin>..HEAD` in
`third_party/game-music-emu` showing only insertions across the files listed
above, no deletions to pre-existing lines.

### 2026-09-12: VRC7/FDS/N163 exact `period` decode for keycode display (Issue #569)

Follow-up to the 2026-09-12 `gme_nsf_channel_state` entry above: that entry's
ponytail scope cut left `period` unset (FDS/N163) or missing the octave/block
bits (VRC7) for these three chips, so the consuming project's `keycode_for()`
could not reconstruct pitch for them at all (always `0xFF`). This entry
upgrades exactly those three `get_osc_state()` getters -- no other file
changes, no ABI change (the frozen `gme_nsf_channel_state_t` struct layout is
unchanged; only what `period` computes for these three chip_ids changes):

- `gme/Nes_Vrc7_Apu.cpp`: `get_osc_state()` now decodes the F-number's
  missing octave/block bits (`regs[1]` bits 1-3, alongside the bit-0 high
  F-number bit already read) and converts to the chip-independent
  "normalized period" convention documented on the getter (`hz =
  nes_cpu_clock/(period+1)`), matching the convention the consuming project's
  `keycode_for()` already uses for 2A03/VRC6/S5B (divisor=1 case).
- `gme/Nes_Fds_Apu.cpp`: `get_osc_state()` now reads the existing
  `$4082`/`$4083` wavetable frequency registers (same registers `run_until()`
  already reads) and converts them the same way.
- `gme/Nes_Namco_Apu.cpp`: `get_osc_state()` now reads the existing
  per-channel frequency/wave-size registers and the active-channel-count
  register (same registers `run_until()` already reads) and converts them
  the same way. The ponytail note on the header (last_amp-only *volume*
  signal) still applies -- only pitch/`period` was upgraded, not volume.

No behavior change to audio synthesis or any pre-existing getter output other
than these three `period` fields (previously 0/incomplete, now populated).
Verified locally (nt-chiptune-player, MSVC x64): `ctest --preset host-debug`
golden hashes for the pre-existing HES/MDX/NSF reference renderings are
unchanged after this patch (see the PR referencing this commit for the exact
run); `git diff --stat <old-pin>..HEAD` in `third_party/game-music-emu` shows
insertions only in the three files above (no deletions to pre-existing
lines, aside from the two `period` assignment lines each getter replaces
with the new decode).

### 2026-09-12 (2): Fix FDS keycode octave error, dead N163 guard note, PR #570 review Round 1 (Issue #569)

Follow-up to the same-day `get_osc_state()` entry above (2f27151), addressing
PR #570 review round 1 findings on the fork side:

- `gme/Nes_Fds_Apu.cpp` `get_osc_state()` (**H-1, bug fix**): the normalized
  `period` conversion was missing a `wave_size` (0x40=64) factor. `run_until()`
  clocks one wave *sample* every `fract_range/freq` (fract_range=65536) CPU
  cycles, and a full cycle is `wave_size` samples, so `hz = clock*wave_freq /
  (65536*wave_size)`, not `clock*wave_freq/65536` as the first version
  computed. This put every FDS keycode 6 octaves (72 semitones) too high.
  Fixed by multiplying by `wave_size`. Also reverted an unnecessary edit to
  the pre-existing `run_until()` line (it had been changed from `regs(0x4083)`
  to `regs_[0x4083-io_addr]` even though `run_until()` is non-const and the
  original `regs()` accessor already worked there -- only the new *const*
  getter needed the direct array access; **M-1**), and corrected a stale
  comment above the getter that still said "period is left at 0" (**L-1**),
  and documented that the getter approximates with the raw frequency register
  rather than `run_until()`'s post-sweep/modulation `freq` (**L-2**).
- `gme/Nes_Namco_Apu.cpp` `get_osc_state()` (**SEC-L-1, comment only**): added
  a comment noting the `wave_size != 0` check mirrors `run_until()`'s
  identically-shaped (and equally unreachable, `wave_size`'s structural
  minimum is 4) defensive check -- not an actual guard, kept only for
  parity/readability.

No ABI change, no change to any other getter's fields. `git diff --stat
2f27151..<this commit>` shows only `gme/Nes_Fds_Apu.cpp` and
`gme/Nes_Namco_Apu.cpp`. Verified locally: `ctest --preset host-debug`
376/376 green (mutation-confirmed: reverting the `wave_size` factor
reproduces the old wrong value, see PR #570 for the raw failing output).

### 2026-09-12 (3): Document the FDS keycode clamp's saturation region, PR #570 review Round 2 L-2 (Issue #569)

Comment-only follow-up to the Round 1 H-1 fix above: documents that the
`wave_size` factor added in that fix makes the `norm > 65535` clamp
reachable for very low `wave_freq` (below `wave_size`=64), saturating to a
keycode near MIDI ~21 (A0) for pitches under ~27 Hz -- far below any
musically intended FDS pitch. No code change, no ABI change, no behavior
change (the clamp itself is unmodified; only a comment was added explaining
when it engages).

### 2026-09-12 (4): N163 `get_osc_state()` full register decode, replacing the last_amp heuristic (Issue #572)

The ponytail-scoped heuristic documented above (last synthesized amplitude as
the sole enabled/volume signal) turned out to have a real-world bug, not just
reduced pitch accuracy: `run_until()` only updates `oscs[i]` for `i` in
`[osc_count-active_oscs, osc_count)` (the RAM-configured active-channel
range), so any index outside that range keeps whatever `last_amp` it last had
while active -- `osc.last_amp != 0` then reports it enabled forever (a level
meter stuck at its last value, a keyboard key lit for a channel that is
silent because N163's active-channel count went down). Deactivating a channel
by lowering the active count in `$7F` never zeroes its stale `last_amp`.

Fixed by decoding the RAM registers `run_until()` itself gates on, the same
approach `Nes_Fme7_Apu::get_osc_state()` already uses: `reg[0x7F]` bits 4-6
for `active_oscs` (only indices `>= osc_count-active_oscs` can be enabled),
`osc_reg[4] & 0xE0` for the frequency-enable gate, `osc_reg[7] & 15` for the
4-bit volume (now surfaced as `channel_vol`, previously hardcoded to a fixed
15 whenever `enabled`). `period` decode (Issue #569) and its `wave_size`
formula are unchanged. `gain_l`/`gain_r` are zeroed when disabled rather than
leaking the last stale `last_amp`.

- `gme/Nes_Namco_Apu.cpp` `get_osc_state()`: replaced the enabled/channel_vol
  logic as above; comment on the getter and the ponytail note in
  `Nes_Namco_Apu.h` updated to match (the h file's ponytail note about
  `channel_vol` being fixed-15 no longer applies -- period decode note is
  unchanged).

No ABI change (same `gme_nsf_channel_state_t` fields, same meaning). No
change to `run_until()` (audio output path untouched, ADR 0023 region 1).
`git diff --stat 083fc5b..<this commit>` shows only `gme/Nes_Namco_Apu.h`/
`.cpp` and this file.

Note: `enabled` is not visualization-only -- nt-chiptune-player's
`is_channel_keyon()` (core/src/nsf/nsf_engine.cpp) reads the same field for
both the visualization snapshot and the S4 silence-detection accumulator
(PR #573 review Round 1 M-5). This change makes `enabled` stricter (a
previously-stuck-true channel now correctly reports false), which only
tightens S4's silence detection -- it cannot make an audible channel report
silent. Direction is safe; existing real-data golden hashes are unchanged.

### 2026-09-12 (5): N163 `get_osc_state()` also mirrors run_until()'s low-frequency skip (PR #573 review Round 1 M-4)

The (4) fix above still missed one of `run_until()`'s three skip conditions:
`if ( freq < 64 * active_oscs ) continue;`. A channel whose frequency falls
below that floor produces no output from `run_until()` at all, but the (4)
version of `get_osc_state()` did not check it, so such a channel could still
report `enabled=true` -- the same class of bug (4) fixed, on a smaller
surface (a channel that never produces output, rather than one that used to
and got deactivated).

- `gme/Nes_Namco_Apu.cpp` `get_osc_state()`: folded `freq >= 64 * active_oscs`
  into the `enabled` expression (computed `freq` once, reused for both
  `enabled` and the existing `period` calculation -- no behavior change to
  `period`).

No ABI change. No change to `run_until()`. Verified locally: ctest (core
host-debug preset) 377/377 green (bit-exact golden unaffected -- this getter
is not on the audio path).

### 2026-09-12 (6): 2A03 square/noise `get_osc_state()` also mirrors run()'s mute conditions (PR #573 review, user device report)

After the N163 fix above, the user found the same class of bug on the 2A03
side: `Nes_Apu::get_osc_state()`'s square (PUL1/PUL2) case gated `enabled` on
`length_counter > 0` alone, never checking the mute conditions
`Nes_Square::run()` itself applies (`volume() == 0`, `period < 8`, or a sweep
push moving `period >= 0x800`). The length counter is note-duration
bookkeeping; it does not go to zero just because the envelope decayed to
silence, so a channel could sit at `enabled=true`/`channel_vol=0` indefinitely
-- confirmed on real data (Megami Tensei II and user-provided King of Kings,
both showing PUL1/PUL2 stuck at `enabled=true, volume=0` for the entire
observed 300-frame window, ~19s). The noise case had the analogous gap
(`Nes_Noise::run()` mutes on `volume()==0`, `get_osc_state()` didn't check it).

Fixed by mirroring `Nes_Square::run()`'s mute check verbatim (same sweep
`offset`/`negate_flag` computation) and adding `volume()!=0` to the noise
case.

- `gme/Nes_Apu.cpp` `get_osc_state()`: square case now computes `period`,
  `volume`, and the sweep-overflow `offset` the same way `run()` does, and
  ANDs `!muted` into `enabled`; noise case ANDs `volume!=0` into `enabled`.

No ABI change. No change to `run()`/`run_until()` (audio output path
untouched). Verified locally: ctest (core host-debug preset) 378/378 green
(bit-exact golden unaffected -- this getter is not on the audio path).

### 2026-09-12 (7): N163 `get_osc_state()` comment-only follow-up (PR #573 review Round 2 L-5)

`freq != 0` in the `period` calculation's guard is unreachable once `enabled`
(which now implies `freq >= 64*active_oscs >= 64`) gates the whole block --
documented this alongside the pre-existing `wave_size != 0` unreachability
note. No code change, no behavior change.

### 2026-09-12 (8): 2A03 triangle get_osc_state() also mirrors run()'s timer_period floor (PR #573 review Round 3 M-11)

The square/noise fix above (entry 6) still left the same class of gap on the
triangle case: `Nes_Triangle::run()` mutes when
`!(length_counter && linear_counter && timer_period >= 3)` (`timer_period =
period() + 1`), but `get_osc_state()`'s triangle case only checked
`length_counter > 0 && linear_counter > 0`, missing `timer_period < 3`.

- `gme/Nes_Apu.cpp` `get_osc_state()`: triangle case now also requires
  `osc.period() + 1 >= 3` in `enabled` (computed once, matching `run()`'s
  `timer_period` naming/formula exactly).

No ABI change. No change to `run()`/`run_until()`. Verified locally: ctest
(core host-debug preset) 378/378 green (bit-exact golden unaffected).

**Known limitation (documented, not a defect in this fix)**: unlike the
square/noise fix, this one has no dedicated regression test. A host-side
dump of both real NSF files already in this repo's test corpus (King of
Kings, Megami Tensei II) over 300 render frames each found the triangle
channel's `period` never drops below ~257 (far above the `timer_period < 3`
threshold), so there is no real data available to exercise this branch, and
authoring a synthetic NSF ROM that drives the triangle at that extreme a
frequency is out of scope for this fix. The change is verified by direct
comparison against `Nes_Triangle::run()`'s condition (verbatim match) and by
the full existing test suite remaining green.

### 2026-09-13: NSF FDS + bank-switched titles -- `$5FF6`/`$5FF7` (`$6000`-`$7FFF` window) were never handled (Issue #578)

nt-chiptune-player Issue #578: a machine sweep of real NSF + M3U data found
21 tracks across 3 FDS-equipped, bank-switched titles (Almana no Kiseki,
Castlevania 2 - Simon's Quest, Famicom Grand Prix II) that never produced
audible output, plus one title (The Legend of Zelda 2) whose every track
failed to load at all.

Root cause, confirmed by instrumentation (temporary, not committed) that
dumped writes into `Nsf_Emu::cpu_write` and `Nes_Fds_Apu::write_` while
rendering Almana no Kiseki track 0/1: `Nsf_Emu` only ever mapped the 8
standard bank-select registers `$5FF8`-`$5FFF` (selecting 4KB pages into
`$8000`-`$FFFF`). Per the NSF spec, an FDS-equipped, bank-switched title also
uses `$5FF6`/`$5FF7` to bank-switch the `$6000`-`$7FFF` FDS RAM window
(initialized from header bank bytes 6/7, the same bytes already used for
`$5FFE`/`$5FFF`), but this fork's `cpu_write` had no case for those two
addresses -- writes to them silently fell through to the unmapped-write
debug path and were dropped. Since NSF drivers commonly stage a song's FDS
wavetable and/or code through that window before playing a note, the window
staying permanently zero-filled left either dead code (crash/no-op) or an
all-zero FDS wavetable (silent output) at that address range, depending on
the title. Separately, `Nsf_Emu::load_()` rejected `load_addr`/`init_addr`
below `rom_begin` ($8000) unconditionally; Zelda 2's NSF places `load_addr`
at `$6000` (inside the FDS window), which this floor rejected outright as
"Corrupt file", independent of the bank-switch bug.

Fixed, scoped to FDS-equipped, **bank-switched** titles only (`fds &&
fds_bankswitched`; a non-bank-switched FDS title -- header `banks[]` all
zero -- keeps the exact pre-fix behavior on both counts below, per PR #580
review M-1/M-2, see the 2026-09-13 follow-up entry further down for why the
initial version of this patch gated on `fds` alone and what changed):

- `gme/nes_cpu_io.h` `cpu_write()`: added a case for `$5FF6`/`$5FF7` (checked
  before the existing `$5FF8`-`$5FFF` bank_select_addr case, gated on
  `fds && fds_bankswitched`) that copies the selected 4KB ROM bank directly
  into the `sram` array at offset 0/`bank_size`. This mirrors the existing
  `$5FF8`-`$5FFF` case's bank lookup (`rom.mask_addr`/`rom.at_addr`) but
  targets `sram` instead of `cpu::map_code`, because reads of `$6000`-`$7FFF`
  already go through the flat `sram` array in `cpu_read()` (not through
  `cpu::get_code`), and that same `sram` buffer is what `map_code(sram_addr,
  ...)` in `start_track_` points CPU code fetches at -- so writing into
  `sram` keeps both instruction fetch and data reads of that window
  consistent with the newly-selected bank. A non-bank-switched FDS title's
  writes to `$5FF6`/`$5FF7` fall through to the unmapped-write debug path,
  same as before this fix (such a title has no declared bank data for this
  window and may be using `$6000`-`$7FFF` as ordinary work/battery RAM,
  already read/written unconditionally as flat `sram` elsewhere).
- `gme/Nsf_Emu.h`/`gme/Nsf_Emu.cpp`: added a `fds_bankswitched` member,
  detected in `load_()` from the header alone (nonzero `header_.banks[i]`,
  same condition the existing bank-assignment loop already used to decide
  whether to copy the raw header bank array into `initial_banks`) before the
  address-floor check below, since both need it. `start_track_()` also
  applies `initial_banks[6]`/`initial_banks[7]` to `$5FF6`/`$5FF7` via the
  new `cpu_write` case (in addition to their existing, unchanged application
  to `$5FFE`/`$5FFF` via the 8-register loop) when `fds && fds_bankswitched`,
  matching the NSF spec's initial-value rule for FDS titles.
- `gme/Nsf_Emu.cpp` `load_()`: the `load_addr < rom_begin || init_addr <
  rom_begin` rejection now uses `sram_addr` ($6000) instead of `rom_begin`
  ($8000) as the floor when `fds && fds_bankswitched`, since such titles may
  legitimately place load/init inside the FDS RAM window. A non-bank-switched
  FDS title keeps the original `rom_begin` floor and the original "Corrupt
  file" rejection for `load_addr` < $8000 (no declared bank data exists to
  seed the window in that case, so `first_bank` would otherwise go negative
  and only alias into $8000+ while leaving the window zero-filled).

Verified against real data (`test-data/nsf`, not committed; see
`docs/research/2026-09-13-issue578-nsf-silent-m3u-tracks.md` for the
before/after measurement): 9 of Almana no Kiseki's 10 previously
never-audible M3U tracks, and all of Castlevania 2's and Famicom Grand Prix
II's previously never-audible tracks, are now audible; Zelda 2 now loads
successfully. Track 0 ("Almana Stolen") remains silent after this fix -- its
FDS driver explicitly sets the wave-halt bit (`$4083` bit 7) during its init
routine and no further FDS register writes are observed for the remainder of
the song's declared length in this fork's emulation, which may be a genuine
compositional silence (a short stinger/cutscene cue) or a separate,
unconfirmed emulation gap; tracked as a known limitation, not re-opened by
this fix (see ADR 0070 addendum for Issue #578).

No ABI change. Bit-exact golden output unaffected: verified locally with
`ctest` (core host-debug preset), full suite green (see the 2026-09-13
follow-up entry below for the post-review test count). This fix's gate is
`fds && fds_bankswitched`, and `core/tests/golden/manifest.tsv` (2 NSF rows:
`Super Mario Bros. ...nsf` = 2A03-only, `vrc6-init.nsf` = VRC6-only, verified
by reading the manifest directly -- it has no `chip_flags` column to `git
grep` for) contains no FDS-equipped NSF, so the new code paths are not
exercised by the golden fixtures at all. Golden green therefore does not
demonstrate correctness of the new code paths; see nt-chiptune-player's ADR
0023 addendum for Issue #578 for what evidence does (real-data before/after
plus a corpus-invariance check over the tracks the fix does not touch).

### 2026-09-13 (follow-up): tighten the Issue #578 gate to `fds && fds_bankswitched` (PR #580 review M-1/M-2)

Code review on nt-chiptune-player PR #580 (M-1/M-2) found that the initial
version of the Issue #578 patch above gated `cpu_write()`'s new `$5FF6`/
`$5FF7` case on `fds` alone, while `start_track_()`'s initial-value
application already gated on `fds && fds_bankswitched`. This asymmetry meant
an FDS-equipped title that does **not** declare bank switching (header
`banks[]` all zero) would, after the initial patch, have any runtime write to
`$5FF6`/`$5FF7` treated as a bank-select and overwrite 4KB of its
`$6000`-`$7FFF` window with unrelated ROM bytes -- a window such a title may
be using as ordinary work/battery RAM. Separately, the `load_()` address
floor relaxation had the same gap: a non-bank-switched FDS title with
`load_addr` < `$8000` would newly pass the address check (gate was `fds`
alone) but get no bank-6/7 seed data for the window (only bank-switched
titles copy `header_.banks` into `initial_banks`), turning a previous
explicit "Corrupt file" rejection into a silent, hard-to-diagnose failure.

Fixed by moving the bank-switch declaration check (nonzero `header_.banks[i]`)
earlier in `load_()` -- it no longer depends on `load_addr`/`rom.set_addr()`
having run -- and using it consistently in all three places: the `cpu_write()`
`$5FF6`/`$5FF7` case, `start_track_()`'s initial-value application (already
correct), and the `load_()` address floor. A non-bank-switched FDS title now
gets byte-for-byte the same behavior as before the Issue #578 patch on both
counts: `$5FF6`/`$5FF7` writes fall through to the unmapped-write debug path,
and `load_addr`/`init_addr` < `$8000` is still rejected as "Corrupt file".

No real-data title in this repo's `test-data/nsf` corpus exercises the
non-bank-switched-FDS-with-low-load-addr combination this closes a gap for
(all 4 titles affected by the original Issue #578 fix are bank-switched), so
this change is unverified against real data; it is verified by (a) the
existing Issue #578 regression tests (2 real-data + 2 synthetic, unaffected
-- all 4 titles are bank-switched) remaining green, and (b) code reading
confirming the three gate sites now use the identical condition.

Also added, same review round:
- `gme/Nsf_Emu.cpp` constructor: initialize `fds_bankswitched = false`
  (M-1's sibling nit L-1 -- matches the existing `fds = 0` etc. discipline;
  `load_()` was already the only place it was previously set, before any
  code path could read it, so this is defense-in-depth, not a fix for an
  observed bug).

Files touched: `gme/nes_cpu_io.h`, `gme/Nsf_Emu.cpp`. No ABI change. Verified
locally: `ctest` (core host-debug preset) full suite green (382 tests: adds
`NsfEngine.FdsInitialBankApplicationEnablesAudioSynthetic`, a second CI-run
synthetic regression test for the `start_track_()` initial-application path
specifically, per PR #580 review M-6).

### Issue #587: pack the 2A03 noise period-table index instead of discarding it

`Nes_Apu::get_osc_state()`'s noise case (`index == 3`) previously always set
`out->period = 0` with the comment "not pitched in the musical sense; keycode
stays invalid". nt-chiptune-player (ADR 0072) now maps this channel's period
register to a keyboard position for visualization purposes (not a claim that
it is a musical pitch), which needs the raw 4-bit noise period-table index
(`regs[2] & 15`, values 0-15) to do the mapping. Changed `period` to carry
that index instead of the constant 0 -- ADR 0023 classification 1
(observation-only addition; `run_until()` and all other emulation behavior
are unchanged, the field is read-only and post-render). Updated the `period`
field doc comment in `gme.h` to note this per-voice meaning change (0 is now
a valid index for this voice, not "silent").

Files touched: `gme/Nes_Apu.cpp`, `gme/gme.h`. No ABI change (field width/
offset unchanged). `grep -rn "\.period" core/src core/tests` in the
superproject confirms no other consumer treats this voice's `period == 0` as
"invalid" after the nsf_engine.cpp change made in the same PR.

### Issue #651: pack the 2A03 DMC $4010 rate-index instead of discarding it

`Nes_Apu::get_osc_state()`'s dmc case (`index == 4`) previously always set
`out->period = 0` with the comment "playback rate, not a musical pitch".
nt-chiptune-player (ADR 0076) now maps this channel's `$4010` rate register to
a keyboard position for visualization purposes (not a claim that it is a
musical pitch), which needs the raw 4-bit rate index (`regs[0] & 0x0F`, values
0-15) to do the mapping -- same convention as the Issue #587 noise-voice
change above. Changed `period` to carry that index instead of the constant 0
-- ADR 0023 classification 1 (observation-only addition; `run_until()` and
all other emulation behavior are unchanged, the field is read-only and
post-render). Updated the `period` field doc comment in `gme.h` to note this
per-voice meaning.

Files touched: `gme/Nes_Apu.cpp`, `gme/gme.h`. No ABI change (field width/
offset unchanged).

### 2026-09-17 -- Add read-only `gme_spc_channel_state` C API for SPC (Issue #591)

Adds a minimal, additions-only C API (`gme_spc_channel_state` /
`gme_spc_set_observe_interval_ms` in `gme/gme.h`) for the SPC (SNES S-DSP)
emulator, following the same design rationale as the HES/NSF additions above
(ADR 0023 classification 1: additions only, no existing behavior changed).

`gme_spc_channel_state` exposes exactly four S-DSP register fields per voice
(`pitch`, `non`, `noise_rate`, `envx` -- see ADR 0075 裁定 7 for why only
these four): `Spc_Dsp::read()` was already `public`, but `Snes_Spc::dsp` and
`Spc_Emu::apu` are both `private`, so a new accessor was needed at each layer
to reach it from outside:
- `gme/Snes_Spc.h`: added `int dsp_read( int addr ) const { return dsp.read( addr ); }`.
- `gme/Spc_Emu.h` / `gme/Spc_Emu.cpp`: added `Spc_Emu::channel_state()`,
  which decodes the pitch/non/noise_rate/envx fields from the raw register
  values and is the only caller of the new `dsp_read()`.

`gme_spc_set_observe_interval_ms` mirrors `gme_hes_set_observe_interval_ms` /
`gme_nsf_set_observe_interval_ms`'s contract (opt-in, valid range 1..1000 ms,
call after load and before start_track) but not their mechanism: `Spc_Emu` is
not a `Classic_Emu` subclass, so `Classic_Emu::set_buffer_length_ms`
(Blip_Buffer resize) does not apply. Instead, `Spc_Emu::set_observe_interval_ms()`
resizes the `Fir_Resampler<24> resampler` member that `Spc_Emu::set_sample_rate_()`
already allocates at a fixed 50ms (`native_sample_rate / 20 * 2`) -- the same
buffer whose size bounds how often `play_()` re-enters the emulation core when
resampling is active. When the output rate equals `native_sample_rate`
(32000 Hz) the resampler is bypassed entirely (`play_()` takes the
`sample_rate() == native_sample_rate` branch straight into `play_and_filter`),
so the call is then a harmless no-op and the caller's own `gme_play()` chunk
size determines the effective granularity.

Both new C API entry points do their own `me->type() != Spc_Emu::static_type()`
check (RTTI is disabled in this build) and `gme_spc_channel_state` range-checks
`index` against `Snes_Spc::voice_count` (8) before it reaches
`Spc_Emu::channel_state()` -- same discipline as the HES/NSF entry points
(SEC-L-1: a caller bug must not translate into an out-of-bounds `Spc_Dsp`
register read across the C ABI boundary).

Files touched: `gme/gme.h`, `gme/gme.exports`, `gme/Snes_Spc.h`,
`gme/Spc_Emu.h`, `gme/Spc_Emu.cpp`.

### 2026-09-18 -- Rename `Snes_Spc::dsp_read` and add defense-in-depth range checks (PR #721 review, nt-chiptune-player#591)

Follow-up to the 2026-09-17 addition above, same Issue/PR. Two changes, both
additions-only / no behavior change to any existing code path (ADR 0023
classification 1):

- Renamed the new accessor from `dsp_read( int addr )` to `read_dsp_reg( int addr )`.
  `Snes_Spc` already declares a private `int dsp_read( rel_time_t )` (an
  unrelated CPU-time-scheduled $F2/$F3 port read, part of the pre-existing
  implementation). The two are overload-distinct by parameter type, so this
  was not a compile error, but the name collision invited confusion at call
  sites -- caught in nt-chiptune-player PR #721 code review.
- `read_dsp_reg` now range-checks `addr` itself (`(unsigned) addr <
  (unsigned) Spc_Dsp::register_count`) instead of trusting the caller, and
  `Spc_Emu::channel_state()` now also range-checks its own `i` parameter and
  zero-fills `*out` on an out-of-range index. `gme_spc_channel_state`
  (the C API) already range-checked `index` before this change, so no
  previously-reachable behavior changes; this is defense-in-depth for any
  future second caller added inside this fork (PR #721 review SEC-L-1/SEC-L-2).

Files touched: `gme/Snes_Spc.h`, `gme/Spc_Emu.cpp`.

### 2026-09-18 -- Add read-only `gme_gbs_channel_state` C API for GBS (Issue #599)

Adds a minimal, additions-only C API (`gme_gbs_channel_state` /
`gme_gbs_set_observe_interval_ms` in `gme/gme.h`) for the GBS (Game Boy
`Gb_Apu`) emulator, following the same design rationale as the SPC addition
above (ADR 0023 classification 1: additions only, no existing behavior
changed; ADR 0081 裁定 7).

`gme_gbs_channel_state` exposes three fields per voice (`keyon`, `volume`,
`period` -- see ADR 0081 裁定 5/6/7 for why only these three; duty, sweep,
wave RAM and the NR50/NR51 pan bits are deliberately left out). `keyon` is
not a single raw register bit: `Gb_Apu::get_osc_state()` (new, `gme/Gb_Apu.h`
/ `gme/Gb_Apu.cpp`) recomputes the full "would this voice currently be
audible" condition directly from the oscillator's registers -- the same gate
`Gb_Apu::run_until()` uses, plus the Square 1 sweep-overflow silence and the
Square/Wave out-of-range-frequency DC conditions that `Gb_Square::run()` /
`Gb_Wave::run()` apply -- because `run_until()` only evaluates any of this
when `osc.output` is non-NULL, so a muted voice (`gme_mute_voice()`) would
otherwise read as permanently silent regardless of its actual register state
(ADR 0081 裁定 5, ADR 0071 mute-row keyboard display). `Gbs_Emu::channel_state()`
(new, `gme/Gbs_Emu.h`) dispatches straight through to `apu.get_osc_state()`
since GBS has exactly one chip.

`gme_gbs_set_observe_interval_ms` mirrors `gme_hes_set_observe_interval_ms` /
`gme_nsf_set_observe_interval_ms`'s contract and mechanism exactly: `Gbs_Emu`
is a `Classic_Emu` subclass, so `Gbs_Emu::set_observe_interval_ms()` (new,
`gme/Gbs_Emu.h`) is a one-line re-export of the existing protected
`Classic_Emu::set_buffer_length_ms()` -- no code is added to `Classic_Emu`
itself (ADR 0060 裁定 2 制約 3, ADR 0081 裁定 7).

Both new C API entry points do their own `me->type() != Gbs_Emu::static_type()`
check (RTTI is disabled in this build) and `gme_gbs_channel_state`
range-checks `index` against `gme_voice_count()` (4) before it reaches
`Gbs_Emu::channel_state()` / `Gb_Apu::get_osc_state()` (which also asserts
the range via `require()`) -- same discipline as the HES/NSF/SPC entry
points (a caller bug must not translate into an out-of-bounds `Gb_Apu::oscs`
read across the C ABI boundary).

Files touched: `gme/gme.h`, `gme/gme.exports`, `gme/Gb_Apu.h`,
`gme/Gb_Apu.cpp`, `gme/Gbs_Emu.h`, `gme/Gbs_Emu.cpp`.

### 2026-09-18 -- Add missing per-file LGPL-2.1 2(b) notices to `Gb_Apu.cpp` / `Gbs_Emu.cpp` (nt-chiptune-player PR #738 review)

The GBS addition above (2026-09-18 entry) added the dated notice comment
(`Modified 2026-09-18 by nt-chiptune-player project -- see
NTCP-MODIFICATIONS.md`) to `gme/Gb_Apu.h` and `gme/Gbs_Emu.h`, but missed the
two `.cpp` files that actually carry the new code (`gme/Gb_Apu.cpp`,
`gme/Gbs_Emu.cpp`). This commit adds the same notice line to both, matching
the existing convention used by the HES/NSF/SPC additions.

Also clarifies a comment in `Gb_Apu::get_osc_state()`: the function
unconditionally zero-fills `*out` before any error check, so `gme.h`'s "*out
is left unmodified" error contract for `gme_gbs_channel_state` holds only
because the C wrapper range-checks `index` and returns before reaching this
function -- a note added to make that dependency explicit for future callers.

No behavior change; comment/notice-only.

Files touched: `gme/Gb_Apu.cpp`, `gme/Gbs_Emu.cpp`.

### 2026-09-22 -- NSF: keep muted voices running into a discarded buffer (Issue #812)

Behavior change in `Nsf_Emu` (not an addition-only patch; audible output is
unchanged). `Classic_Emu::mute_voices_()` mutes a voice by calling
`set_voice( i, 0, 0, 0 )`, i.e. by giving the oscillator a NULL output.
The 2A03 DMC, the VRC6 saw and the FDS oscillator return early when their
output is NULL, *before* they advance their own state (DMC `dac` / `silence`,
the VRC6 saw accumulator `amp`, FDS `env_gain` / `last_amp`). The values
`gme_nsf_channel_state()` derives `enabled` / `channel_vol` from therefore
froze while a voice was muted, so a visualizer or a silence detector reading
them saw a different song than the audible one (nt-chiptune-player Issue #812,
contract C-18 (1)).

`Nsf_Emu` now owns a `Blip_Buffer mute_sink_`. `Nsf_Emu::set_voice()` replaces
a NULL buffer with `&mute_sink_`, so a muted voice runs exactly as an audible
one and its output lands in a buffer nothing reads. `run_clocks()` clears the
sink after every chip's `end_frame()` (the expansion chips run their
oscillators in `end_frame()`). `load_()` sizes the sink after `setup_buffer()`
with the same sample rate and clock rate as the main buffer -- the N163
oscillator derives its wave-step timing from its output buffer's rate
(`resampled_time` / `resampled_duration`), so a sink at another rate would let
a muted N163 voice drift against an audible one -- and 1000 ms, the longest
length `set_buffer_length_ms()` accepts. The allocation error is propagated.

Nothing else changes: with no voice muted the sink is never written and
`clear_modified()` skips the `clear()`, so the audible path is unchanged
(nt-chiptune-player's `Golden.BitExactAgainstManifest`, plus a PCM hash
comparison of 10 s of every track 0-2 of every NSF in the local corpus, are
identical before and after). `Classic_Emu` and the other emulators
(HES / GBS / SPC / KSS) are untouched.

Files touched: `gme/Nsf_Emu.h`, `gme/Nsf_Emu.cpp`.

### 2026-09-22 -- NSF: fix out-of-bounds read of `init_sound()::types` with multiple expansion chips (nt-chiptune-player#850)

`Nsf_Emu::init_sound()` builds a 16-entry `static int const types[]` table
mapping voice index to a stereo-pan "type" hint, then calls
`set_voice_types(types)`. `Classic_Emu::mute_voices_()` (reached from
`gme_mute_voices()`, in turn reached by nt-chiptune-player's
`ntcp_set_channel_mask()`) indexes this table with `voice_types[i]` for `i`
up to `voice_count() - 1`, where `voice_count()` is the sum of every
*currently enabled* chip's oscillator count -- up to 29 when every optional
expansion chip (VRC6 + Namco163 + FME7 + FDS + MMC5 + VRC7) is enabled at
once via `chip_flags`. Real NSF hardware only ever has one expansion chip
installed, so the 16-entry table was never exercised past its own bounds by
any file a real cartridge could produce, but nt-chiptune-player's
`gme_open_data()` does not reject a header with several expansion
`chip_flags` bits set (ADR 0094 relies on this to test the mask ABI's full
32-channel range with a single synthetic NSF), and AddressSanitizer caught
the resulting `global-buffer-overflow` read (nt-chiptune-player#850, ADR 0094
"Issue #850").

`types[]` is extended to 29 entries (the true worst case), continuing the
existing `wave_type | N` pattern for indices 16-28. A `static_assert`
(guarded by `!NSF_EMU_APU_ONLY`, since the chip osc_count constants it sums
aren't declared in that build configuration) pins the table's length to the
sum of every optional chip's `osc_count`, so a future osc_count change that
outgrows the table fails to compile instead of reading out of bounds again.
The table's existing 16 entries (indices 0-15) are unchanged, so any file
using at most one expansion chip -- i.e. every real NSF, and
nt-chiptune-player's `Golden.BitExactAgainstManifest` corpus -- is bit-exact
before and after.

Files touched: `gme/Nsf_Emu.cpp`.

### 2026-09-28 -- Add read-only `gme_ay_channel_state` / `gme_ay_set_observe_interval_ms` C API for AY (Issue #1009)

Adds AY (ZX Spectrum / Amstrad CPC) support to nt-chiptune-player following the
same pattern as the existing HES/NSF/SPC/GBS channel-state additions: `Ay_Emu`
is a `Classic_Emu` subclass with no public per-channel state accessor and no
opt-in observation-granularity control, both needed for nt-chiptune-player's
visualization and its ADR 0062 observation-granularity contract.

`Ay_Apu::get_channel_state(index, out)` (new member, `Ay_Apu.h`/`.cpp`) exposes
voice `index`'s (0-2) raw tone period, mixer enable bits, volume register and
the shared noise period, decoded from the otherwise-`private` `regs[]` array.
`Ay_Emu::channel_state(i, out)` (new member, `Ay_Emu.h`/`.cpp`) dispatches
indices 0-2 there and fills index 3 (the Beeper, which is not one of
`Ay_Apu`'s oscillators) directly from a new `beeper_toggle_count` member that
`ay_cpu_out()` increments whenever the beeper's `last_beeper` state toggles;
it also fills `clock_rate` (from the existing but `protected` `Classic_Emu`
member) for every index, since the Spectrum-vs-CPC clock-rate heuristic
(`Ay_Emu::cpu_out_misc`) runs at emulation time with no public accessor.
Unlike `gme_gbs_channel_state`, this new API does **not** resolve a
fully-computed `keyon` -- the ntcp-side caller recomputes it from the raw
fields, since (unlike GBS) every input the formula needs is already exposed.
`Ay_Emu::set_observe_interval_ms(msec)` re-exports the existing `protected`
`Classic_Emu::set_buffer_length_ms` (0 new lines added to `Classic_Emu`
itself, same as the HES/NSF/SPC/GBS additions).

Also fixes a latent NULL-pointer bug found while writing nt-chiptune-player's
fuzz test for AY: `Ay_Emu::start_track_`'s data-block copy loop called
`get_data()` for a block's data pointer and used the result (`file.end - in`,
then `memcpy(mem.ram + addr, in, len)`) without checking it for NULL, even
though the two other fields read from the same untrusted block-list entry
(`addr`, `len`) already get their own validation just above. `get_data()`
returns NULL when a relative-offset field is zero or points past the file's
end, which a crafted/corrupt `.ay` can trigger for the data-pointer field
while `addr`/`len` remain in range. `file.end - in` with `in == NULL` is
undefined pointer arithmetic, and `memcpy` from NULL with `len > 0` is
undefined behavior. This was not confirmed to be reachable by any real
`.ay` file (nt-chiptune-player has zero real AY files at the time of this
change) or caught by a sanitizer run (the sanitizer CI job was not
dispatched for this change -- see nt-chiptune-player's ADR 0106 裁定 12); the
fix is precautionary, matching the same category of defense-in-depth fix
applied to other formats' fuzz-flagged corruption paths.

Files touched: `gme/Ay_Apu.h`, `gme/Ay_Apu.cpp`, `gme/Ay_Emu.h`, `gme/Ay_Emu.cpp`.

### 2026-09-28 -- Add read-only `gme_sap_channel_state` C API for SAP (Issue #1017)

Adds a minimal, additions-only C API (`gme_sap_channel_state` /
`gme_sap_set_observe_interval_ms` in `gme/gme.h`) for the SAP (Atari 8-bit
`Sap_Apu`, POKEY) emulator, following the same design rationale as the
GBS/SPC additions above (ADR 0023 classification 1: additions only, no
existing behavior changed; ADR 0107 裁定 7).

Unlike GBS/SPC (one fixed role per voice), all 4 POKEY oscillators share one
struct shape: `gme_sap_channel_state_t` exposes `keyon`, the raw `audf` /
`audc` registers, the *shared* `audctl` register duplicated into every
channel's struct (a stereo SAP has two independent POKEY chips -- voices 0-3
and 4-7 -- that can hold different AUDCTL values, so returning it per-channel
avoids a third API/range-check surface for a chip-wide value), and the fully
decoded effective `period` in CPU-clock units (the same value
`Sap_Apu::calc_periods()` computes internally, folding in base-clock
selection, 1.79MHz fast mode, and the two-channel 16-bit join) -- see ADR
0107 裁定 7 for why the decoded period is exposed rather than just the raw
`AUDF`. `keyon` is not a raw register bit: `Sap_Apu::get_osc_state()` (new,
`gme/Sap_Apu.h` / `gme/Sap_Apu.cpp`) recomputes the same "would this voice
currently be audible" condition `Sap_Apu::run_until()`'s silent-side branch
uses (zero volume, DAC mode, or the pure-tone-bypass inaudible-frequency
case) directly from the oscillator's registers, so a muted voice
(`gme_mute_voice()`) still reads its true state (same rationale as the GBS
addition's `Gb_Apu::get_osc_state()`, ADR 0071 mute-row keyboard display).
`Sap_Emu::channel_state()` (new, `gme/Sap_Emu.h`) dispatches to `apu` for
index 0-3 and `apu2` for index 4-7.

`gme_sap_set_observe_interval_ms` mirrors `gme_gbs_set_observe_interval_ms`'s
contract and mechanism exactly: `Sap_Emu` is a `Classic_Emu` subclass, so
`Sap_Emu::set_observe_interval_ms()` (new, `gme/Sap_Emu.h`) is a one-line
re-export of the existing protected `Classic_Emu::set_buffer_length_ms()` --
no code is added to `Classic_Emu` itself (ADR 0060 裁定 2 制約 3, ADR 0107
裁定 7).

Both new C API entry points do their own `me->type() != Sap_Emu::static_type()`
check (RTTI is disabled in this build) and `gme_sap_channel_state`
range-checks `index` against `gme_voice_count()` (4 or 8, depending on the
`STEREO` tag) before it reaches `Sap_Emu::channel_state()` /
`Sap_Apu::get_osc_state()` (which also asserts the range via `require()`) --
same discipline as the GBS/SPC entry points (a caller bug must not translate
into an out-of-bounds `Sap_Apu::oscs` read across the C ABI boundary; in
particular, a mono SAP's index 4-7 is rejected here, not silently read from
`apu2`'s unreset oscillator state).

Files touched: `gme/gme.h`, `gme/gme.exports`, `gme/Sap_Apu.h`,
`gme/Sap_Apu.cpp`, `gme/Sap_Emu.h`, `gme/Sap_Emu.cpp`.

### 2026-11-05 -- Add the standalone APU C API `gme_apu_*` (Issue #1946)

Adds a C API that drives three of the fork's existing sound-chip classes
directly from register writes, without a `Music_Emu` or CPU: the NES 2A03
(`Nes_Apu`, optionally with the FDS `Nes_Fds_Apu`), the Game Boy DMG
(`Gb_Apu`) and the HuC6280 PSG (`Hes_Apu`). nt-chiptune-player's VGM
(register-log) engine uses it to play VGM logs of these chips with the same
cores as its NSF / GBS / HES playback (nt-chiptune-player ADR 0152).

Classification: ADR 0023 classification 1 (additions only, no existing
behavior changed), as widened by ADR 0152 ruling 9 -- "additions that create
and drive an existing class through a new entry point" are included. No
existing function body, public structure or public function behavior is
changed: the new translation unit only calls the classes' existing public
members (constructors, `volume`, `treble_eq`, `osc_output`, `reset`,
`write_register` / `write` / `write_data`, `end_frame`, `dmc_reader`,
`get_osc_state`, and `Blip_Buffer`'s public members and `BLIP_READER_*`
macros). No new `USE_GME_*` option: the sources it uses are already built
for NSF / GBS / HES, and `USE_GME_VGM` stays off.

Files touched: `gme/Ntcp_Apu_Api.cpp` (new), `gme/gme.h` (declarations and
the normative contract comment), `gme/gme.exports` (10 names),
`gme/CMakeLists.txt` (the new file is compiled only when `USE_GME_NSF`,
`USE_GME_GBS` or `USE_GME_HES` is on; a chip type whose option is off makes
`gme_apu_new` fail with "APU type not built").

Entry points (the normative contract is the comment in `gme.h`): create
(`gme_apu_new`), delete, reset, register write, render, per-voice mute, NES
DMC memory image write, and channel-state readout (one function per existing
struct: `gme_apu_nes_channel_state` / `gme_apu_gb_channel_state` /
`gme_apu_huc6280_channel_state`, filling the existing
`gme_nsf_channel_state_t` / `gme_gbs_channel_state_t` /
`gme_hes_channel_state_t` unchanged via the existing `get_osc_state()`).

Design points:

- **Rendering is independent of call length.** Each internal step emulates
  exactly to `Blip_Buffer::count_clocks(n)` (the smallest time that makes `n`
  more samples available), so the time reached after any sequence of steps
  depends only on the total number of samples produced. The stereo mix always
  reads all three buffers (the `Stereo_Buffer::mix_stereo` formula); the
  `Stereo_Buffer` switch to a center-only mix depends on which buffers were
  written in a frame and would make output depend on step lengths.
- **Requests longer than the Blip_Buffer are split inside** (steps of 256
  frames; the buffer is 50 ms = 2448 samples at 48000 Hz, 408 at the 8000 Hz
  minimum), because `Blip_Synth` checks its write position with `assert()`
  only (unchecked under `NDEBUG`).
- **Muted voices are routed to a discard buffer, never NULL** (NULL makes
  `Gb_Apu` stop evaluating the oscillator and `Nes_Apu` "reduce emulation
  accuracy"), the same idea as the 2026-09-22 `Nsf_Emu` `mute_sink_` change
  (Issue #812) but done in the new code only. The discard buffer is never
  `end_frame()`d, so every step writes within the first step-length of the
  buffer, and it is cleared after every step (`clear_modified()` / `clear()`)
  so unread samples do not pile up.
- **Reset rebuilds the chip objects in place** (placement new on the existing
  members; no allocation) and clears the buffers (and the NES DMC memory
  image) first, so the following output is bit-exact with a freshly created
  instance.
- **Clock and rate limits**: sample rate 8000-96000 Hz; chip time units per
  second between 4x the sample rate (keeps `Blip_Buffer`'s 16-bit ratio
  precise) and 20,000,000 (keeps one step's clock count far inside
  `blip_time_t`). The HuC6280 time unit is twice the PSG input clock
  (`Hes_Apu` counts the waveform period as `period * 2`; `Hes_Emu` uses
  7159091 Hz), so the input clock is doubled inside `gme_apu_new`.

Values copied from the matching emulators (sources at the time of this
change):

- **Initial state after reset** (nt-chiptune-player ADR 0152 U-8, same as the
  emulator's `start_track_`): NES = `Nes_Apu::reset( false, 0 )` (NTSC,
  initial DMC DAC 0) then `$4015 = $0F` and `$4017 = $00` (`Nsf_Emu.cpp`
  `start_track_`, with no PAL-only / DMC-init header flags), then
  `Nes_Fds_Apu::reset()` when the FDS is present; Game Boy = `Gb_Apu::reset()`
  then the 48 register bytes of `Gbs_Emu.cpp`'s `sound_data` written to
  `$FF10-$FF3F` (`Gbs_Emu::start_track_`; NR50 = `$77`, NR51 = `$F3`,
  NR52 = `$F1`, wave RAM `AC DD DA 48 ...`); HuC6280 = `Hes_Apu::reset()` only
  (`Hes_Emu::start_track_`).
- **Volume / equalization defaults**: NES = gain 1.4 (`Nsf_Emu` constructor
  `set_gain( 1.4 )`), x0.75 when the FDS is present (`Nsf_Emu::init_sound`'s
  `adjusted_gain` with one expansion chip), applied to `Nes_Apu` and
  `Nes_Fds_Apu`; treble -1.0 dB and bass 80 Hz (`Nsf_Emu::nes_eq`). Game Boy =
  gain 1.2 (`Gbs_Emu` constructor `set_gain( 1.2 )`), treble -1.0 dB and bass
  120 Hz (`make_equalizer( -1.0, 120 )`). HuC6280 = gain 1.11 (`Hes_Emu`
  constructor `set_gain( 1.11 )`), treble -1.0 dB and bass 60 Hz (the
  `Music_Emu` default equalizer). The treble value is passed as
  `blip_eq_t( treble )`, exactly as `Classic_Emu::set_equalizer_` does.

Known limits: the NES frame counter runs at NTSC timing only (no PAL
selection). `$4023` and `$4093-$409E` are ignored because the fork's FDS does
not handle them. An instance is not thread-safe; distinct instances are
independent.

### 2026-11-06 -- Append pulse duty (NSF, GBS) and SPC source number to the channel-state structs (Issue #1933)

Appends fields to three existing read-only channel-state structs, for
nt-chiptune-player's keyboard-row display (ADR 0153): the pulse duty of the
NSF and GBS square voices and the BRR source number (SRCN) of the SPC voices.

- `gme_nsf_channel_state_t`: `duty_valid`, `duty` (appended after `gain_r`).
  Filled by `Nes_Apu::get_osc_state` for Square 1-2 (`$4000` / `$4004`
  bits 7-6, 0-3; the MMC5 squares share this code) and by
  `Nes_Vrc6_Apu::get_osc_state` for Pulse 1-2 (`$9000` / `$A000` bits 6-4,
  0-7; `duty_valid` is 0 while the "mode" bit 7 forces a constant output).
  Every other voice leaves both at 0, so a zero-initialized struct reads as
  "no duty". The VGM engine's `gme_apu_nes_channel_state` fills the same
  struct through the same function.
- `gme_gbs_channel_state_t`: `duty` (appended after `period`). Filled by
  `Gb_Apu::get_osc_state` for Square 1-2 (NR11 / NR21 bits 7-6, 0-3), 0 for
  Wave and Noise.
- `gme_spc_channel_state_t`: `srcn` (appended after `envx`). The per-voice
  SRCN register (`Spc_Dsp::v_srcn`) read through `Snes_Spc::read_dsp_reg`.

Classification: ADR 0023 classification 1 (additions only, observation only).
The existing fields keep their offsets and meaning (append-only, as the
structs' comments require); no function body that produces sound is changed,
so the output PCM is unchanged. Each value is read from the register bits the
corresponding oscillator's `run()` reads (`Nes_Square::run`,
`Nes_Vrc6_Apu::run_square`, `Gb_Square::run`; the S-DSP reads SRCN at key-on
and at the loop point).

Files touched: `gme/gme.h`, `gme/Nes_Apu.cpp`, `gme/Nes_Vrc6_Apu.cpp`,
`gme/Gb_Apu.cpp`, `gme/Spc_Emu.cpp`.

### 2026-11-11 -- SAP: play NTSC-tagged files at the NTSC clock and frame length (Issue #2051)

The SAP format specification defines an `NTSC` header tag (no argument) that
selects the NTSC machine instead of the default PAL one: master clock
1789772.5 Hz instead of 1773447 Hz, and a 262-scanline frame instead of 312
(114 CPU cycles per scanline in both). Upstream `Sap_Emu` ignores the tag, so
NTSC files played at the PAL clock (about 0.9 % low in pitch and tempo; about
17 % slow in tempo if the file also has no `FASTPLAY`). This change implements
the tag.

- `gme/Sap_Emu.cpp` `parse_info`: reads the `NTSC` tag into a new
  `Sap_Emu::info_t::ntsc` (`gme/Sap_Emu.h`).
- `gme/Sap_Emu.cpp` `load_mem_`: `info.fastplay` starts at 0 ("not given"; a
  `FASTPLAY` line still has to be > 0) and is resolved after the whole header
  is read: an explicit `FASTPLAY` wins, otherwise 262 for NTSC and 312 for PAL.
  `setup_buffer` gets 1789772 (the specification's 1789772.5 truncated to an
  integer; the 0.5 Hz difference is about 0.28 ppm) for NTSC and 1773447 for
  PAL.
- `gme/gme.h`, `gme/Sap_Emu.h`: `gme_sap_channel_state_t` gets
  `clock_rate` appended at the end (the clock the emulator actually uses, the
  same for every index), filled in `Sap_Emu::channel_state()`, so the player's
  keyboard display derives the pure-tone pitch from the real clock.
  `Classic_Emu::clock_rate()` is protected, so the caller cannot read it
  otherwise.

Classification (ADR 0023): the `parse_info` / `load_mem_` change alters the
sound of NTSC-tagged files, so it is not classification 1; it is handled like
the NSF mute-sink patch (Issue #812) -- no new classification, and the
conditions for behavior-changing patches apply: (i) files without the `NTSC`
tag render the same PCM before and after, checked over the local real-data
SAP corpus (5266 files, 6464 file/track pairs, 15 s each): 6455 pairs are
identical; the other 9 pairs (7 files) are files whose output already differs
from run to run in the unmodified pin `e2c5f56` (cause not yet known, tracked
in nt-chiptune-player#2063), so their before/after comparison is inconclusive
and they are excluded as an exception approved by the project owner
(2026-11-11). (ii) the submodule-bump tripwire table in
`core/src/hes/hes_engine.h` lists it, (iii) this entry plus the dated
LGPL-2.1 section 2(b) notices in the modified files. The `clock_rate` field is
classification 1 (addition only; existing fields keep offset and meaning).

Files touched: `gme/gme.h`, `gme/Sap_Emu.h`, `gme/Sap_Emu.cpp`.

### 2026-11-12 -- Zero-fill the output of a `play_()` call that failed (nt-chiptune-player#2063)

`Music_Emu::emu_play` called `end_track_if_error( play_( count, out ) )`. When
`play_()` returns an error (for example `Sap_Emu::run_clocks` returning
"Emulation error (illegal instruction)", or `Spc_Emu::play_` returning the
`cpu_error` of its 48 kHz path), the samples from the point of failure on are
never written, and `Music_Emu::play` does not report the error to the caller.
The caller's buffer contents (uninitialized stack/heap, or the previous
block's PCM) were therefore returned as if they were samples. Nothing in
libgme reads uninitialized memory; the cause is the missing write
(ASan/UBSan/MSan found no report inside libgme).

- `gme/Music_Emu.cpp` `emu_play`: when `play_()` returns an error, fill `out`
  with `count` zero samples, then call `end_track_if_error` as before. This is
  the same zero fill the function already does once the track has ended. One
  change covering every format that goes through `Music_Emu::play`.

Rejected alternative: zeroing only the unwritten tail in
`Classic_Emu::play_` just before its `RETURN_ERR`. It would keep the samples
written before the failure, but every `play_` (e.g. `Spc_Emu::play_`) would
need its own treatment and one would be missed.

Classification (ADR 0023): the function body is rewritten and the output of a
failed block changes, so it is not classification 1; it is not memory safety
(2), not a defect in upstream's documented contract (3), not an NSF spec
feature (4). Handled like the NSF mute-sink patch (Issue #812) -- no new
classification, and the conditions for behavior-changing patches apply:
(i) outputs of blocks that did not fail are unchanged (checked over the local
real-data corpus by the nt-chiptune-player side, see the PR for #2063),
(ii) the submodule-bump tripwire table in `core/src/hes/hes_engine.h` lists
it, (iii) this entry plus the dated LGPL-2.1 section 2(b) notice at the top of
the modified file. The files that cannot enter this path stay unchanged:
HES/NSF/GBS/AY `run_clocks` never return an error.

Files touched: `gme/Music_Emu.cpp`.

### 2026-11-13 -- SAP: stop INIT/PLAYER on the return PC, not on the byte at the return address (nt-chiptune-player#2064)

`Sap_Emu::cpu_jsr` calls INIT and PLAYER with `idle_addr - 1` (`idle_addr` =
`$FEFF`, `Sap_Cpu.h`) pushed as the return address, so an RTS leaves PC at
`$FEFF`. Upstream detects the return only by the byte at `$FEFF` being 0
(BRK): `Sap_Cpu::run`'s `handle_brk` stops on a BRK at `idle_addr` or above,
and `Sap_Emu::run_clocks` reads `r.pc == idle_addr` as "returned".
`start_track_` zero-fills RAM before loading the blocks, so normally
`$FEFF` is 0. When a data block of the file covers `$FEFF`, or INIT writes to
`$FEFF` while it runs, the byte is no longer 0 and the return is executed as an
ordinary instruction: an unimplemented opcode ends in
"Emulation error (illegal instruction)", a jump to `$FF00` or above ends in
the same error, and anything else runs on silently. A SAP file that uses
`$FEFF` is valid, so this is a logic bug of upstream's existing code, not a
format restriction.

- `gme/Sap_Cpu.cpp` `Sap_Cpu::run`: right after the opcode fetch
  (`pc++`), `if ( pc == idle_addr + 1 ) goto idle_done;`. `idle_done` does
  `pc--`, so PC after the stop is `$FEFF` as before. The memory is not
  looked at, so both the "block covers `$FEFF`" and the "INIT writes
  `$FEFF`" cases work. This is the same test `Hes_Cpu.cpp` and `Gb_Cpu.cpp`
  already use for their `idle_addr`.
- Unchanged: the return address, the value `cpu_jsr` pushes, the clocks spent
  before the stop (0, the same as the BRK at `$FEFF` costs: `clock_table[0]`
  is 0), and everything in `Sap_Emu` (`run_clocks`, `run_routine`).
  A song whose `$FEFF` is 0 stops at the same point in the same state as before.
- Known limit: code that **executes** an instruction starting at `$FEFF` for a
  reason other than a return is now treated as a return and stops (hardware
  would run it). Such a song was already broken whenever `$FEFF` is not 0.

Rejected alternatives: choosing the return address dynamically so it does not
collide with the loaded blocks (does not fix INIT writing to it); moving the
return address into the I/O area as well (changes the value pushed for every
song and drops the detection of BRK at `$FF00` and above as a failure);
writing 0 to `$FEFF` before each call (destroys the song's data and does not
fix INIT writing to it).

Classification (ADR 0023): upstream's existing logic mishandles a valid file,
so this is classification 3 (a logic bug of upstream's code), not a new
classification. The conditions for behavior-changing patches apply: (i) the
output of songs whose `$FEFF` is 0 at the return is unchanged (checked against
real data by the nt-chiptune-player side, see the PR for #2064), (ii) the
submodule-bump tripwire table in `core/src/hes/hes_engine.h` lists it (L-37),
(iii) this entry plus the dated LGPL-2.1 section 2(b) notice at the top of the
modified file.

Also in this commit: every reference to the LGPL-2.1 modification-notice clause in
this file now says section 2(b), which is the clause that requires the notice.

Files touched: `gme/Sap_Cpu.cpp`, `NTCP-MODIFICATIONS.md`.

### 2026-11-13 -- SAP: add the stable NMOS 6502 unofficial opcodes to `Sap_Cpu::run` (nt-chiptune-player#2072)

`Sap_Cpu::run` implemented all 151 official MCS6500 opcodes but only 28 of the 105
unofficial ones (`$EB`, and the 1-, 2- and 3-byte NOPs). The other 77 fell into
the `default` of the opcode `switch`, which sets `illegal_encountered`, so
`Sap_Emu::run_clocks` returned "Emulation error (illegal instruction)". A SAP
file whose player uses an unofficial opcode that the Atari 8-bit 6502C
("SALLY") executes normally (e.g. `LAX abs`, `$AF`) therefore stopped with an
error on its first frame. Upstream implements only part of the opcode set and
treats the rest as unimplemented; this is a missing feature, not a logic bug.

- `gme/Sap_Cpu.cpp` `Sap_Cpu::run`: new `case`s for the 58 stable unofficial
  opcodes that were unimplemented, in the "Unofficial" section of the `switch`:
  SLO `$03 $07 $0F $13 $17 $1B $1F`, RLA `$23 $27 $2F $33 $37 $3B $3F`,
  SRE `$43 $47 $4F $53 $57 $5B $5F`, RRA `$63 $67 $6F $73 $77 $7B $7F`,
  DCP `$C3 $C7 $CF $D3 $D7 $DB $DF`, ISC `$E3 $E7 $EF $F3 $F7 $FB $FF`
  (7 each), SAX `$83 $87 $8F $97`, LAX `$A3 $A7 $AF $B3 $B7 $BF`, ANC `$0B $2B`,
  ALR `$4B`, ARR `$6B`, SBX `$CB`, LAS `$BB`. The effective address is computed
  per addressing mode (as a `uint16_t`, so it wraps at 64 KiB like the official
  opcodes), then one shared body runs. The read-modify-write opcodes do their
  shift/rotate/inc/dec and then jump to the existing ORA/AND/EOR/ADC/CMP/SBC code.
- Behaviour follows two documents only: "NMOS 6510 Unintended Opcodes -- no more
  secrets" v0.98 (groepaz/solution, 2023-12-24), "Stable Opcodes", and
  "Documentation for the NMOS 65xx/85xx Instruction Set" (John West and Marko
  Makela, 64doc rev 1.8, 1994). No other emulator's code or output was used.
- Approximations equal to the existing official opcodes: decimal mode is ignored
  (RRA, ISC, ARR, like ADC/SBC here); a read-modify-write opcode writes memory
  once (the real chip writes the old value first), like `INC abs` here.
- Cycles: `clock_table` is used as it is (its base cycles for these 58 opcodes
  match the documents). The page-crossing `+1` is applied only to LAX `(zp),Y`
  (`$B3`), LAX `abs,Y` (`$BF`) and LAS `abs,Y` (`$BB`); the indexed
  read-modify-write opcodes take a fixed cycle count.
- Still unimplemented, so still the same error: the 7 unstable opcodes
  (`$8B $AB $93 $9B $9C $9E $9F`: ANE, LAX #imm, SHA, SHX, SHY, TAS -- their
  result depends on chip/temperature or on RDY and page crossing) and the 12 JAM
  opcodes (`$02 $12 $22 $32 $42 $52 $62 $72 $92 $B2 $D2 $F2`, which halt a
  real CPU).
- Unchanged: the 151 official opcodes and the 28 already implemented unofficial
  ones take exactly the code path they took before; `Sap_Emu` and `Sap_Apu` are
  not touched. Only a song that executes one of the 58 added opcodes behaves
  differently, and such a song used to end in the error above.

Classification (ADR 0023): not an addition-only change (the output of input
that used to fail changes) and not a memory-safety fix. It is a missing
feature of the same kind as the `NTSC` support of the 2026-11-11 entry, so it
takes no new classification and the conditions for behavior-changing patches
apply: (i) the output of every song that executes none of the added opcodes is
unchanged (checked against real data by the nt-chiptune-player side, see the PR
for #2072), (ii) the submodule-bump tripwire table in `core/src/hes/hes_engine.h`
lists it (L-38), (iii) this entry plus the dated LGPL-2.1 section 2(b) notice at
the top of the modified file.

Files touched: `gme/Sap_Cpu.cpp`, `NTCP-MODIFICATIONS.md`.

### 2026-12-04 -- HES: play one voice by hand (the "live note" of the play mode) (nt-chiptune-player#2391)

Behavior-changing patch in `Hes_Apu` / `Hes_Emu` with one new C API function,
`gme_hes_set_live_note( Music_Emu*, int index, int period )`. It lets the host
replace the pitch of one PSG voice by hand: the song voice `index` stops being
heard, and an extra oscillator plays `period` (the 12-bit PSG period, 0 =
silent) in its place. **Not calling it, or calling it with `index` = -1 from the
start, leaves the output bit-identical to upstream** (checked: `Golden`, the
nt-chiptune-player output-version digests for HES and for VGM, which shares
`Hes_Apu` through `gme_apu_*`, and the real-data golden table all unchanged).

What changed (all in the files listed below; `Hes_Osc::run_until`, the wave
phase / noise LFSR logic and every public structure are untouched):

- `Hes_Apu` gains one extra oscillator `live_osc` (wave mode only). Each time it
  runs it reads the *song voice's* wave memory, pan and volume and plays the
  period the host gave. It writes to the voice's real (unmuted) output buffers
  and ignores the mute mask.
- The song voice is **not** disconnected. While it is selected, its output goes
  to a discard buffer (`Hes_Emu::mute_sink_`, the same device as
  `Nsf_Emu::mute_sink_`, Issue #812) instead of the real buffers, so it keeps
  running exactly as if it were audible: its wave position still advances, so a
  song that writes the wave memory while the voice sounds (`$806` writes land
  at the oscillator's current position) writes the same slots it would have
  written anyway. A voice that is muted stays frozen as in upstream (no output,
  no sink).
- When the live note moves away the song voice stays on the discard buffer
  until its next note-on (`enabled` and a non-zero gain, false -> true), then
  returns to its real output at the center-waves baseline.
- The first part of `Hes_Apu::balance_changed` (the gain table and arithmetic)
  moved into a file-scope `osc_gains` and the output routing into
  `route_outputs`; the numbers and the choice of buffers are unchanged.
  `balance_changed` also records per voice `note_on` / `note_max` (largest
  volume of the last note) / `bal_snap` (the global balance at the last gain
  computation); this is bookkeeping only and never reaches the output.
- `Hes_Apu::write_data` is now a thin wrapper around the old body
  (`write_data_`); the wrapper only does extra work while a live note is
  selected. `end_frame` also advances `live_osc` while selected.
- Volume of the live oscillator: the song voice's own channel volume while the
  voice sounds, the largest volume of its last note while it rests; the pan and
  the global balance are the song voice's, computed with the global balance of
  the song voice's last gain computation. (Upstream recomputes only voice 0 when
  `$801` is written -- an upstream quirk this patch deliberately does not fix,
  because it changes the output of existing songs; the live oscillator follows
  the voice it replaces.)
- A DDA or noise voice is not replaced: the live oscillator is silent while the
  song voice has DDA mode (`$804` bit 6) or noise (`$807` bit 7) on.
- When the live oscillator's outputs change (center <-> left/right, e.g. a
  panned voice whose volume goes to 0 on release or when the song voice turns to
  DDA), `live_refresh` first brings what it left in the old buffers back to
  zero there and restarts the new buffers from level 0, the way `live_set` does
  for the song voice. Without it the ramp to zero goes to the center buffer only
  and a step of the other side's amplitude is left on the side that was not
  sounding (found in review, Round 1 of nt-chiptune-player PR 2397).
- `Hes_Emu`: `mute_sink_` (allocated in `load_` with the main buffer's sample
  and clock rate, 1000 ms; cleared after every frame), `set_live_note`,
  `set_voice` keeps the live oscillator on the unmuted buffers when the mute
  mask changes, `Hes_Apu::reset()` (via `start_track`) drops the live note.
  `Classic_Emu` gains a `protected` `voice_buffers( index, ... )` that returns
  the buffers `mute_voices_` hands to an audible voice.
- The call takes effect from the next block the emulator synthesizes (blocks
  already queued in the output buffer play first).
- Pitch is given as a period, not a MIDI note: nt-chiptune-player converts
  (`hes_detail::period_from_midi`), so there is one conversion, the one the
  visualization uses.

Classification (ADR 0023): not an addition-only change (existing function
bodies are modified), not a memory-safety fix, not an upstream logic bug and not
an NSF-specification fix. It changes behavior only for callers of the new
entry point, like the NSF mute-sink patch (Issue #812), so it takes **no new
classification** and the three conditions for behavior-changing patches apply:
(i) the output of every call path that does not use the entry point is
unchanged (see above), (ii) the submodule-bump tripwire table in
`core/src/hes/hes_engine.h` lists it (L-40), (iii) this entry plus the dated
LGPL-2.1 section 2(b) notice at the top of each modified file.

Files touched: `gme/Hes_Apu.h`, `gme/Hes_Apu.cpp`, `gme/Hes_Emu.h`,
`gme/Hes_Emu.cpp`, `gme/Classic_Emu.h`, `gme/Classic_Emu.cpp`, `gme/gme.h`,
`gme/gme.exports`, `NTCP-MODIFICATIONS.md`.

### 2026-12-07 -- NSF: play one voice of the 2A03 / MMC5 by hand (the "live note" of the play mode) (nt-chiptune-player#2446)

Behavior-changing patch in `Nes_Apu` / `Nsf_Emu` with one new C API function,
`gme_nsf_set_live_note( Music_Emu*, int index, int period )`, the NSF
counterpart of `gme_hes_set_live_note` (entry above). The song voice `index`
stops being heard and an extra oscillator plays `period` (the voice's own
period register value, 0 = silent) in its place. This entry covers the voices
that have a live oscillator so far: the 2A03 square 1, square 2 and triangle,
and the MMC5 squares 1 and 2 (`Nes_Mmc5_Apu` is an `Nes_Apu`). For every other
voice the call selects nothing (nothing is replaced); the expansion chips are
added chip by chip later. **Not calling it, or calling it with `index` = -1
from the start, leaves the output bit-identical to upstream** (checked: the
nt-chiptune-player output-version digests for NSF and for VGM, which shares
`Nes_Apu` through `gme_apu_*`, the `Golden` table, and the output of the
real-data NSF files and NES-APU VGM files before and after this patch, all
unchanged). `gme_apu_*` never hands `Nes_Apu` a discard buffer, so the entry
point cannot select anything there.

What changed (`Nes_Square::run`, `Nes_Triangle::run`, the envelope / sweep /
length / linear counters and every public structure are untouched):

- `Nes_Apu` gains two extra oscillators, `live_sq` (a `Nes_Square` sharing
  `square_synth`) and `live_tri` (a `Nes_Triangle`), and plays one of them at a
  time in place of the selected voice. The live oscillator writes to the
  voice's real (unmuted) output buffer and ignores the mute mask.
- The song voice is **not** disconnected. While it is selected, its output goes
  to a discard buffer (`Nsf_Emu::mute_sink_`, Issue #812) instead of the real
  buffer, so its envelope, sweep and counters keep running exactly as if it
  were audible. At the moment it is selected, the level it left in the real
  buffer is brought back to zero there (`last_amp` minus the triangle's linear
  baseline), so no DC step remains.
- `Nes_Apu::osc_output` now records the buffer the host gave (`outs`) and routes
  through `route_output`, which picks the discard buffer for a selected voice;
  for a voice not selected the routing is the same as upstream.
- When the live note moves away (or `index` = -1) the live oscillator's level is
  brought back to zero in its buffer and the song voice stays on the discard
  buffer until its next note: a keyon false -> true (the same expression as
  `gme_nsf_channel_state`) or, for these chips, a write of the voice's 4th
  register (`$4003` / `$4007` / `$400B`, `$5003` / `$5007`). It then returns to
  its real output from level 0 (the triangle from its linear baseline).
- Volume of a live square (decision V2 of nt-chiptune-player ADR 0161): the
  song voice's own control register while the voice sounds; while it rests, the
  largest constant volume of its last note with the duty of that note, or, if
  the last note used the envelope, the envelope of that note restarted from 15
  on every press and every note change. A voice the song has not played yet
  stays silent. The sweep is never applied to the live note (its own copy of
  `$4001` is "negate, disabled"). The live triangle always sounds while it has a
  non-zero period (length and linear counters held at 1, `$4015` ignored); on
  release its output step returns to 0.
- The live oscillators' `reg_written` flags are cleared in the constructor and
  every time `live_set` takes a square voice. Upstream never clears them (the
  song oscillators get them from the register writes in `reset()`), and
  `live_sq.clock_envelope()` reads `reg_written [3]` on every frame step while a
  square voice is selected, also before anything is played (period 0). Without
  this it read an uninitialized `bool` (found by the UndefinedBehaviorSanitizer
  in review, Round 2 of nt-chiptune-player PR 2460).
- Bookkeeping (`notes`: keyon, any note so far, largest volume and control
  register of the last note per voice) is updated after every register write
  and frame-sequencer step; it never reaches the output on its own.
- `Nes_Apu::reset()` (via `start_track`) drops the live note and the routing.
  `treble_eq`, `volume` and `enable_nonlinear` are applied to the live
  oscillators as well.
- `Nsf_Emu`: `set_live_note` (range checks: `index` from -1 to the voice
  count - 1, `period` from 0 to the largest value of the row's chip, 0x7FF for
  the 2A03 and the MMC5; an out-of-range call returns an error and changes
  nothing), `live_target` (same dispatch order as `set_voice`),
  `set_voice` keeps the live oscillator on the unmuted buffer when the mute
  mask changes, `load_` hands `mute_sink_` to `apu` and `mmc5`.
- The call takes effect from the next block the emulator synthesizes (blocks
  already queued in the output buffer play first).
- Pitch is given as a period, not a MIDI note: nt-chiptune-player converts
  (`nsf_detail::live_period_from_midi`), so there is one conversion, the one the
  visualization uses.

Classification (ADR 0023): the same as the HES entry above -- not an
addition-only change, not a memory-safety fix, not an upstream logic bug and
not an NSF-specification fix; it changes behavior only for callers of the new
entry point, so it takes **no new classification** and the three conditions
for behavior-changing patches apply: (i) the output of every call path that
does not use the entry point is unchanged (see above), (ii) the
submodule-bump tripwire table in `core/src/hes/hes_engine.h` lists it (L-41),
(iii) this entry plus the dated LGPL-2.1 section 2(b) notice at the top of each
modified file.

Files touched: `gme/Nes_Apu.h`, `gme/Nes_Apu.cpp`, `gme/Nsf_Emu.h`,
`gme/Nsf_Emu.cpp`, `gme/gme.h`, `gme/gme.exports`, `NTCP-MODIFICATIONS.md`.

### 2026-12-08 -- NSF: play one voice of the VRC6 by hand (the "live note" of the play mode) (nt-chiptune-player#2453)

Extends the entry above (`gme_nsf_set_live_note`, nt-chiptune-player#2446)
to the three VRC6 voices: square 1, square 2 and the saw (in the voice order of
`set_voice` / `gme_nsf_channel_state`: the saw first). No new C API function,
no change to `gme.exports` or to any public structure; `period` for a VRC6
voice is in the unit `gme_nsf_channel_state_t.period` already has there, the
register value + 1 (1 to 0x1000, the range the entry point already checked).
**Not calling the entry point, or calling it with `index` = -1 from the start,
leaves the output bit-identical to upstream** (checked the same way as the
entry above: the nt-chiptune-player output-version digests for NSF and VGM,
the `Golden` table, and the real-data NSF files -- including the VRC6 ones --
and NES-APU VGM files before and after this patch, all unchanged). The VGM
path (`gme_apu_*`) does not use `Nes_Vrc6_Apu`.

What changed (`run_square` and the saw's synthesis are untouched; the saw's
run function only takes its oscillator as a parameter):

- `Nes_Vrc6_Apu` gains one extra oscillator, `live_osc` (a `Vrc6_Osc` run by
  `run_square` or `run_saw` on the same synths), which plays in place of the
  selected voice and writes to the voice's real (unmuted) output buffer,
  ignoring the mute mask. `run_saw( blip_time_t )` became
  `run_saw( Vrc6_Osc&, blip_time_t )` (called with `oscs [2]` as before) so
  the same code runs the live saw.
- As for the 2A03, the song voice is **not** disconnected: while selected, its
  output goes to the discard buffer (`Nsf_Emu::mute_sink_`) instead of the real
  buffer, so its phase and the saw's accumulator keep running exactly as if it
  were audible; at the moment it is selected, the level it left in the real
  buffer (`last_amp`) is brought back to zero there.
- `Nes_Vrc6_Apu::osc_output` records the buffer the host gave (`outs`) and
  routes through `route_output`; for a voice not selected the routing is the
  same as upstream.
- When the live note moves away (or `index` = -1) the live oscillator's level
  is brought back to zero in its buffer and the song voice stays on the discard
  buffer until its next note: a keyon false -> true (`osc_sounding`, now also
  used by `get_osc_state` for its `enabled`, same expression as before). It
  then returns to its real output from level 0. (The VRC6 has no counterpart
  of the 2A03's 4th-register note-on.)
- Volume (decision V2 of nt-chiptune-player ADR 0161): a live square plays the
  song voice's own `$x000` (duty, volume) while the voice sounds, and while it
  rests the duty of its last note with that note's largest volume; it is
  silent while the song voice's current `$x000` has the mode bit (constant
  output). The live saw plays the song voice's accumulator rate (`$B000` bits
  0-5) while it sounds, and the largest rate of its last note while it rests.
  A voice the song has not played yet stays silent. With no period the live
  saw's accumulator is set to 0 (a disabled VRC6 saw holds its accumulator as
  its output).
- The live oscillator's every field is set in the constructor, in `reset()`
  and whenever `live_set` takes a voice (`live_clear_osc`), so nothing of it
  is read uninitialized (cf. the `reg_written` fix of the entry above).
- Bookkeeping (`notes`: keyon, largest volume / rate and `$x000` of the last
  note per voice) is updated after every register write and at the end of
  every frame (the saw's keyon depends on its accumulator, which moves while
  it runs); it never reaches the output on its own.
- `Nes_Vrc6_Apu::reset()` (via `start_track`) drops the live note and the
  routing.
- `Nsf_Emu`: `vrc6_osc_of` (the VRC6 oscillator of a voice, same "saw first"
  remap as `set_voice`), `set_live_note` hands a VRC6 voice to `vrc6->live_set`
  (and lets go of it when another voice or -1 is selected), `set_voice` keeps
  the VRC6 live oscillator on the unmuted buffer when the mute mask changes,
  `load_` hands `mute_sink_` to `vrc6`.

Classification (ADR 0023): the same as the entries above -- no new
classification; the three conditions for behavior-changing patches apply:
(i) the output of every call path that does not use the entry point is
unchanged (see above), (ii) the submodule-bump tripwire table in
`core/src/hes/hes_engine.h` lists it (L-42), (iii) this entry plus the dated
LGPL-2.1 section 2(b) notice at the top of each modified file.

Files touched: `gme/Nes_Vrc6_Apu.h`, `gme/Nes_Vrc6_Apu.cpp`, `gme/Nsf_Emu.h`,
`gme/Nsf_Emu.cpp`, `gme/gme.h`, `NTCP-MODIFICATIONS.md`.

### 2026-12-08 -- NSF: play one tone of the S5B by hand (the "live note" of the play mode) (nt-chiptune-player#2454)

Extends the entry above (`gme_nsf_set_live_note`, nt-chiptune-player#2446 and
#2453) to the three S5B (Sunsoft 5B / FME-7) tones A, B and C (in the voice
order of `set_voice` / `gme_nsf_channel_state`: after the 2A03's, the VRC6's
and the N163's). No new C API function, no change to `gme.exports` or to any
public structure; `period` for an S5B voice is in the unit
`gme_nsf_channel_state_t.period` already has there, the 12-bit tone period
(1 to 0xFFF, the range the entry point already checked; 1789773 / (32 * period)
Hz, no +1; as for the song, a period below 4 is silent).
**Not calling the entry point, or calling it with `index` = -1 from the start,
leaves the output bit-identical to upstream** (checked the same way as the
entries above: the nt-chiptune-player output-version digests for NSF and VGM,
the `Golden` table, and the real-data NSF files -- including the S5B ones --
and NES-APU VGM files before and after this patch, all unchanged). The VGM
path (`gme_apu_*`) does not use `Nes_Fme7_Apu`.

What changed (the tone synthesis itself is untouched):

- The body of `Nes_Fme7_Apu::run_until`'s loop, from the period on, moved
  unchanged into `run_tone( Blip_Buffer*, int volume, unsigned period,
  int& last_amp, uint8_t& phase, uint16_t& delay, blip_time_t )`, called for
  each song tone with its own `oscs [i].last_amp`, `phases [i]` and
  `delays [i]` (same arithmetic, same order of `synth` calls), so that the
  live tone runs the same code.
- `Nes_Fme7_Apu` gains a 4th tone for the live note (`live_period`,
  `live_phase`, `live_delay`, `live_last_amp`, run by `run_tone` after the
  three song tones on the same synth), which plays in place of the selected
  tone and writes to the voice's real (unmuted) output buffer, ignoring the
  mute mask.
- As for the 2A03 and the VRC6, the song tone is **not** disconnected: while
  selected, its output goes to the discard buffer (`Nsf_Emu::mute_sink_`)
  instead of the real buffer, so its phase and delay keep running exactly as
  if it were audible; at the moment it is selected, the level it left in the
  real buffer (`last_amp`) is brought back to zero there.
- `Nes_Fme7_Apu::osc_output` records the buffer the host gave (`outs`) and
  routes through `route_output`; for a tone not selected the routing is the
  same as upstream.
- When the live note moves away (or `index` = -1) the live tone's level is
  brought back to zero in its buffer and the song tone stays on the discard
  buffer until its next note: a keyon false -> true (`osc_sounding`, now also
  used by `get_osc_state` for its `enabled`, same expression as before: tone
  or noise on in the mixer, and a non-zero `amp_table` volume). It then
  returns to its real output from level 0.
- Volume (decision V2 of nt-chiptune-player ADR 0161): the live tone plays the
  song tone's own volume (R8-R10 bits 0-3) while the song tone sounds, and the
  largest volume of its last note while it rests. A tone the song has not
  played yet stays silent. It is silent while the song tone is noise only
  (tone off, noise on in the mixer R7) or in envelope mode (R8-R10 bit 4):
  this emulator plays neither noise nor the envelope. The S5B has no duty.
- The live tone's every field is set in the constructor, in `reset()` and
  whenever `live_set` takes a tone (`live_clear`), so nothing of it is read
  uninitialized (cf. the `reg_written` fix of the 2A03 entry).
- Bookkeeping (`notes`: keyon and largest volume of the last note per tone)
  is updated after every register write (the S5B keyon depends on the
  registers only); it never reaches the output on its own.
- `Nes_Fme7_Apu::reset()` (via `start_track`) drops the live note and the
  routing.
- `Nsf_Emu`: `fme7_osc_of` (the S5B tone of a voice, same order as
  `set_voice`), `set_live_note` hands an S5B voice to `fme7->live_set` (and
  lets go of it when another voice or -1 is selected), `set_voice` keeps the
  S5B live tone on the unmuted buffer when the mute mask changes, `load_`
  hands `mute_sink_` to `fme7`.

Classification (ADR 0023): the same as the entries above -- no new
classification; the three conditions for behavior-changing patches apply:
(i) the output of every call path that does not use the entry point is
unchanged (see above), (ii) the submodule-bump tripwire table in
`core/src/hes/hes_engine.h` lists it (L-43), (iii) this entry plus the dated
LGPL-2.1 section 2(b) notice at the top of each modified file (`Nsf_Emu.h`,
`Nsf_Emu.cpp` and `gme.h` already carry the 2026-12-08 notice of the entry
above).

Files touched: `gme/Nes_Fme7_Apu.h`, `gme/Nes_Fme7_Apu.cpp`, `gme/Nsf_Emu.h`,
`gme/Nsf_Emu.cpp`, `gme/gme.h`, `NTCP-MODIFICATIONS.md`.

### 2026-12-08 -- NSF: play one channel of the VRC7 by hand (the "live note" of the play mode) (nt-chiptune-player#2455)

Extends the entries above (`gme_nsf_set_live_note`, nt-chiptune-player#2446,
#2453 and #2454) to the six VRC7 FM channels (in the voice order of
`set_voice` / `gme_nsf_channel_state`: after every other chip's). No new C API
function, no change to `gme.exports` or to any public structure; `period` for a
VRC7 voice is in the unit `gme_nsf_channel_state_t.period` already has there,
the normalized period of `get_osc_state` (1789772.5 / (period + 1) Hz; 0 to
0xFFFF, the range the entry point already checked). A period below 288 (above
about 6.2 kHz) cannot be expressed with a 9-bit F-number and a 3-bit block and
is silent (not clamped to the highest note).
**Not calling the entry point, or calling it with `index` = -1 from the start,
leaves the output bit-identical to upstream** (checked the same way as the
entries above: the nt-chiptune-player output-version digests for NSF and VGM,
the `Golden` table, and the real-data NSF files -- including the VRC7 ones --
and NES-APU VGM files before and after this patch, all unchanged). The VGM
path does not use `Nes_Vrc7_Apu` (the VRC7 of a VGM file is a YM2413), and
`ext/emu2413` is not modified.

Unlike the 2A03, the VRC6 and the S5B, the VRC7 gets **no oscillator beside
the chip** (ADR 0161 of nt-chiptune-player, Issue #2445 addendum, decision
1.2): the OPLL's own channel plays the note, through a write seam.

- `Nes_Vrc7_Apu::write_data` passes every write through `seam()` after the
  snapshot copy (`oscs [].regs`, `inst`) is updated and before the OPLL gets
  it, so the snapshot, `get_osc_state` and everything derived from them keep
  following the song. `seam()` records the song's last `$10+ch` and `$20+ch`
  (`song_regs`, with the OPLL's mirror registers `$19-$1F` / `$29-$2F` folded
  as `OPLL_writeReg` does). For the channel played by hand it drops `$10+ch`
  and replaces `$20+ch` by the live note's key, block and F-number bit 8,
  keeping only the song's sustain bit (bit 5). `$30+ch` (instrument and
  volume) and the instrument registers `$00-$07` pass unchanged: the live note
  plays the song channel's instrument and volume as they are now, also before
  the song has sounded that channel (no "silent until the song has played the
  voice" rule here).
- `live_set` writes the OPLL directly (`OPLL_writeReg`, leaving the address
  latch of `write_reg` alone). Taking a channel keys the song's note off; a
  new note keys off and on again in the same write boundary (emu2413's
  `slotOn` always enters DAMP, so the envelope starts from its head; no
  synthesis in between is needed, unlike ymfm); the same note again changes
  nothing; period 0 (or one below 288) keys off and keeps the pitch.
- When the live note moves away (or `index` = -1) the song's last F-number
  and block go back to the OPLL with the key off, and the song's key on that
  channel is held off (`hold_mask`) until the song's next key 0 -> 1 in
  `$20+ch`: the OPLL's key is level-sensitive, and passing a key-on rewrite in
  the middle of the song's note would start that note from the middle.
- Output: the channel played by hand goes to the voice's real (unmuted)
  buffer (`live_out`), ignoring the mute mask; `osc_output` / `set_output`
  record the buffer the host gave (`outs`). When a channel's buffer changes
  (`reroute`), every channel's level is first taken off the buffer it went to
  (mono path or one per channel) and starts again from 0, so no DC is left on
  any buffer. Without a mute mask the live buffer is the one every channel
  already uses, so nothing is rerouted and the mono path stays as upstream.
- `live_set` treats an `index` outside 0-5 as -1, as the VRC6 and S5B
  `live_set` do (review of nt-chiptune-player PR #2465, SEC-L-1; the only
  caller, `Nsf_Emu::set_live_note`, already passes 0-5 or -1, so the output
  does not change). Likewise a `period` of 0 or below is silent: the inverse
  conversion (`live_fnum_block`) returns at once instead of dividing by 0
  (-1) or producing a negative F-number (review of nt-chiptune-player
  PR #2465, SEC-L-2; `Nsf_Emu::set_live_note` already rejects a negative
  period and passes 0 as silent, so the output does not change).
- Every new field is set in the constructor and in `reset()`, so nothing of it
  is read uninitialized. `reset()` (via `start_track`) drops the live note,
  the hold and the routing.
- `Nsf_Emu`: `vrc7_osc_of` (the VRC7 channel of a voice, same order as
  `set_voice`), `set_live_note` hands a VRC7 voice to `vrc7->live_set` (and
  lets go of it when another voice or -1 is selected), `set_voice` keeps the
  VRC7 live channel on the unmuted buffer when the mute mask changes (the S5B
  branch there now also checks `fme7->live_channel()`, which was implied
  before because no other chip followed it).

Classification (ADR 0023): the same as the entries above -- no new
classification; the three conditions for behavior-changing patches apply:
(i) the output of every call path that does not use the entry point is
unchanged (see above), (ii) the submodule-bump tripwire table in
`core/src/hes/hes_engine.h` lists it (L-44), (iii) this entry plus the dated
LGPL-2.1 section 2(b) notice at the top of each modified file (`Nsf_Emu.h`,
`Nsf_Emu.cpp` and `gme.h` already carry the 2026-12-08 notice of the entries
above).

Files touched: `gme/Nes_Vrc7_Apu.h`, `gme/Nes_Vrc7_Apu.cpp`, `gme/Nsf_Emu.h`,
`gme/Nsf_Emu.cpp`, `gme/gme.h`, `NTCP-MODIFICATIONS.md`.

### 2026-12-08 -- NSF: play the FDS wave by hand (the "live note" of the play mode) (nt-chiptune-player#2456)

Extends the entries above (`gme_nsf_set_live_note`, nt-chiptune-player#2446,
#2453, #2454 and #2455) to the FDS wave (in the voice order of `set_voice` /
`gme_nsf_channel_state`: after the 2A03's, the VRC6's, the N163's and the
S5B's). No new C API function, no change to `gme.exports` or to any public
structure; `period` for the FDS voice is in the unit
`gme_nsf_channel_state_t.period` already has there, the normalized period of
`get_osc_state` (1789773 / (period + 1) Hz; 0 to 0xFFFF, the range the entry
point already checked). The live wave's wave_freq is the inverse,
round(65536 * 64 / (period + 1)); a value that does not fit the 12-bit
register (period below 1024) and a period of 0 or below are silent (not
clamped, and no division by zero).
**Not calling the entry point, or calling it with `index` = -1 from the start,
leaves the output bit-identical to upstream** (checked the same way as the
entries above: the nt-chiptune-player output-version digests for NSF and VGM,
the `Golden` table, and the real-data NSF files -- including the FDS ones --
and NES-APU VGM files before and after this patch, all unchanged). The VGM
path (`gme_apu_*`, Ntcp_Apu_Api.cpp) creates its own `Nes_Fds_Apu` but never
hands it a discard buffer, so the entry point cannot select anything there.

As for the 2A03, the VRC6 and the S5B, the FDS gets **an oscillator beside the
chip** (ADR 0161 of nt-chiptune-player, Issue #2445 addendum, decision 1.1):
a second wave.

- The wave clocking of `Nes_Fds_Apu::run_until` moved unchanged into
  `clock_wave( start, end, freq, volume, int& pos, blip_time_t& fract,
  int& level, Blip_Buffer* out )`, the modulation factor into the static
  `mod_factor( sweep_bias, sweep_gain )` and the master volume table into
  `master_volume()` (same arithmetic, same order of `synth` calls), so that
  the live wave runs the same code. The song's wave calls them with its own
  `wave_pos`, `wave_fract` and `last_amp`.
- The live wave has its own position, fraction and level (`live_pos`,
  `live_fract`, `live_last_amp`) and its own wave_freq (`live_freq`). It
  **reads** the song's wave RAM, envelope gain, modulator and master volume as
  they are now and never writes them, so every song write still goes to the
  song's FDS and the song's wave, envelope and modulator run exactly as if no
  live note were used.
- While the song's wave runs, the live wave runs over the same spans of
  `run_until`'s loop with the same modulation factor (the modulator applies to
  the live note: wave_freq + ((wave_freq * factor) >> 6)). While the song's
  wave does not run (no frequency, `$4083` bit 7 halt, or `$4089` bit 7 wave
  write: upstream advances nothing then), the live wave plays on with the
  factor as it is now. It is silent while the song writes the wave RAM
  (`$4089` bit 7).
- Volume (decision V2 of nt-chiptune-player ADR 0161): the song's envelope
  gain while the song's note sounds, and the largest gain of its last note
  while it rests (`note_max`). Before the song has sounded the wave it stays
  silent. A new note changes only the frequency, not the position (no click).
- The song's wave is **not** disconnected: while selected, its output goes to
  the discard buffer (`Nsf_Emu::mute_sink_`, `sink`) instead of the real
  buffer (`sunk`, `route_output`; `osc_output` records the buffer the host
  gave in `out_`); at the moment it is selected, the level it left in the real
  buffer (`last_amp`) is brought back to zero there. The live wave writes to
  the voice's real (unmuted) output buffer, ignoring the mute mask.
- When the live note moves away (or `index` = -1) the live wave's level is
  brought back to zero in its buffer and the song's wave stays on the discard
  buffer until its next note: a keyon false -> true (`sounding`, now also used
  by `get_osc_state` for its `enabled`, same expression as before: envelope
  gain and the wave's level both non-zero). As this keyon depends on the
  wave's level, the song's wave returns with that level, added back to the
  real buffer, instead of being brought to zero.
- Bookkeeping (`note_on`, `note_max`) is updated after every register write
  and at the end of every `run_until` (the keyon depends on the level, which
  moves while the wave runs); it never reaches the output on its own.
- `live_set` treats an `index` other than 0 as -1, as the VRC6, S5B and VRC7
  `live_set` do. Every new field is set in the constructor, in `reset()` and
  whenever `live_set` takes the wave (`live_clear`), so nothing of it is read
  uninitialized. `reset()` (via `start_track`) drops the live note and the
  routing.
- `Nsf_Emu`: `fds_osc_of` (the FDS wave of a voice, same order as
  `set_voice`), `set_live_note` hands the FDS voice to `fds->live_set` (and
  lets go of it when another voice or -1 is selected), `set_voice` keeps the
  FDS live wave on the unmuted buffer when the mute mask changes, `load_`
  hands `mute_sink_` to `fds`.

Classification (ADR 0023): the same as the entries above -- no new
classification; the three conditions for behavior-changing patches apply:
(i) the output of every call path that does not use the entry point is
unchanged (see above), (ii) the submodule-bump tripwire table in
`core/src/hes/hes_engine.h` lists it (L-45), (iii) this entry plus the dated
LGPL-2.1 section 2(b) notice at the top of each modified file (`Nsf_Emu.h`,
`Nsf_Emu.cpp` and `gme.h` already carry the 2026-12-08 notice of the entries
above).

Files touched: `gme/Nes_Fds_Apu.h`, `gme/Nes_Fds_Apu.cpp`, `gme/Nsf_Emu.h`,
`gme/Nsf_Emu.cpp`, `gme/gme.h`, `NTCP-MODIFICATIONS.md`.

### 2026-12-08 -- NSF: play one channel of the N163 by hand (the "live note" of the play mode) (nt-chiptune-player#2457)

Extends the entries above (`gme_nsf_set_live_note`, nt-chiptune-player#2446,
#2453, #2454, #2455 and #2456) to the eight N163 (Namco 163) channels (in the
voice order of `set_voice` / `gme_nsf_channel_state`: after the 2A03's and the
VRC6's, oscillator 0 first). No new C API function, no change to
`gme.exports` or to any public structure; `period` for an N163 voice is in the
unit `gme_nsf_channel_state_t.period` already has there, the normalized period
of `get_osc_state` (1789773 / (period + 1) Hz; 0 to 0xFFFF, the range the
entry point already checked). The live oscillator's 18-bit frequency is the
inverse with the channel count and wave length **of the moment**, recomputed on
every synthesis: round(983040 * channels * length / (period + 1)) (so the pitch
stays when the song changes the channel count or the wave length). A frequency
the song's channel could not play -- above 0x3FFFF, or below `run_until`'s
floor of 64 * channels -- and a period of 0 or below are silent (not clamped,
and no division by zero).
**Not calling the entry point, or calling it with `index` = -1 from the start,
leaves the output bit-identical to upstream** (checked the same way as the
entries above: the nt-chiptune-player output-version digests for NSF and VGM,
the `Golden` table, and the real-data NSF files -- including the N163 ones --
and NES-APU VGM files before and after this patch, all unchanged). The VGM
path (`gme_apu_*`, Ntcp_Apu_Api.cpp) does not use `Nes_Namco_Apu`.

As for the 2A03, the VRC6, the S5B and the FDS, the N163 gets **an oscillator
beside the chip** (ADR 0161 of nt-chiptune-player, Issue #2445 addendum,
decision 1.1): a ninth `Namco_Osc` (`live_osc`).

- The live oscillator runs at the end of `run_until`, over the same span, the
  same way `run_until` runs a channel (one wave step every
  `resampled_duration( 983040 ) / freq * channels`), with its own position,
  delay and level. It **reads** the selected channel's wave length, wave place,
  volume and the 128-byte RAM as they are now and never writes them, so every
  song write still goes to the song's N163 and the song's channels run exactly
  as if no live note were used. It is not counted in the active channel count
  (`$7F` bits 4-6 are the song's).
- Reads stay inside the RAM: the nibble address (`wave_pos + place`) wraps at
  8 bits, as on the chip, and the position is brought inside the wave length of
  the moment before it is read (the song may shrink the wave while the live
  note plays). The song channels' own read (`wave_pos + place` without the
  wrap, which can index past the RAM when place + length > 256) is upstream's
  and is left as it is (nt-chiptune-player#2452).
- Volume (decision V2 of nt-chiptune-player ADR 0161): the song channel's
  volume while the song's note sounds, and the largest volume of its last note
  while it rests (`notes[i].max`). Before the song has sounded the channel it
  stays silent. A channel outside the active count is played the same way (its
  last note's largest volume once the song has sounded it). A silent live note
  brings its level back to zero. A new note changes only the period, not the
  position (no click).
- The song's channel is **not** disconnected: while selected, its output goes
  to the discard buffer (`Nsf_Emu::mute_sink_`, `sink`) instead of the real
  buffer (`sink_mask`, `route_output`; `osc_output` records the buffer the
  host gave in `outs`); at the moment it is selected, the level it left in the
  real buffer (`last_amp`) is brought back to zero there. The live oscillator
  writes to the voice's real (unmuted) output buffer, ignoring the mute mask.
- When the live note moves away (or `index` = -1) the live oscillator's level
  is brought back to zero in its buffer and the song's channel stays on the
  discard buffer until its next note: a keyon false -> true (`osc_sounding`,
  now also used by `get_osc_state` for its `enabled`, same expression as
  before: in the active range, wave-length gate, volume, and the frequency
  floor), from level 0.
- Bookkeeping (`notes[i].on`, `notes[i].max`) is updated after every write to
  the data port (the keyon only changes on a write); it never reaches the
  output on its own.
- `live_set` treats an `index` outside 0-7 as -1, and a `period` outside
  0-0xFFFF as 0. Every new field is set in the constructor (before
  `output( NULL )`, which routes through `sink_mask`), in `reset()` and
  whenever `live_set` takes a channel (`live_clear`), so nothing of it is read
  uninitialized. `reset()` (via `start_track`) drops the live note and the
  routing.
- `Nsf_Emu`: `namco_osc_of` (the N163 channel of a voice, same order as
  `set_voice`), `set_live_note` hands an N163 voice to `namco->live_set` (and
  lets go of it when another voice or -1 is selected), `set_voice` keeps the
  N163 live oscillator on the unmuted buffer when the mute mask changes,
  `load_` hands `mute_sink_` to `namco`.

Classification (ADR 0023): the same as the entries above -- no new
classification; the three conditions for behavior-changing patches apply:
(i) the output of every call path that does not use the entry point is
unchanged (see above), (ii) the submodule-bump tripwire table in
`core/src/hes/hes_engine.h` lists it (L-46), (iii) this entry plus the dated
LGPL-2.1 section 2(b) notice at the top of each modified file (`Nsf_Emu.h`,
`Nsf_Emu.cpp` and `gme.h` already carry the 2026-12-08 notice of the entries
above).

Files touched: `gme/Nes_Namco_Apu.h`, `gme/Nes_Namco_Apu.cpp`, `gme/Nsf_Emu.h`,
`gme/Nsf_Emu.cpp`, `gme/gme.h`, `NTCP-MODIFICATIONS.md`.

### 2026-12-09 -- N163: wrap the wave read position at 256 nibbles (nt-chiptune-player#2452)

`Nes_Namco_Apu::run_until()` read a wave sample at nibble address
`addr = wave_pos + osc_reg [6]` through `reg [addr >> 1]`. `osc_reg [6]` (the
wave base address, 0-255 nibbles) plus `wave_pos` (0 to 31) reaches 286, but
`reg` has 0x80 bytes = 256 nibbles, so up to `reg [143]` was read: 16 bytes
past the array, i.e. whatever member follows `reg` in the object (undefined
behaviour; not caught by AddressSanitizer because it stays inside the object).

The nibble address is now masked, `addr = (wave_pos + osc_reg [6]) & 0xFF`, so
the position wraps from the end of the wave RAM to its start. The hardware
reference is the nesdev wiki "Namco 163 audio" page: the wave address register
`$7E` is 8 bits and its update pseudo-code (marked "speculative" there) is
`((phase >> 16) + offset) & $FF`. The selection of the high/low nibble is
unchanged.

Classification (ADR 0023): memory-safety fix (out-of-bounds read). Output
changes only for a song whose wave base + length exceeds 256 nibbles; every
other song is bit-exact before and after (checked against real data by the
nt-chiptune-player side, see the PR for #2452).

Files touched: `gme/Nes_Namco_Apu.cpp`, `NTCP-MODIFICATIONS.md`.

### 2026-12-09 (follow-up): restore the 2026-09-12 line of the license notice in `Nes_Namco_Apu.cpp` (nt-chiptune-player#2452, PR #2497 review M-1)

The first commit of the entry above (`41f0ec7`) replaced the line
`// Modified 2026-09-12 by nt-chiptune-player project` at the top of
`gme/Nes_Namco_Apu.cpp` with the 2026-12-09 one, so the notice of the earlier
modifications of that file (2026-09-12) was gone. The follow-up commit
(`074d338`) puts the 2026-09-12 line back and keeps the 2026-12-09 line: the
notice is one dated line per modification, as in the other modified files
(LGPL-2.1 section 2(b)). The code is unchanged; the only change is that one
comment line.

Files touched: `gme/Nes_Namco_Apu.cpp`, `NTCP-MODIFICATIONS.md`.

### 2026-12-12 -- VRC7: the per-channel path plays at the level of the optimal case (nt-chiptune-player#2486)

`Nes_Vrc7_Apu::run_until()` has two output paths. When all six channels go to
the same `Blip_Buffer` (the "optimal case") it takes `buffer [0] + buffer [1]`
of `OPLL_calc_stereo()` as the amplitude. emu2413 puts every channel on both
the left and the right output with `pan_fine` 1.0 (the default, never changed
here), so `buffer [0]` and `buffer [1]` are each the sum of `ch_out [0..13]`
(`(int16_t) (ch_out [i] * 1.0f)` is exact) and the amplitude is twice the sum
of the channels' own outputs. As soon as one channel is muted (the outputs are
no longer all the same buffer: `Nsf_Emu::set_voice` sends it to `mute_sink_`)
the code takes the per-channel path, which used `ch_out [i]` as it is: half of
the optimal case. So muting one VRC7 channel also halved all the others
(-6 dB), against the contract that a mask leaves the other channels' output
alone (nt-chiptune-player contract C-18).

The per-channel path now uses `ch_out [i] * 2`, the same scale as the optimal
case. The sum over the six channels of the per-channel amplitudes is then equal
to the optimal case's amplitude (checked with the channels 6-13 of the OPLL
silent; corrected 2026-12-12, nt-chiptune-player#2510).

Classification (ADR 0023): not an addition-only change, but the output of the
unmuted run is bit-exact before and after (the optimal case is not touched);
only a run with at least one VRC7 channel muted changes (its remaining channels
now play twice as loud as before, i.e. at the level they have unmuted). The
conditions for behavior-changing patches apply: (i) the unmuted output is
unchanged (checked by the nt-chiptune-player side: a pinned hash of a synthetic
VRC7 NSF, `Nsf_Vrc7_MaskGain.UnmutedOutputIsPinned` in
`core/tests/test_nsf_vrc7_mask_gain.cpp`, and the hashes of 27 tracks of the
real VRC7 songs before and after; the output-version table of
`core/tests/test_engine_output_version.cpp` has no VRC7 input, so it is not a
ground -- corrected 2026-12-12, nt-chiptune-player#2510), (ii) the submodule-bump
tripwire table in `core/src/hes/hes_engine.h` lists it, (iii) this entry plus
the dated LGPL-2.1 section 2(b) notice at the top of the modified file.

Not changed (noticed while checking, out of scope): switching between the two
paths while a song plays (muting or unmuting a channel in the middle) leaves
the level of the old path on the buffer, which decays through the buffer's
high-pass filter (a short click). It was there before this change (fixed by the next entry, nt-chiptune-player#2505).

Files touched: `gme/Nes_Vrc7_Apu.cpp`, `NTCP-MODIFICATIONS.md`.

### 2026-12-12 -- VRC7: muting or unmuting a channel in the middle of a song no longer steps the output by the whole mix (nt-chiptune-player#2505)

`Nes_Vrc7_Apu` keeps the level it has added to the output buffer in
`mono.last_amp` (the optimal case: all six channels go to the same
`Blip_Buffer`) or in each `oscs [i].last_amp` (the per-channel path), and
`run_until()` adds only the change from that level. A channel is muted by
`Nsf_Emu::set_voice()` sending it to `mute_sink_`, which calls `osc_output()`
and then `output_changed()`. `output_changed()` only chose the path for the
next sample: the level the old path had added stayed on its buffer (it fades
out only through the buffer's high-pass filter), while the new path started
from 0 and added its levels on top. Muting a channel therefore stepped the
output by the level of the whole mix at that moment (up to 8770 for the test
song, against at most 4039 for any one channel's own peak). Unmuting did the
same in the other direction: the muted channel's own level, kept while it went
to the sink, was carried by `output_changed()` into `mono.last_amp` as if it
were already on the buffer, so the channel entered without its DC level, and
the levels of channel 0 were not carried at all.

`osc_output()` (and so `set_output()`) now calls the new `drop_levels()`
before an output really changes. It subtracts every channel's level from the
buffer that level was added to, at the next sample to synthesize (`next_time`,
where `run_until()` continues), and sets all the levels to 0, as after
`reset()`. The first sample on the new route then adds the full levels of the
channels still sounding to the buffers they go to, at the same time position:
the net change for them is 0, and the channel that was muted is gone from the
buffer in one step. An output that does not change (`Music_Emu::mute_voices()`
calls `set_voice()` for every voice, changed or not) does nothing.
`output_changed()` lost the loop that carried the per-channel levels into
`mono.last_amp`: it skipped channel 0, mixed the 1x scale of the old
per-channel amplitude with the 2x scale of the optimal case, and all the
levels are 0 there now. The constructor now zeroes `mono` and `oscs [].output`
/ `last_amp` (they were read by `init()` -> `set_output( 0 )` before
`reset()`; they were never set before that, and `drop_levels()` would read
them).

On this line (the live note of nt-chiptune-player#2455), `reroute()` -- which
sends the channel played by hand to its own output -- did the same take-off
inline for every channel; it now calls `drop_levels()`, and `osc_output()`
decides the output it is changing to by the same rule as before (`live_out`
for the channel played by hand).

What is left, and cannot be removed: the muted channel's value at that instant
is a step (a waveform cannot be cut or entered without one), and the high-pass
filter has already taken the DC share of that channel out of the output, so a
short tail of that share follows (a few percent of the channel's own peak
after 5 ms, nothing after 20 ms). Measured on the six-channel test song of
nt-chiptune-player (`core/tests/test_nsf_vrc7_mask_click.cpp`: four switch
times, each of the six channels, both directions), as the largest absolute
difference from the run that had the channel muted (unmuted) from the start,
counted from the first sample the switch changes:

| | 0-5 ms before | 0-5 ms after | 5-20 ms before | 5-20 ms after | after 20 ms before | after 20 ms after |
|---|---|---|---|---|---|---|
| muting | 8770 | 2515 | 1346 | 77 | 5 | 1 |
| unmuting | 2942 | 2515 | 459 | 76 | 2 | 1 |

(the channels' own peaks, which bound the unavoidable step, are 3330 to 4039).

Classification (ADR 0023): not an addition-only change, but the output of a
song that never changes its mask is bit-exact before and after (the first
mask, set right after the track starts, finds all the levels at 0). Only a
run that changes the mask of a VRC7 channel while it plays changes, at the
switch. The conditions for behavior-changing patches apply: (i) the unmuted
output is unchanged (checked by the nt-chiptune-player side: the pinned hash of
a synthetic VRC7 NSF, `Nsf_Vrc7_MaskGain.UnmutedOutputIsPinned` in
`core/tests/test_nsf_vrc7_mask_gain.cpp`, and a hash comparison of all 96
tracks, 20 seconds each, of the real VRC7 songs; the output-version table of
`core/tests/test_engine_output_version.cpp` has no VRC7 input, so it is not a
ground -- corrected 2026-12-12, nt-chiptune-player#2510), (ii) the submodule-bump tripwire
table in `core/src/hes/hes_engine.h` lists it, (iii) this entry plus the dated
LGPL-2.1 section 2(b) notice at the top of the modified files.

Files touched: `gme/Nes_Vrc7_Apu.cpp`, `gme/Nes_Vrc7_Apu.h`,
`NTCP-MODIFICATIONS.md`.

### 2026-12-12 -- HES / NSF: the pan, the volume and the DDA case of the live note while the song rests (nt-chiptune-player#2519)

Behavior-changing patch to the live note of the play mode (the entries of
nt-chiptune-player#2391, #2446, #2453, #2454, #2456 and #2457 above). It only
changes what the live note plays while the song voice it follows rests; no new
C API. **Not calling `gme_hes_set_live_note` / `gme_nsf_set_live_note`, or
calling them with `index` = -1, leaves the output bit-identical to the previous
pin** (`678df43`): every value added here is bookkeeping that reaches the
output only through the live oscillators.

What changed:

- HES, pan (`Hes_Apu::live_refresh`): when the song voice's pan (`$805`) is 0
  (all 8 bits zero) the live note uses the last non-zero pan of that voice;
  when the voice's `bal_snap` (the global balance of its last gain computation)
  is 0, the last non-zero `bal_snap`. A pan with only one side at 0 (`$F0`,
  `$0F`, ...) is used as it is. Both remembered values start at `0xFF` (the
  reset value of the pan and of the global balance) after `reset()`, and are
  updated on every gain computation (`note_changed`), whether the voice sounds
  or not. This applies while the voice sounds as well (a voice whose pan goes to
  0 at volume 31 keeps a small non-zero gain, so its keyon stays true).
- HES, DDA (`Hes_Apu::live_refresh` / `note_changed`): a voice whose last note
  (the last interval with keyon true) had DDA mode (`$804` bit 6) on stays
  silent through the rest that follows; a later note in wave mode makes its
  rests sound again. (While DDA mode is on the live note was already silent.)
- HES and NSF, volume of a rest: still the largest volume of the voice's last
  note, except while **every voice of the song has rested for at least 3
  seconds**: then the largest volume the voice has played since the reset
  (`start_track`). "Every voice" is the visualization's keyon of every voice
  (HES: `note_on` of the six oscillators; NSF: `channel_state().enabled` of
  every voice of every chip, which the song oscillator of the voice played by
  hand keeps reporting). The 3 seconds are counted in emulated clocks at the
  end of each `run_clocks()` (one frame, the observation interval), by
  `Hes_Emu` (`rest_clocks_`, `Hes_Apu::all_resting()` / `live_long_rest()`) and
  `Nsf_Emu` (`rest_clocks_`, `live_rest_changed()`, which passes the switch to
  the 2A03, MMC5, VRC6, S5B, FDS and N163 with `live_long_rest()`). The count
  starts again as soon as one voice sounds. Both counters are reset by
  `start_track`.
- The "largest volume since the reset" (`song_max`) counts the same value as
  the largest volume of the last note: HES the channel volume (`$804` bits
  0-4, DDA notes included); 2A03 / MMC5 squares only constant-volume notes
  (`regs [0]` bit 4 set; the low 4 bits of an envelope-mode note are the
  envelope's period), so a rest after an envelope-mode note still restarts its
  envelope at each key press as before; VRC6 squares the volume, the VRC6 saw
  its accumulator rate; S5B the volume register's low 4 bits outside envelope
  mode; N163 the 4-bit volume; FDS `env_gain`. The triangle and the VRC7 are
  unchanged (no volume of a rest).

Classification (ADR 0023): not an addition-only change (existing function
bodies are modified), not a memory-safety fix, not an upstream logic bug and
not an NSF-specification fix. Like the live-note entries above it changes
behavior only for callers of the live-note entry points, so it takes **no new
classification** and the three conditions for behavior-changing patches apply:
(i) the output of every call path that does not use the entry points is
unchanged (checked by nt-chiptune-player: its output-version digests and
golden tables unchanged, pinned hashes of synthetic HES and NSF songs with
long rests, pan 0 and DDA notes rendered with the previous pin, and a hash
comparison of the real HES and NSF songs before and after), (ii) the
submodule-bump tripwire table in `core/src/hes/hes_engine.h` lists it, (iii)
this entry plus the dated LGPL-2.1 section 2(b) notice at the top of each
modified file.

Files touched: `gme/Hes_Apu.h`, `gme/Hes_Apu.cpp`, `gme/Hes_Emu.h`,
`gme/Hes_Emu.cpp`, `gme/Nes_Apu.h`, `gme/Nes_Apu.cpp`, `gme/Nes_Vrc6_Apu.h`,
`gme/Nes_Vrc6_Apu.cpp`, `gme/Nes_Fme7_Apu.h`, `gme/Nes_Fme7_Apu.cpp`,
`gme/Nes_Fds_Apu.h`, `gme/Nes_Fds_Apu.cpp`, `gme/Nes_Namco_Apu.h`,
`gme/Nes_Namco_Apu.cpp`, `gme/Nsf_Emu.h`, `gme/Nsf_Emu.cpp`,
`NTCP-MODIFICATIONS.md`.

### 2026-12-12 (follow-up): correct the grounds of condition (i) in the two VRC7 entries above (nt-chiptune-player#2510)

The entries of nt-chiptune-player#2486 and #2505 gave "the SHA-256 table of
`core/tests/test_engine_output_version.cpp`" as a check that the unmuted
output is unchanged. The synthetic inputs of that table have no VRC7, so it
does not watch the VRC7. Both entries now give the checks that do: the pinned
hash of a synthetic six-channel VRC7 NSF
(`Nsf_Vrc7_MaskGain.UnmutedOutputIsPinned`) and a hash comparison of the real
VRC7 songs before and after (27 tracks for #2486; all 96 tracks, 20 seconds
each, for #2505). The #2486 entry also said that the OPLL channels 6-13 are
ones "which the VRC7 never sets up"; a song can still write the registers of
the OPLL channels 6-8 (outside the VRC7's six channels), and the per-channel
path leaves them out (nt-chiptune-player#2508, not fixed here), so the sentence
now states only the condition of the check. The code is unchanged.

Files touched: `NTCP-MODIFICATIONS.md`.

### 2026-12-13 -- HES / NSF: decide the rest volume of the live note at the key press; HES counts only wave-mode notes in the largest volume and leaves DDA-mode voices out of "every voice rests" (nt-chiptune-player#2529)

Behavior-changing patch to the live note's rest volume of the entry above
(nt-chiptune-player#2519). No new C API. **Not calling
`gme_hes_set_live_note` / `gme_nsf_set_live_note`, or calling them with
`index` = -1, leaves the output bit-identical to the previous pin**
(`85c8fb7`): the values changed here are read only by the live oscillators.

What changed:

- HES and NSF, when the rest volume is chosen: whether a rest of the live note
  takes the largest volume of the voice's last note or the largest volume since
  the reset ("long rest", every voice of the song resting for 3 seconds) is now
  decided **at the key press** and kept until the key is released, instead of
  following the switch as it changes. A key press is every call of `live_set`
  with a non-zero period (a press, a new note, or the same period again: the
  host may pass only the latest of a release and a press, so the period alone
  does not tell a press). The chips keep the decision in one bit (`live_v6`,
  set from `long_rest` at the press, cleared by `reset()`); `live_long_rest()`
  now only stores the switch and no longer re-reads the live oscillator. So a
  note held across the 3 seconds stays at the volume of the last note until
  released, and a note pressed after the 3 seconds keeps the largest volume
  even when the song starts sounding again (while the song voice it follows
  sounds, the live note follows the song's volume as before). Files:
  `Hes_Apu`, `Nes_Apu` (2A03 and MMC5), `Nes_Vrc6_Apu`, `Nes_Fme7_Apu`,
  `Nes_Fds_Apu`, `Nes_Namco_Apu`.
- HES, the largest volume since the reset (`song_max`): counts only the channel
  volume of a voice that sounds in wave mode at that moment (`$804` bit 6, DDA,
  and `$807` bit 7, noise, both clear); a note that switches modes in the
  middle counts only its wave-mode part. `note_changed` is now also run after a
  `$807` write (voices 4 and 5), so a switch from noise to wave mode with no
  `$804` / `$805` write is counted; the write does not change the keyon, so the
  run only records. A voice that has not sounded a wave-mode note yet
  (`song_max` still 0) keeps the volume of its last note after the 3 seconds.
  The largest volume of the last note (`note_max`) and the DDA case of a rest
  (`note_dda`) are unchanged. NSF unchanged.
- HES, "every voice rests" (`Hes_Apu::all_resting`, read by `Hes_Emu` at the
  end of each `run_clocks()`): a voice in DDA mode at that moment (`$804`
  bit 6) no longer counts as sounding, even with its keyon true (a DDA voice
  that stopped changing its sample keeps its keyon with no audible output). A
  voice in noise mode still counts. NSF unchanged.

Classification (ADR 0023): same as the entry of nt-chiptune-player#2519 --
**no new classification**, and the three conditions for behavior-changing
patches apply: (i) the output of every call path that does not use the entry
points is unchanged (checked by nt-chiptune-player: its output-version digests
and golden tables unchanged, the pinned hashes of the synthetic HES and NSF
songs of #2519 and of two synthetic HES songs with DDA- and noise-mode writes
rendered with the previous pin, and a hash comparison of the real HES and NSF
songs before and after), (ii) the submodule-bump tripwire table in
`core/src/hes/hes_engine.h` lists it (L-51), (iii) this entry plus the dated
LGPL-2.1 section 2(b) notice at the top of each modified file.

Files touched: `gme/Hes_Apu.h`, `gme/Hes_Apu.cpp`, `gme/Nes_Apu.h`,
`gme/Nes_Apu.cpp`, `gme/Nes_Vrc6_Apu.h`, `gme/Nes_Vrc6_Apu.cpp`,
`gme/Nes_Fme7_Apu.h`, `gme/Nes_Fme7_Apu.cpp`, `gme/Nes_Fds_Apu.h`,
`gme/Nes_Fds_Apu.cpp`, `gme/Nes_Namco_Apu.h`, `gme/Nes_Namco_Apu.cpp`,
`NTCP-MODIFICATIONS.md`.

### 2026-12-13 (follow-up): initialize the rest bookkeeping in the constructors and correct two comments (nt-chiptune-player#2529)

Follow-up to the entry above, from the review of nt-chiptune-player PR #2531.
**No change of the output** on any path: the values were already set by
`reset()`, which every constructor calls.

- `Nes_Vrc6_Apu`, `Nes_Fme7_Apu`, `Nes_Fds_Apu`, `Nes_Namco_Apu`: the
  constructors now also set `long_rest` and `live_v6` to false before calling
  `reset()` (the 2A03 / MMC5 `Nes_Apu` and `Hes_Apu` already did). They no
  longer depend on `reset()` alone to be defined.
- `Hes_Emu::run_clocks` and `Nsf_Emu::live_rest_changed`: the comments now say
  that the 3-second switch applies to a live note pressed after it, decided at
  the press (`live_v6`), that `live_long_rest` only stores the flag, and (HES)
  that a voice in DDA mode does not count as sounding. Comments only.

Classification (ADR 0023): same as the entry above. Files touched:
`gme/Nes_Vrc6_Apu.cpp`, `gme/Nes_Fme7_Apu.h`, `gme/Nes_Fds_Apu.h`,
`gme/Nes_Namco_Apu.cpp`, `gme/Hes_Emu.cpp`, `gme/Nsf_Emu.cpp`,
`NTCP-MODIFICATIONS.md`.

## Known upstream bugs (not modified)

Bugs found in upstream code during nt-chiptune-player development that this fork
does **not** patch (out of scope for the fix that found them, or not yet
prioritized). Listed here so they aren't rediscovered from scratch; see the
linked issue for detail and status.

(None at this time -- the `Hes_Emu::cpu_write` / `CPU_WRITE_FAST_` entry
previously listed here was fixed on 2026-08-31; see above.)
