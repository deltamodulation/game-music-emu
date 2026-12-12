// Turbo Grafx 16 (PC Engine) PSG sound chip emulator

// Game_Music_Emu https://bitbucket.org/mpyne/game-music-emu/
// Modified 2026-08-17, 2026-08-19, 2026-12-04, 2026-12-12, 2026-12-13 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md
#ifndef HES_APU_H
#define HES_APU_H

#include "blargg_common.h"
#include "Blip_Buffer.h"
#include "gme.h" // nt-chiptune-player fork addition: gme_hes_channel_state_t

struct Hes_Osc
{
	unsigned char wave [32];
	short volume [2];
	int last_amp [2];
	int delay;
	int period;
	unsigned char noise;
	unsigned char phase;
	unsigned char balance;
	unsigned char dac;
	blip_time_t last_time;
	// nt-chiptune-player fork addition (Issue #2391): bookkeeping for the live note (see
	// Hes_Apu::live_set). Placed before `outputs` so Hes_Apu::reset() zeroes it.
	// note_on = the voice sounded after its last balance_changed() (enabled and a non-zero
	// gain: the same test as the visualization's keyon); note_max = the largest channel
	// volume (control bits 4-0) seen during the current / last note; bal_snap = the global
	// balance used the last time this voice's gain was computed.
	unsigned char note_on;
	unsigned char note_max;
	int bal_snap;
	// nt-chiptune-player fork addition (Issue #2519): more bookkeeping for the live note's
	// rests, also zeroed by reset(). song_max = the largest channel volume of any note since
	// the reset (V6); note_dda = DDA mode (control bit 6) was on during the current / last note
	// (D1); pan_keep / snap_keep = the last non-zero `balance` / `bal_snap` (P3; reset() sets
	// both to 0xFF, the reset value of the pan and of the global balance).
	unsigned char song_max;
	unsigned char note_dda;
	unsigned char pan_keep;
	int snap_keep;

	Blip_Buffer* outputs [2];
	Blip_Buffer* chans [3];
	unsigned noise_lfsr;
	unsigned char control;

	static const unsigned int amp_range = 0x8000;
	typedef Blip_Synth<blip_med_quality,1> synth_t;

	void run_until( synth_t& synth, blip_time_t );
};

class Hes_Apu {
public:
	void treble_eq( blip_eq_t const& );
	void volume( double );

	static const int osc_count = 6;
	void osc_output( int index, Blip_Buffer* center, Blip_Buffer* left, Blip_Buffer* right );

	void reset();

	static const unsigned int start_addr = 0x0800;
	static const unsigned int end_addr   = 0x0809;
	void write_data( blip_time_t, int addr, int data );

	void end_frame( blip_time_t );

	// nt-chiptune-player fork addition: read-only snapshot of oscillator `index`'s
	// current raw state, for visualization (see gme_hes_channel_state in gme.h).
	void get_osc_state( int index, gme_hes_channel_state_t* out ) const;

	// nt-chiptune-player fork addition (Issue #2391 / ADR 0161): live note for the play mode.
	// Voice `index` (-1 = none) is played by hand: its own oscillator keeps running exactly
	// as before but into `sink` (a buffer nothing reads) instead of the real output, and an
	// extra oscillator plays `period` (12-bit; 0 = silent) with the song voice's wave memory,
	// pan and volume. See NTCP-MODIFICATIONS.md.
	void live_sink( Blip_Buffer* );
	int  live_channel() const { return live_ch; }
	// Call between frames (the oscillators' time is 0 then). c/l/r = the voice's real
	// (unmuted) output buffers.
	void live_set( int index, int period, Blip_Buffer* c, Blip_Buffer* l, Blip_Buffer* r );
	void live_output( Blip_Buffer* c, Blip_Buffer* l, Blip_Buffer* r );
	// nt-chiptune-player fork addition (Issue #2519 / ADR 0161): true when no voice sounds (the
	// visualization's keyon of all six is false; Issue #2529: a voice in DDA mode does not count),
	// and the switch Hes_Emu sets once every voice has rested for 3 seconds. A key press made
	// while it is on (Issue #2529: decided at the press, kept until the key is released) makes a
	// rest of the live note take the largest wave-mode volume the voice has played since the reset
	// instead of the largest of its last note. Call between frames.
	bool all_resting() const;
	void live_long_rest( bool on ) { long_rest = on; }

public:
	Hes_Apu();
private:
	Hes_Osc oscs [osc_count];
	int latch;
	int balance;
	Hes_Osc::synth_t synth;

	void balance_changed( Hes_Osc& );
	void recalc_chans();

	// nt-chiptune-player fork addition (Issue #2391): live note state
	Hes_Osc live_osc;     // the hand-played oscillator (always wave mode when running)
	int live_ch;          // voice being played by hand, -1 = none
	int live_period;      // its period, 0 = silent
	unsigned sink_mask;   // voices whose output goes to `sink`: the live voice and voices
	                      // waiting for their next note after the live note moved away
	Blip_Buffer* sink;
	bool long_rest;       // Issue #2519: see live_long_rest()
	bool live_v6;         // Issue #2529: long_rest at the last key press (live_set with a period)

	void write_data_( blip_time_t, int addr, int data );
	void route_outputs( Hes_Osc& );
	void note_changed( Hes_Osc& );
	void live_refresh();
	void live_stop();
};

inline void Hes_Apu::volume( double v ) { synth.volume( 1.8 / osc_count / Hes_Osc::amp_range * v ); }

inline void Hes_Apu::treble_eq( blip_eq_t const& eq ) { synth.treble_eq( eq ); }

#endif
