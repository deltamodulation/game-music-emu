/* Game music emulator library C interface (also usable from C++) */

/* Modified 2026-08-17, 2026-08-19 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md */
/* Modified 2026-09-04 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md */
/* Modified 2026-09-12 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md */
/* Modified 2026-09-28 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md */
/* Modified 2026-09-17 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md */
/* Modified 2026-09-18 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md */
/* Modified 2026-12-04 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md */
/* Modified 2026-11-05 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md */
/* Modified 2026-11-11 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md */
/* Modified 2026-12-07 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md */
/* Modified 2026-12-08 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md */

/* Game_Music_Emu 0.6.6 */
#ifndef GME_H
#define GME_H

#ifdef __cplusplus
	extern "C" {
#endif

#define GME_VERSION 0x000606 /* 1 byte major, 1 byte minor, 1 byte patch-level */

/* Error string returned by library functions, or NULL if no error (success) */
typedef const char* gme_err_t;

/* First parameter of most gme_ functions is a pointer to the Music_Emu */
typedef struct Music_Emu Music_Emu;


/* Setup compiler defines useful for exporting required public API symbols in gme.cpp */
#ifndef BLARGG_EXPORT
    #if defined (_WIN32)
        #if defined(BLARGG_BUILD_DLL)
            #define BLARGG_EXPORT __declspec(dllexport)
        #else
            #define BLARGG_EXPORT /* Leave blank: friendly with both static and shared linking. */
        #endif
    #elif defined (LIBGME_VISIBILITY)
        #define BLARGG_EXPORT __attribute__((visibility ("default")))
    #else
        #define BLARGG_EXPORT
    #endif
#endif


/******** Basic operations ********/

/* Create emulator and load game music file/data into it. Sets *out to new emulator. */
BLARGG_EXPORT gme_err_t gme_open_file( const char path [], Music_Emu** out, int sample_rate );

/* Number of tracks available */
BLARGG_EXPORT int gme_track_count( Music_Emu const* );

/* Start a track, where 0 is the first track */
BLARGG_EXPORT gme_err_t gme_start_track( Music_Emu*, int index );

/* Generate 'count' 16-bit signed samples info 'out'. Output is in stereo. */
BLARGG_EXPORT gme_err_t gme_play( Music_Emu*, int count, short out [] );

/* Finish using emulator and free memory */
BLARGG_EXPORT void gme_delete( Music_Emu* );


/******** Track position/length ********/

/* Set time to start fading track out. Once fade ends track_ended() returns true.
Fade time can be changed while track is playing. */
BLARGG_EXPORT void gme_set_fade( Music_Emu*, int start_msec );

/** See gme_set_fade.
 * @since 0.6.4
 */
BLARGG_EXPORT void gme_set_fade_msecs( Music_Emu*, int start_msec, int length_msecs );

/**
 * If do_autoload_limit is nonzero, then automatically load track length
 * metadata (if present) and terminate playback once the track length has been
 * reached. Otherwise playback will continue for an arbitrary period of time
 * until a prolonged period of silence is detected.
 *
 * Not all individual emulators support this setting.
 *
 * By default, playback limits are loaded and applied.
 *
 * @since 0.6.3
 */
BLARGG_EXPORT void gme_set_autoload_playback_limit( Music_Emu *, int do_autoload_limit );

/** See gme_set_autoload_playback_limit.
 * (This was actually added in 0.6.3, but wasn't exported because of a typo.)
 * @since 0.6.4
 */
BLARGG_EXPORT int gme_autoload_playback_limit( Music_Emu const* );

/* True if a track has reached its end */
BLARGG_EXPORT int gme_track_ended( Music_Emu const* );

/* Number of milliseconds (1000 = one second) played since beginning of track */
BLARGG_EXPORT int gme_tell( Music_Emu const* );

/* Number of samples generated since beginning of track */
BLARGG_EXPORT int gme_tell_samples( Music_Emu const* );

/* Number of milliseconds played since beginning of track (scaled with tempo).
 * @since 0.6.5 */
BLARGG_EXPORT int gme_tell_scaled( Music_Emu const* );

/* Seek to new time in track. Seeking backwards or far forward can take a while. */
BLARGG_EXPORT gme_err_t gme_seek( Music_Emu*, int msec );

/* Equivalent to restarting track then skipping n samples */
BLARGG_EXPORT gme_err_t gme_seek_samples( Music_Emu*, int n );

/* Seek to new time in track (scaled with tempo).
 * @since 0.6.5 */
BLARGG_EXPORT gme_err_t gme_seek_scaled( Music_Emu*, int msec );


/******** Informational ********/

/* If you only need track information from a music file, pass gme_info_only for
sample_rate to open/load. */
enum { gme_info_only = -1 };

/* Most recent warning string, or NULL if none. Clears current warning after returning.
Warning is also cleared when loading a file and starting a track. */
BLARGG_EXPORT const char* gme_warning( Music_Emu* );

/* Load m3u playlist file (must be done after loading music) */
BLARGG_EXPORT gme_err_t gme_load_m3u( Music_Emu*, const char path [] );

/* Clear any loaded m3u playlist and any internal playlist that the music format
supports (NSFE for example). */
BLARGG_EXPORT void gme_clear_playlist( Music_Emu* );

/* Gets information for a particular track (length, name, author, etc.).
Must be freed after use. */
typedef struct gme_info_t gme_info_t;
BLARGG_EXPORT gme_err_t gme_track_info( Music_Emu const*, gme_info_t** out, int track );

/* Frees track information */
BLARGG_EXPORT void gme_free_info( gme_info_t* );

struct gme_info_t
{
	/* times in milliseconds; -1 if unknown */
	int length;			/* total length, if file specifies it */
	int intro_length;	/* length of song up to looping section */
	int loop_length;	/* length of looping section */

	/* Length if available, otherwise intro_length+loop_length*2 if available,
	otherwise a default of 150000 (2.5 minutes). */
	int play_length;

	/* fade length in milliseconds; -1 if unknown */
	int fade_length;

	int i5,i6,i7,i8,i9,i10,i11,i12,i13,i14,i15; /* reserved */

	/* empty string ("") if not available */
	const char* system;
	const char* game;
	const char* song;
	const char* author;
	const char* copyright;
	const char* comment;
	const char* dumper;

	const char *s7,*s8,*s9,*s10,*s11,*s12,*s13,*s14,*s15; /* reserved */
};


/******** Advanced playback ********/

/* Adjust stereo echo depth, where 0.0 = off and 1.0 = maximum. Has no effect for
GYM, SPC, and Sega Genesis VGM music */
BLARGG_EXPORT void gme_set_stereo_depth( Music_Emu*, double depth );

/* Disable automatic end-of-track detection and skipping of silence at beginning
if ignore is true */
BLARGG_EXPORT void gme_ignore_silence( Music_Emu*, int ignore );

/* Adjust song tempo, where 1.0 = normal, 0.5 = half speed, 2.0 = double speed.
Track length as returned by track_info() assumes a tempo of 1.0. */
BLARGG_EXPORT void gme_set_tempo( Music_Emu*, double tempo );

/* Number of voices used by currently loaded file */
BLARGG_EXPORT int gme_voice_count( Music_Emu const* );

/* Name of voice i, from 0 to gme_voice_count() - 1 */
BLARGG_EXPORT const char* gme_voice_name( Music_Emu const*, int i );

/* Mute/unmute voice i, where voice 0 is first voice */
BLARGG_EXPORT void gme_mute_voice( Music_Emu*, int index, int mute );

/* Set muting state of all voices at once using a bit mask, where -1 mutes all
voices, 0 unmutes them all, 0x01 mutes just the first voice, etc. */
BLARGG_EXPORT void gme_mute_voices( Music_Emu*, int muting_mask );

/* nt-chiptune-player fork addition (LGPL-2.1 modification; see the "Design
rationale" section of NTCP-MODIFICATIONS.md at the root of this repository
for the rationale -- nt-chiptune-player's ADR 0023 covers the same ground in
more detail, at
https://github.com/deltamodulation/nt-chiptune-player/blob/main/docs/adr/0023-libgme-fork-minimal-c-api.md,
if that repository happens to be accessible to you): read-only per-channel
state snapshot for the HES (PC Engine HuC6280 PSG) emulator. Not part of
upstream gme_type_t-generic API -- HES-specific because the raw register
layout (period/noise/balance) needed for pitch and pan reconstruction has no
cross-format equivalent in this codebase. */
/* Struct layout is frozen for ABI compatibility with the nt-chiptune-player
JNI bridge -- append new fields at the end only; never reorder, resize, or
remove existing fields. */
typedef struct gme_hes_channel_state_t
{
	unsigned char enabled;     /* control bit7: oscillator enabled */
	unsigned char dda_mode;    /* control bit6: direct D/A mode (no tone, raw DAC writes) */
	unsigned char noise_on;    /* noise bit7 (channels 4/5 only): noise mode enabled */
	unsigned char channel_vol; /* control bits4-0: channel volume, 0-31 */
	unsigned char balance;     /* raw balance register: bits7-4 = left weight, bits3-0 = right weight */
	unsigned short period;     /* 12-bit waveform period register (0 = silent/keycode invalid) */
	unsigned char noise_freq;  /* noise bits4-0 (channels 4/5 only): noise frequency, 0-31 */
	short gain_l;              /* synthesized final linear gain, left */
	short gain_r;              /* synthesized final linear gain, right */
} gme_hes_channel_state_t;

/* Fill *out with channel `index`'s current state (0 <= index < gme_voice_count()).
Returns NULL on success. Returns an error string if `me` is not a HES emulator
or `index` is out of range; *out is left unmodified in that case.
Not thread-safe: call only from the same thread as gme_play(), and only
between gme_play() calls (not concurrently with one). */
BLARGG_EXPORT gme_err_t gme_hes_channel_state( Music_Emu const*, int index, gme_hes_channel_state_t* out );

/* nt-chiptune-player fork addition (Issue #321): set the internal emulation-batch
length, in milliseconds, of a HES emulator. That batch length is what bounds the
time resolution of gme_hes_channel_state: register state can only be observed at
batch boundaries, so a shorter batch means finer observation. Valid range is
1..1000 ms; an error string is returned outside that range, if `me` is not a HES
emulator, or if no buffer has been allocated yet.

Call AFTER loading a file and BEFORE gme_start_track (it clears the buffer, so
calling it mid-playback would drop already-synthesized samples). Not calling it at
all leaves the upstream default (50 ms) untouched -- this API is strictly opt-in
and changes nothing for callers that ignore it.

Not thread-safe: call only from the same thread as gme_play(), and not
concurrently with one. */
BLARGG_EXPORT gme_err_t gme_hes_set_observe_interval_ms( Music_Emu*, int msec );

/* nt-chiptune-player fork addition (Issue #2391 / ADR 0161): play one voice of a HES by hand
(the play mode). `index` = the voice (0 <= index < gme_voice_count()) whose song output is
silenced and replaced; -1 = none (the song voice sounds again from its next note on). `period`
= the 12-bit PSG period the replacement plays (0 = silent; the frequency is
7159091 / (64 * period) Hz, the same formula the channel state's `period` uses). The
replacement plays the song voice's own wave memory, pan and volume (the volume of its last
note while the song voice rests), so it changes pitch only; it is silent while the song voice
is in DDA or noise mode. The song voice keeps running exactly as if it were audible, and is
not affected by gme_mute_voices: the replacement ignores the mute mask, which stays in force
for the song voice. Without a call, or with index -1 from the start, output is bit-identical to
upstream. Returns an error string if `me` is not a HES emulator or an argument is out of range.

Not thread-safe: call only from the same thread as gme_play(), and only between gme_play()
calls. It takes effect from the next block the emulator synthesizes (blocks already queued in
the output buffer are played first; see gme_hes_set_observe_interval_ms), and is reset by
gme_start_track. */
BLARGG_EXPORT gme_err_t gme_hes_set_live_note( Music_Emu*, int index, int period );

/* nt-chiptune-player fork addition (Issue #558; same rationale/ADR 0023 as
gme_hes_channel_state above): read-only per-channel state snapshot for the NSF
(NES/Famicom 2A03 APU + optional expansion sound chips) emulator. NSF-specific
for the same reason as the HES struct: the raw register layout needed for
pitch/volume reconstruction has no cross-format equivalent in this codebase,
and differs per expansion chip. Field composition mirrors
gme_hes_channel_state_t (same 9-field shape); the two struct layouts are
independently frozen and not interchangeable. */
/* Struct layout is frozen for ABI compatibility with the nt-chiptune-player
JNI bridge -- append new fields at the end only; never reorder, resize, or
remove existing fields. */
typedef struct gme_nsf_channel_state_t
{
	unsigned char enabled;     /* channel currently gated on (chip-specific "playing" signal, e.g. length counter > 0) */
	unsigned char chip_id;     /* 0=2A03, 1=VRC6, 2=VRC7, 3=FDS, 4=N163(Namco 106), 5=S5B(Sunsoft FME-7), 6=MMC5 */
	unsigned char noise_on;    /* 2A03 noise channel only: always 1 for that voice, else 0 */
	unsigned char channel_vol; /* raw volume/envelope/gain, 0-15 (chip-specific scale; 2A03 DMC uses DAC>>3) */
	unsigned char reserved0;   /* ABI parity with gme_hes_channel_state_t (was balance); always 0, reserved */
	unsigned short period;     /* raw timer period register, chip-specific units (0 = keycode invalid).
	                              nt-chiptune-player fork addition (Issue #587): for the 2A03 noise
	                              voice (chip_id=0, noise_on=1) this instead carries the 4-bit noise
	                              period-table index (regs[2] & 15, 0-15) -- 0 is a valid index here,
	                              not "silent"; the caller maps it to a keyboard position for
	                              visualization rather than treating it as a musical pitch.
	                              nt-chiptune-player fork addition (Issue #651): for the 2A03 DMC
	                              voice (chip_id=0, chan index 4) this instead carries the 4-bit
	                              $4010 rate-index (regs[0] & 0x0F, 0-15) -- same "index, not a
	                              musical pitch" convention as the noise voice above. */
	unsigned char reserved1;   /* ABI parity with gme_hes_channel_state_t (was noise_freq); always 0, reserved */
	short gain_l;              /* proxy amplitude (last synthesized output delta accumulator) */
	short gain_r;              /* same as gain_l -- NES/expansion voices in this fork are mono-routed internally */
	unsigned char duty_valid;  /* nt-chiptune-player fork addition (Issue #1933): non-zero if `duty` below carries a
	                              meaningful pulse duty for this voice. Set for the square voices only (2A03 / MMC5
	                              Square 1-2, VRC6 Pulse 1-2); 0 for triangle, noise, DMC, saw, FM, wavetable and
	                              every other voice, and for a VRC6 pulse whose $9000/$A000 bit 7 (the "mode" flag
	                              that forces a constant output at the volume) is set -- the duty setting has no
	                              effect then. A zero-initialized struct therefore reads as "no duty". */
	unsigned char duty;        /* raw duty setting, valid only when duty_valid is non-zero. 2A03 / MMC5: bits 7-6 of
	                              the control register ($4000 / $4004 / $5000 / $5004), 0-3 (0 = 12.5%, 1 = 25%,
	                              2 = 50%, 3 = 75% i.e. negated 25%). VRC6: bits 6-4 of $9000 / $A000, 0-7 (the
	                              wave is high for duty + 1 steps of 16) */
} gme_nsf_channel_state_t;

/* Fill *out with channel `index`'s current state (0 <= index < gme_voice_count()).
Returns NULL on success. Returns an error string if `me` is not an NSF emulator
or `index` is out of range; *out is left unmodified in that case.
Not thread-safe: call only from the same thread as gme_play(), and only
between gme_play() calls (not concurrently with one). */
BLARGG_EXPORT gme_err_t gme_nsf_channel_state( Music_Emu const*, int index, gme_nsf_channel_state_t* out );

/* nt-chiptune-player fork addition (Issue #558 / ADR 0070 裁定 6): set the
internal emulation-batch length, in milliseconds, of an NSF emulator. Same
contract as gme_hes_set_observe_interval_ms above (valid range 1..1000 ms,
call AFTER load and BEFORE gme_start_track, opt-in / upstream default
unchanged if not called). */
BLARGG_EXPORT gme_err_t gme_nsf_set_observe_interval_ms( Music_Emu*, int msec );

/* nt-chiptune-player fork addition (Issue #2446 / ADR 0161): play one voice of an NSF by hand
(the play mode). `index` = the voice (0 <= index < gme_voice_count(), the order of
gme_nsf_channel_state) whose song output is silenced and replaced; -1 = none (the song voice
sounds again from its next note on, or for the 2A03 / MMC5 from its next write of the
channel's fourth register). `period` = what the replacement plays, in the unit of
gme_nsf_channel_state_t.period for that voice (0 = silent): for the 2A03 / MMC5 squares and the
2A03 triangle the 11-bit timer period (1789773 / (16 * (period + 1)) Hz for a square,
1789773 / (32 * (period + 1)) Hz for the triangle at the NTSC clock); for the VRC6 the register
value + 1 (1789773 / (16 * period) Hz for a square, 1789773 / (14 * period) Hz for the saw); for
the S5B the 12-bit tone period (1789773 / (32 * period) Hz; 1 to 3 are silent, as for the song); for
the VRC7 the normalized period of gme_nsf_channel_state (1789772.5 / (period + 1) Hz; below 288,
above about 6.2 kHz, the F-number and block cannot express it and the voice is silent); for the
FDS the normalized period of gme_nsf_channel_state (1789773 / (period + 1) Hz; the wave_freq it
stands for, round(65536 * 64 / (period + 1)), is silent above 0xFFF, i.e. below period 1024); for
the N163 the normalized period of gme_nsf_channel_state (1789773 / (period + 1) Hz; the 18-bit
frequency it stands for at the channel count and wave length of the moment,
round(983040 * channels * length / (period + 1)), is silent above 0x3FFFF or below 64 * channels,
as for the song). The
largest value accepted is that of the voice's chip: 0x7FF for the 2A03 and MMC5, 0x1000 for
VRC6, 0xFFF for S5B, 0xFFFF for VRC7, FDS and N163.
Only the 2A03's squares and triangle, the MMC5's squares, the VRC6's squares and saw, the S5B's
tones, the VRC7's FM channels, the FDS wave and the N163's 8 channels are replaced; a call for another voice is handled like index -1 (nothing is replaced). A
square plays the song voice's own control register (duty, volume or envelope) while the song
voice sounds, and the one of its last note while it rests (with that note's largest volume, or
its envelope started again on every call); it is silent until the song has sounded the voice
once. It ignores the length counter and the sweep. The triangle plays whenever a period is
given (no length counter, no linear counter, no $4015). The VRC6 saw does the same as a square
with its accumulator rate in place of the volume; a VRC6 square is silent while the song voice
has the mode bit (constant output) set. An S5B tone does the same as a square with its volume
(no duty), and is silent while the song voice is noise only or in envelope mode. A VRC7 channel
has no oscillator beside the OPLL: the OPLL's own channel plays the note with the song's
instrument, volume and sustain (as they are now, also before the song has sounded the channel)
while the song's F-number, block and key for it are held back; every new note keys off and on
again (the envelope starts from its head), the same note again changes nothing. On release the
song's last F-number and block go back and the song's channel sounds again from its next key
0 -> 1 (not from the middle of a note). The FDS wave plays a second wave beside the song's, at its
own position, reading the song's wave RAM, envelope gain (as a square reads its volume) and
modulator as they are now, without writing them; it is silent while the song writes the wave
RAM ($4089 bit 7), and plays on (with the modulation held) while the song's wave is halted
($4083 bit 7). An N163 channel plays a second oscillator beside the song's, at its own position,
reading the song channel's wave length, wave place (wrapping inside the 128-byte RAM), volume (as
a square reads its volume) and the wave RAM as they are now, without writing them; it is not
counted as an active channel, and a channel outside the active count plays the same way (silent
until the song has sounded it). Except for the VRC7, the song voice keeps running exactly
as if it were audible. The replacement is not affected by gme_mute_voices: it ignores the mute
mask, which stays in force for the song voice. Without a call, or with index -1 from the start, output is bit-identical to
upstream. Returns an error string if `me` is not an NSF emulator or an argument is out of range
(nothing changes then).

Not thread-safe: call only from the same thread as gme_play(), and only between gme_play()
calls. It takes effect from the next block the emulator synthesizes (blocks already queued in
the output buffer are played first; see gme_nsf_set_observe_interval_ms), and is reset by
gme_start_track. */
BLARGG_EXPORT gme_err_t gme_nsf_set_live_note( Music_Emu*, int index, int period );

/* nt-chiptune-player fork addition (Issue #591; same rationale/ADR 0023 as
gme_hes_channel_state above): read-only per-channel state snapshot for the SPC
(SNES S-DSP) emulator. Unlike the HES/NSF structs, this exposes only the four
S-DSP register fields that nt-chiptune-player's visualizer actually derives a
keycode/envelope from (ADR 0075 裁定 7) -- adsr/gain/outx are deliberately left
out (srcn was appended later, Issue #1933); the struct can grow append-only
further if a use for the rest appears. */
/* Struct layout is frozen for ABI compatibility with the nt-chiptune-player
JNI bridge -- append new fields at the end only; never reorder, resize, or
remove existing fields. */
typedef struct gme_spc_channel_state_t
{
	unsigned short pitch;      /* 14-bit S-DSP pitch register (v_pitchh:v_pitchl), sample playback rate; 0 = no meaningful pitch */
	unsigned char  non;        /* non-zero if this voice's bit is set in the S-DSP NON (noise enable) register */
	unsigned char  noise_rate; /* 5-bit S-DSP noise rate (FLG register bits 4-0), 0-31; shared by all voices */
	unsigned char  envx;       /* 7-bit S-DSP per-voice envelope value (ENVX), 0 = silent */
	unsigned char  srcn;       /* nt-chiptune-player fork addition (Issue #1933): S-DSP per-voice SRCN register (source
	                              number, the BRR sample's index in the sample directory), 0-255, the register value
	                              as the driver last wrote it. Not meaningful while `non` is set (a noise voice does
	                              not play a BRR sample) */
} gme_spc_channel_state_t;

/* Fill *out with channel `index`'s current state (0 <= index < gme_voice_count(),
always 8 for SPC). Returns NULL on success. Returns an error string if `me` is
not an SPC emulator or `index` is out of range; *out is left unmodified in
that case.
Not thread-safe: call only from the same thread as gme_play(), and only
between gme_play() calls (not concurrently with one). */
BLARGG_EXPORT gme_err_t gme_spc_channel_state( Music_Emu const*, int index, gme_spc_channel_state_t* out );

/* nt-chiptune-player fork addition (Issue #591 / ADR 0075 裁定 7): set the
internal emulation-batch length, in milliseconds, of an SPC emulator. Unlike
gme_hes_set_observe_interval_ms / gme_nsf_set_observe_interval_ms (which resize
a Classic_Emu Blip_Buffer), this resizes Spc_Emu's internal Fir_Resampler input
buffer -- Spc_Emu is not a Classic_Emu subclass. When the output sample rate
equals the SPC native rate (32000 Hz) the resampler is bypassed entirely and
this call is a harmless no-op; the actual observation granularity is then the
caller's gme_play() chunk size instead. Valid range is 1..1000 ms; an error
string is returned outside that range or if `me` is not an SPC emulator.

Call AFTER loading a file and BEFORE gme_start_track (it clears the resampler
buffer, so calling it mid-playback would drop already-synthesized samples).
Not calling it at all leaves the upstream default (50 ms) untouched -- this
API is strictly opt-in and changes nothing for callers that ignore it.

Not thread-safe: call only from the same thread as gme_play(), and not
concurrently with one. */
BLARGG_EXPORT gme_err_t gme_spc_set_observe_interval_ms( Music_Emu*, int msec );

/* nt-chiptune-player fork addition (Issue #599; same rationale/ADR 0023 as
gme_hes_channel_state above): read-only per-channel state snapshot for the GBS
(Game Boy Gb_Apu) emulator. Like the SPC struct (and unlike the HES/NSF 9-field
shape), this exposes only the values nt-chiptune-player's visualizer actually
derives a keycode/envelope from (ADR 0081 裁定 7) -- sweep, wave RAM and the
NR50/NR51 pan bits are deliberately left out (duty was appended later, Issue
#1933); the struct can grow append-only further if a use for them appears. `keyon` is not a raw register bit:
it is the fully-resolved "would this voice currently be audible" condition
(same gate Gb_Apu::run_until uses, plus the Square 1 sweep-silence and
Square/Wave out-of-range-frequency DC conditions Gb_Square::run / Gb_Wave::run
apply), recomputed from registers so it is correct even while
gme_mute_voice() has silenced the voice. */
/* Struct layout is frozen for ABI compatibility with the nt-chiptune-player
JNI bridge -- append new fields at the end only; never reorder, resize, or
remove existing fields. */
typedef struct gme_gbs_channel_state_t
{
	unsigned char  keyon;  /* non-zero if this voice is currently audible (see rationale above) */
	unsigned char  volume; /* raw volume/envelope register value. Voices 0-1 (Square 1/2) and 3 (Noise): 0-15 envelope. Voice 2 (Wave): 0-3 output-level code (0=mute,1=100%,2=50%,3=25%) -- NOT linear */
	unsigned short period; /* raw period-related register value. Voices 0-1 (Square) and 2 (Wave): 11-bit frequency register ((NRx4 & 7) << 8 | NRx3). Voice 3 (Noise): raw NR43 byte (divisor code in bits 0-2, shift in bits 4-7) */
	unsigned char  duty;   /* nt-chiptune-player fork addition (Issue #1933): raw duty setting, bits 7-6 of NR11 / NR21 (0 = 12.5%, 1 = 25%, 2 = 50%, 3 = 75%), 0-3. Voices 0-1 (Square) only; always 0 for voice 2 (Wave) and 3 (Noise), where it carries no meaning */
} gme_gbs_channel_state_t;

/* Fill *out with channel `index`'s current state (0 <= index < gme_voice_count(),
always 4 for GBS: Square 1, Square 2, Wave, Noise). Returns NULL on success.
Returns an error string if `me` is not a GBS emulator or `index` is out of
range; *out is left unmodified in that case.
Not thread-safe: call only from the same thread as gme_play(), and only
between gme_play() calls (not concurrently with one). */
BLARGG_EXPORT gme_err_t gme_gbs_channel_state( Music_Emu const*, int index, gme_gbs_channel_state_t* out );

/* nt-chiptune-player fork addition (Issue #599 / ADR 0081 裁定 7): set the
internal emulation-batch length, in milliseconds, of a GBS emulator. Same
mechanism/contract as gme_hes_set_observe_interval_ms / gme_nsf_set_observe_interval_ms
(Gbs_Emu is a Classic_Emu subclass, so this resizes the same Blip_Buffer batch
length). Valid range is 1..1000 ms; an error string is returned outside that
range or if `me` is not a GBS emulator. Call AFTER load and BEFORE
gme_start_track. Not calling it at all leaves the upstream default (50 ms)
untouched -- this API is strictly opt-in and changes nothing for callers that
ignore it.
Not thread-safe: call only from the same thread as gme_play(), and not
concurrently with one. */
BLARGG_EXPORT gme_err_t gme_gbs_set_observe_interval_ms( Music_Emu*, int msec );

/* nt-chiptune-player fork addition (Issue #1009 / ADR 0106 裁定 7): read-only
snapshot of channel `index`'s raw state. Unlike gme_gbs_channel_state, this
does NOT resolve a fully-computed `keyon` -- the caller (core) recomputes
keyon itself from the raw fields, since every input the formula needs is
already exposed here (ADR 0106 Context: `Ay_Emu` is a thin register/CPU
emulator with no upstream "is this voice audible" helper equivalent to
Gb_Apu::get_osc_state). Fields cover only what ADR 0106 裁定 5/6 actually
derive a keycode/volume/keyon from -- envelope waveform, phase and Ay_Cpu
state are deliberately left out; the struct can grow append-only later if a
use for them appears.
`clock_rate` is the emulator's *current* Classic_Emu clock rate (3546900 for
Spectrum, 2000000 once the CPC I/O-port heuristic in Ay_Emu::cpu_out_misc has
fired -- see ADR 0106 裁定 8) and is identical across all 4 indices; it is
exposed here because Classic_Emu::clock_rate() is protected and core has no
other way to learn which mode is active.
`beeper_toggle_count` is a monotonic (wrapping) count of `Ay_Emu::ay_cpu_out`
observing the beeper I/O port ($FE bit 4) toggle to a new value since the
current track started (reset in Ay_Emu::start_track_); it is meaningful only
for index 3 (Beeper) and is 0 for indices 0-2. Core resolves Beeper `keyon`
by comparing this value across two fill_snapshot() calls (ADR 0106 裁定 5) --
a monotonic counter survives gme_mute_voice() muting the beeper output
buffer, since Ay_Emu::ay_cpu_out still updates `last_beeper`/counts the
toggle regardless of whether `beeper_output` is NULL. */
/* Struct layout is frozen for ABI compatibility with the nt-chiptune-player
JNI bridge -- append new fields at the end only; never reorder, resize, or
remove existing fields. */
typedef struct gme_ay_channel_state_t
{
	unsigned char  tone_enabled;  /* index 0-2 only: non-zero if this voice's tone is enabled in the mixer register (regs[7] bit `index`, active-low inverted here so 1 = enabled). Always 0 for index 3 */
	unsigned char  noise_enabled; /* index 0-2 only: non-zero if this voice's noise is enabled in the mixer register (regs[7] bit `3+index`, inverted). Always 0 for index 3 */
	unsigned char  volume_reg;    /* index 0-2 only: raw volume/envelope register value (regs[8+index]) -- bit 4 = envelope-select, bits 0-3 = fixed level (0-15). Always 0 for index 3 */
	unsigned char  reserved0;     /* padding/reserved for future append-only growth; always 0 */
	unsigned short tone_period;   /* index 0-2 only: raw 12-bit tone period (regs[2*index+1]&0x0F)<<8 | regs[2*index]. Always 0 for index 3 */
	unsigned short noise_period;  /* index 0-2 only: raw 5-bit noise period shared by all 3 tone voices (regs[6]&0x1F). Always 0 for index 3 */
	long           clock_rate;    /* all indices: emulator's current clock rate in Hz (see rationale above) */
	unsigned int   beeper_toggle_count; /* index 3 only: monotonic beeper I/O-port toggle count since start_track (see rationale above). Always 0 for index 0-2 */
} gme_ay_channel_state_t;

/* Fill *out with channel `index`'s current state (0 <= index < gme_voice_count(),
always 4 for AY: Wave 1, Wave 2, Wave 3, Beeper). Returns NULL on success.
Returns an error string if `me` is not an AY emulator or `index` is out of
range; *out is left unmodified in that case.
Not thread-safe: call only from the same thread as gme_play(), and only
between gme_play() calls (not concurrently with one). */
BLARGG_EXPORT gme_err_t gme_ay_channel_state( Music_Emu const*, int index, gme_ay_channel_state_t* out );

/* nt-chiptune-player fork addition (Issue #1009 / ADR 0106 裁定 7): set the
internal emulation-batch length, in milliseconds, of an AY emulator. Same
mechanism/contract as gme_gbs_set_observe_interval_ms above (Ay_Emu is a
Classic_Emu subclass, so this resizes the same Blip_Buffer batch length).
Valid range is 1..1000 ms; an error string is returned outside that range or
if `me` is not an AY emulator. Call AFTER load and BEFORE gme_start_track.
Not calling it at all leaves the upstream default (50 ms) untouched -- this
API is strictly opt-in and changes nothing for callers that ignore it.
Not thread-safe: call only from the same thread as gme_play(), and not
concurrently with one. */
BLARGG_EXPORT gme_err_t gme_ay_set_observe_interval_ms( Music_Emu*, int msec );

/* nt-chiptune-player fork addition (Issue #1017; same rationale/ADR 0023 as
gme_gbs_channel_state above): read-only per-channel state snapshot for the SAP
(Atari 8-bit POKEY) emulator. Unlike the GBS/SPC struct (one fixed role per
voice), all 4 POKEY oscillators share one struct shape -- whether a voice is
currently a pure tone or one of the poly-noise modes is decided per-frame by
its own AUDC distortion bits (bits 5/6/7), not by voice index, so the caller
(nt-chiptune-player's keycode mapper, ADR 0107 裁定 6) must branch on `audc`
itself. `audctl` is the *shared* (chip-wide) AUDCTL register, duplicated into
every channel's struct rather than exposed via a separate API, because a
stereo SAP has two independent POKEY chips (voices 0-3 vs 4-7) that can hold
different AUDCTL values. `period` is the fully-decoded effective period in
CPU-clock units -- the same value Sap_Apu::calc_periods() computes internally
(base-clock selection, 1.79MHz fast mode, and the two-channel 16-bit join are
all folded in already) -- exposed so the visualizer's keycode formula matches
what actually sounds without duplicating that decode in core/. `keyon` is not
a raw register bit: it is the fully-resolved "would this voice currently be
audible" condition (same gate Sap_Apu::run_until() uses: non-zero volume, not
DAC mode, and not the pure-tone-bypass inaudible-frequency case), recomputed
from registers so it is correct even while gme_mute_voice() has silenced the
voice. */
/* Struct layout is frozen for ABI compatibility with the nt-chiptune-player
JNI bridge -- append new fields at the end only; never reorder, resize, or
remove existing fields. */
typedef struct gme_sap_channel_state_t
{
	unsigned char keyon;  /* non-zero if this voice is currently audible (see rationale above) */
	unsigned char audf;   /* raw AUDF register (period reload value, oscs[i].regs[0]) */
	unsigned char audc;   /* raw AUDC register (distortion/volume, oscs[i].regs[1]) */
	unsigned char audctl; /* raw shared AUDCTL register of this voice's POKEY chip (voices 0-3: first chip; 4-7 (stereo only): second chip) */
	unsigned int  period; /* fully-decoded effective period in CPU-clock units, same formula as Sap_Apu::calc_periods() */
	long          clock_rate; /* all indices: CPU clock the emulator runs at, Hz (1789772 if the file has the NTSC tag, else 1773447; Issue #2051) */
} gme_sap_channel_state_t;

/* Fill *out with channel `index`'s current state (0 <= index < gme_voice_count(),
4 for mono SAP or 8 for stereo SAP -- see the STEREO tag). Returns NULL on
success. Returns an error string if `me` is not a SAP emulator or `index` is
out of range; *out is left unmodified in that case.
Not thread-safe: call only from the same thread as gme_play(), and only
between gme_play() calls (not concurrently with one). */
BLARGG_EXPORT gme_err_t gme_sap_channel_state( Music_Emu const*, int index, gme_sap_channel_state_t* out );

/* nt-chiptune-player fork addition (Issue #1017 / ADR 0107 裁定 7): set the
internal emulation-batch length, in milliseconds, of a SAP emulator. Same
mechanism/contract as gme_gbs_set_observe_interval_ms (Sap_Emu is a
Classic_Emu subclass, so this resizes the same Blip_Buffer batch length).
Valid range is 1..1000 ms; an error string is returned outside that range or
if `me` is not a SAP emulator. Call AFTER load and BEFORE gme_start_track.
Not calling it at all leaves the upstream default (50 ms) untouched -- this
API is strictly opt-in and changes nothing for callers that ignore it.
Not thread-safe: call only from the same thread as gme_play(), and not
concurrently with one. */
BLARGG_EXPORT gme_err_t gme_sap_set_observe_interval_ms( Music_Emu*, int msec );


/******** Standalone APU (nt-chiptune-player fork addition) ********/

/* nt-chiptune-player fork addition (Issue #1946 / ADR 0152): drive one of the
fork's existing sound chips -- NES 2A03 (optionally with the FDS), Game Boy
DMG, or HuC6280 PSG -- directly from register writes, without a Music_Emu or
CPU (for register-log formats such as VGM). The chips are the same classes
Nsf_Emu / Gbs_Emu / Hes_Emu use (Nes_Apu + Nes_Fds_Apu, Gb_Apu, Hes_Apu), so
the sound matches those emulators. Additions only: no existing function or
structure changes. This comment is the normative contract of the eight entry
point kinds below (create, delete, reset, write, render, mute, DMC memory
image, channel state; channel state is one function per existing struct).

Threading: an instance is not thread-safe. Call every function for one
instance from one serialized domain (the same thread as gme_apu_render, never
concurrently with it). Distinct instances are independent (two of the same
type can coexist, e.g. a "dual chip" log). No function throws. */

typedef struct gme_apu_t gme_apu_t;

/* Chip types for gme_apu_new() */
enum { gme_apu_nes = 1, gme_apu_gb = 2, gme_apu_huc6280 = 3 };

/* Flags for gme_apu_new(): gme_apu_flag_fds adds the Famicom Disk System
sound (gme_apu_nes only). Whether the FDS exists is decided here only. */
enum { gme_apu_flag_fds = 1 };

/* Create a chip. clock_rate is the chip's input clock in Hz (NES: CPU clock,
e.g. 1789772; Game Boy: 4194304; HuC6280: PSG clock, e.g. 3579545 -- the
doubling Hes_Apu needs is done here). sample_rate is the output rate in Hz
(8000..96000). Requires 4 * sample_rate <= clock_rate <= 20000000 (HuC6280:
<= 10000000). On success sets *out and returns NULL. Returns an error string
(and sets *out to NULL) for an invalid type or flags, an out-of-range clock or
sample rate, a type not built into this library (USE_GME_NSF / USE_GME_GBS /
USE_GME_HES off), or allocation failure. The initial state is what
gme_apu_reset() produces. Volume and treble/bass equalization are the
defaults of the matching emulator (see NTCP-MODIFICATIONS.md). The NES
frame counter runs at NTSC timing. */
BLARGG_EXPORT gme_err_t gme_apu_new( int type, int flags, long clock_rate, long sample_rate, gme_apu_t** out );

/* Destroy a chip created by gme_apu_new(). NULL is ignored. */
BLARGG_EXPORT void gme_apu_delete( gme_apu_t* );

/* Return to the state right after gme_apu_new(): the chip registers, its
pending output samples and internal buffers, and the NES DMC memory image
(zeroed) are reset, so the following gme_apu_render() output is bit-exact with
that of a freshly created chip. Mutes set with gme_apu_mute_voice() are kept.
After the chip's own reset, the registers are brought to what the matching
emulator's start_track writes: NES = $4015 = $0F and $4017 = $00 (then the FDS
reset), Game Boy = the 48 bytes Gbs_Emu writes to $FF10-$FF3F (power on,
NR50 = $77, NR51 = $F3, wave RAM), HuC6280 = nothing more. */
BLARGG_EXPORT void gme_apu_reset( gme_apu_t* );

/* Write `data` (low 8 bits) to the chip address `addr`. The write takes effect
at the point where the previous gme_apu_render() ended (time 0 of the next
one). Accepted addresses: NES $4000-$4017 except $4014 and $4016; FDS (only
with gme_apu_flag_fds) $4040-$4092; Game Boy $FF10-$FF3F; HuC6280
$0800-$0809. Any other address is ignored (including $4023 and $4093-$409E,
which the fork's FDS does not handle). */
BLARGG_EXPORT void gme_apu_write( gme_apu_t*, unsigned addr, int data );

/* Write exactly `frames` stereo frames (16-bit, interleaved L/R) to `out`.
NES output is mono and is written to both sides. Never allocates, locks or
throws. The output depends only on the writes and on the total number of
frames rendered before each write, not on how rendering is split into calls;
a request longer than the internal Blip_Buffer is split internally. */
BLARGG_EXPORT void gme_apu_render( gme_apu_t*, short* out, int frames );

/* Mute (mute != 0) or unmute voice `index`. Voices: NES 0-4 = Square 1,
Square 2, Triangle, Noise, DMC, and 5 = FDS (only with gme_apu_flag_fds);
Game Boy 0-3 = Square 1, Square 2, Wave, Noise; HuC6280 0-5. A muted voice is
still emulated into a discarded buffer (never NULL), so gme_apu_*_channel_state
and the sequence are unaffected by muting. Returns an error string for an
out-of-range index (nothing changes), NULL on success. */
BLARGG_EXPORT gme_err_t gme_apu_mute_voice( gme_apu_t*, int index, int mute );

/* Copy `size` bytes from `data` into the NES DMC memory image (64 KiB, the
addresses the DMC reads) at `addr`. Bytes beyond $FFFF are dropped; size <= 0
or addr > $FFFF does nothing; ignored for non-NES chips. */
BLARGG_EXPORT void gme_apu_write_memory( gme_apu_t*, unsigned addr, void const* data, long size );

/* Fill *out with voice `index`'s state, using the existing per-format structs
unchanged (filled by the same get_osc_state() as gme_nsf_channel_state /
gme_gbs_channel_state / gme_hes_channel_state). NES index 5 is the FDS.
Returns NULL on success; returns an error string, leaving *out unmodified, if
the chip is of another type or `index` is out of range. */
BLARGG_EXPORT gme_err_t gme_apu_nes_channel_state( gme_apu_t const*, int index, gme_nsf_channel_state_t* out );
BLARGG_EXPORT gme_err_t gme_apu_gb_channel_state( gme_apu_t const*, int index, gme_gbs_channel_state_t* out );
BLARGG_EXPORT gme_err_t gme_apu_huc6280_channel_state( gme_apu_t const*, int index, gme_hes_channel_state_t* out );

/* Disable/Enable echo effect for SPC files */
/* Available since 0.6.4 */
BLARGG_EXPORT void gme_disable_echo( Music_Emu*, int disable );

/* Frequency equalizer parameters (see gme.txt) */
/* Implementers: If modified, also adjust Music_Emu::make_equalizer as needed */
typedef struct gme_equalizer_t
{
	double treble; /* -50.0 = muffled, 0 = flat, +5.0 = extra-crisp */
	double bass;   /* 1 = full bass, 90 = average, 16000 = almost no bass */

	double d2,d3,d4,d5,d6,d7,d8,d9; /* reserved */
} gme_equalizer_t;

/* Get current frequency equalizater parameters */
BLARGG_EXPORT void gme_equalizer( Music_Emu const*, gme_equalizer_t* out );

/* Change frequency equalizer parameters */
BLARGG_EXPORT void gme_set_equalizer( Music_Emu*, gme_equalizer_t const* eq );

/* Enables/disables most accurate sound emulation options */
BLARGG_EXPORT void gme_enable_accuracy( Music_Emu*, int enabled );


/******** Game music types ********/

/* Music file type identifier. Can also hold NULL. */
typedef const struct gme_type_t_* gme_type_t;

/* Emulator type constants for each supported file type */
extern BLARGG_EXPORT const gme_type_t
	gme_ay_type,
	gme_gbs_type,
	gme_gym_type,
	gme_hes_type,
	gme_kss_type,
	gme_nsf_type,
	gme_nsfe_type,
	gme_sap_type,
	gme_spc_type,
	gme_vgm_type,
	gme_vgz_type;

/* Type of this emulator */
BLARGG_EXPORT gme_type_t gme_type( Music_Emu const* );

/* Pointer to array of all music types, with NULL entry at end. Allows a player linked
to this library to support new music types without having to be updated. */
BLARGG_EXPORT gme_type_t const* gme_type_list( void );

/* Name of game system for this music file type */
BLARGG_EXPORT const char* gme_type_system( gme_type_t );

/* True if this music file type supports multiple tracks */
BLARGG_EXPORT int gme_type_multitrack( gme_type_t );

/* whether the pcm output retrieved by gme_play() will have all 8 voices rendered to their
 * individual stereo channel or (if false) these voices get mixed into one single stereo channel
 * @since 0.6.3 */
BLARGG_EXPORT int gme_multi_channel( Music_Emu const* );

/******** Advanced file loading ********/

/* Error returned if file type is not supported */
extern BLARGG_EXPORT const char* const gme_wrong_file_type;

/* Same as gme_open_file(), but uses file data already in memory. Makes copy of data.
 * The resulting Music_Emu object will be set to single channel mode. */
BLARGG_EXPORT gme_err_t gme_open_data( void const* data, long size, Music_Emu** out, int sample_rate );

/* Determine likely game music type based on first four bytes of file. Returns
string containing proper file suffix (i.e. "NSF", "SPC", etc.) or "" if
file header is not recognized. */
BLARGG_EXPORT const char* gme_identify_header( void const* header );

/* Get corresponding music type for file path or extension passed in. */
BLARGG_EXPORT gme_type_t gme_identify_extension( const char path_or_extension [] );

/**
 * Get typical file extension for a given music type.  This is not a replacement
 * for a file content identification library (but see gme_identify_header).
 *
 * @since 0.6.3
 */
BLARGG_EXPORT const char* gme_type_extension( gme_type_t music_type );

/* Determine file type based on file's extension or header (if extension isn't recognized).
Sets *type_out to type, or 0 if unrecognized or error. */
BLARGG_EXPORT gme_err_t gme_identify_file( const char path [], gme_type_t* type_out );

/* Create new emulator and set sample rate. Returns NULL if out of memory. If you only need
track information, pass gme_info_only for sample_rate. */
BLARGG_EXPORT Music_Emu* gme_new_emu( gme_type_t, int sample_rate );

/* Create new multichannel emulator and set sample rate. Returns NULL if out of memory.
 * If you only need track information, pass gme_info_only for sample_rate.
 * (see gme_multi_channel for more information on multichannel support)
 * @since 0.6.3
 */
BLARGG_EXPORT Music_Emu* gme_new_emu_multi_channel( gme_type_t, int sample_rate );

/* Load music file into emulator */
BLARGG_EXPORT gme_err_t gme_load_file( Music_Emu*, const char path [] );

/* Load music file from memory into emulator. Makes a copy of data passed. */
BLARGG_EXPORT gme_err_t gme_load_data( Music_Emu*, void const* data, long size );

/* Load multiple single-track music files from memory into emulator.
 * @since 0.6.4
 */
BLARGG_EXPORT gme_err_t gme_load_tracks( Music_Emu* me,
                                         void const* data, long* sizes, int count );

/* Return the fixed track count of an emu file type
 * @since 0.6.4
 */
BLARGG_EXPORT int gme_fixed_track_count( gme_type_t );

/* Load music file using custom data reader function that will be called to
read file data. Most emulators load the entire file in one read call. */
typedef gme_err_t (*gme_reader_t)( void* your_data, void* out, int count );
BLARGG_EXPORT gme_err_t gme_load_custom( Music_Emu*, gme_reader_t, long file_size, void* your_data );

/* Load m3u playlist file from memory (must be done after loading music) */
BLARGG_EXPORT gme_err_t gme_load_m3u_data( Music_Emu*, void const* data, long size );


/******** User data ********/

/* Set/get pointer to data you want to associate with this emulator.
You can use this for whatever you want. */
BLARGG_EXPORT void  gme_set_user_data( Music_Emu*, void* new_user_data );
BLARGG_EXPORT void* gme_user_data( Music_Emu const* );

/* Register cleanup function to be called when deleting emulator, or NULL to
clear it. Passes user_data to cleanup function. */
typedef void (*gme_user_cleanup_t)( void* user_data );
BLARGG_EXPORT void gme_set_user_cleanup( Music_Emu*, gme_user_cleanup_t func );


#ifdef __cplusplus
	}
#endif

#endif
