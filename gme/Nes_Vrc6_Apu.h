// Konami VRC6 sound chip emulator

// Nes_Snd_Emu 0.1.8
// Modified 2026-09-12 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md
// Modified 2026-12-08 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md
// Modified 2026-12-12 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md
// Modified 2026-12-13 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md
#ifndef NES_VRC6_APU_H
#define NES_VRC6_APU_H

#include "blargg_common.h"
#include "Blip_Buffer.h"
#include "gme.h" // nt-chiptune-player fork addition: gme_nsf_channel_state_t

struct vrc6_apu_state_t;

class Nes_Vrc6_Apu {
public:
	// See Nes_Apu.h for reference
	void reset();
	void volume( double );
	void treble_eq( blip_eq_t const& );
	void output( Blip_Buffer* );
	enum { osc_count = 3 };
	void osc_output( int index, Blip_Buffer* );
	void end_frame( blip_time_t );
	void save_state( vrc6_apu_state_t* ) const;
	void load_state( vrc6_apu_state_t const& );

	// Oscillator 0 write-only registers are at $9000-$9002
	// Oscillator 1 write-only registers are at $A000-$A002
	// Oscillator 2 write-only registers are at $B000-$B002
	enum { reg_count = 3 };
	enum { base_addr = 0x9000 };
	enum { addr_step = 0x1000 };
	void write_osc( blip_time_t, int osc, int reg, int data );

	// nt-chiptune-player fork addition: read-only snapshot of oscillator `index`'s
	// current raw state, for visualization (see gme_nsf_channel_state in gme.h).
	void get_osc_state( int index, gme_nsf_channel_state_t* out ) const;

	// nt-chiptune-player fork addition (Issue #2453 / ADR 0161): live note for the play mode,
	// the VRC6 counterpart of Nes_Apu::live_set. Oscillator `index` (0, 1 = squares, 2 = saw;
	// -1 = none) is played by hand: its own oscillator keeps running exactly as before but into
	// `sink` (a buffer nothing reads) instead of its output, and an extra oscillator of the same
	// kind plays `period` (the register value + 1, the unit of get_osc_state's `period`;
	// 0 = silent) into `out` (the oscillator's real, unmuted output). See NTCP-MODIFICATIONS.md.
	void live_sink( Blip_Buffer* b ) { sink = b; }
	int  live_channel() const { return live_ch; }
	// Call between frames (the oscillators' time is 0 then).
	void live_set( int index, int period, Blip_Buffer* out );
	void live_output( Blip_Buffer* out );
	// nt-chiptune-player fork addition (Issue #2519 / ADR 0161): set by Nsf_Emu once every voice
	// of the song (all chips) has rested for 3 seconds, cleared when one sounds: a rest of the
	// live note then takes the largest volume (squares) or accumulator rate (saw) since the reset instead of the largest of its last
	// note. Issue #2529: only for a key pressed while it is on (decided at the press, kept until the
	// key is released). Call between frames.
	void live_long_rest( bool on ) { long_rest = on; }

public:
	Nes_Vrc6_Apu();
	BLARGG_DISABLE_NOTHROW
private:
	// noncopyable
	Nes_Vrc6_Apu( const Nes_Vrc6_Apu& );
	Nes_Vrc6_Apu& operator = ( const Nes_Vrc6_Apu& );

	struct Vrc6_Osc
	{
		uint8_t regs [3];
		Blip_Buffer* output;
		int delay;
		int last_amp;
		int phase;
		int amp; // only used by saw

		int period() const
		{
			return (regs [2] & 0x0F) * 0x100L + regs [1] + 1;
		}
	};

	Vrc6_Osc oscs [osc_count];
	blip_time_t last_time;

	Blip_Synth<blip_med_quality,1> saw_synth;
	Blip_Synth<blip_good_quality,1> square_synth;

	void run_until( blip_time_t );
	void run_square( Vrc6_Osc& osc, blip_time_t );
	void run_saw( Vrc6_Osc& osc, blip_time_t ); // nt-chiptune-player: oscillator as a parameter (Issue #2453)

	// nt-chiptune-player fork addition (Issue #2453): live note state (see live_set).
	Vrc6_Osc live_osc;      // plays the live note of the square or saw `live_ch`
	int live_ch;            // oscillator played by hand, -1 = none
	int live_period;        // its period (register value + 1), 0 = silent
	unsigned sink_mask;     // oscillators whose output goes to `sink`: the live one and those
	                        // waiting for their next note after the live note moved away
	Blip_Buffer* sink;
	Blip_Buffer* outs [osc_count]; // the outputs osc_output() was given
	// Per oscillator: the visualization's keyon as last seen (`on`), the largest volume
	// (squares) or accumulator rate (saw) of the current / last note (`max`) and $x000 at the
	// last moment it sounded (`reg0`). Both are 0 until the song sounds the oscillator. Issue
	// #2519: the largest `max` of all its notes since reset (`song_max`).
	struct live_note_t { bool on; unsigned char max; unsigned char reg0; unsigned char song_max; };
	live_note_t notes [osc_count];
	bool long_rest;         // Issue #2519: see live_long_rest()
	bool live_v6;           // Issue #2529: long_rest at the last key press (live_set with a period)

	bool osc_sounding( int index ) const;
	void notes_changed();
	void route_output( int index );
	void live_refresh();
	void live_stop();
	void live_clear_osc();
	void offset_level( int index, int delta, Blip_Buffer* ); // with the synth of oscillator `index`
};

struct vrc6_apu_state_t
{
	uint8_t regs [3] [3];
	uint8_t saw_amp;
	uint16_t delays [3];
	uint8_t phases [3];
	uint8_t unused;
};

inline void Nes_Vrc6_Apu::osc_output( int i, Blip_Buffer* buf )
{
	assert( (unsigned) i < osc_count );
	// nt-chiptune-player fork addition (Issue #2453): remember the output, and keep an
	// oscillator whose output the live note took away on the sink (route_output).
	outs [i] = buf;
	route_output( i );
}

inline void Nes_Vrc6_Apu::route_output( int i )
{
	Blip_Buffer* buf = outs [i];
	if ( buf && (sink_mask >> i & 1) )
		buf = sink;
	oscs [i].output = buf;
}

inline void Nes_Vrc6_Apu::volume( double v )
{
	double const factor = 0.0967 * 2;
	saw_synth.volume( factor / 31 * v );
	square_synth.volume( factor * 0.5 / 15 * v );
}

inline void Nes_Vrc6_Apu::treble_eq( blip_eq_t const& eq )
{
	saw_synth.treble_eq( eq );
	square_synth.treble_eq( eq );
}

#endif
