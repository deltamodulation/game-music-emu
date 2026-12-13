// Sunsoft FME-7 sound emulator

// Game_Music_Emu https://bitbucket.org/mpyne/game-music-emu/
// Modified 2026-09-12 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md
// Modified 2026-12-08 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md
// Modified 2026-12-12 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md
// Modified 2026-12-13 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md
#ifndef NES_FME7_APU_H
#define NES_FME7_APU_H

#include "blargg_common.h"
#include "Blip_Buffer.h"
#include "gme.h" // nt-chiptune-player fork addition: gme_nsf_channel_state_t
#include <string.h> // nt-chiptune-player fork addition (Issue #2454): memset in the constructor

struct fme7_apu_state_t
{
	static const unsigned int reg_count = 14;
	uint8_t regs [reg_count];
	uint8_t phases [3]; // 0 or 1
	uint8_t latch;
	uint16_t delays [3]; // a, b, c
};

class Nes_Fme7_Apu : private fme7_apu_state_t {
public:
	// See Nes_Apu.h for reference
	void reset();
	void volume( double );
	void treble_eq( blip_eq_t const& );
	void output( Blip_Buffer* );
	static const int osc_count = 3;
	void osc_output( int index, Blip_Buffer* );
	void end_frame( blip_time_t );
	void save_state( fme7_apu_state_t* ) const;

	// nt-chiptune-player fork addition: read-only snapshot of oscillator `index`'s
	// current raw state, for visualization (see gme_nsf_channel_state in gme.h).
	void get_osc_state( int index, struct gme_nsf_channel_state_t* out ) const;
	void load_state( fme7_apu_state_t const& );

	// nt-chiptune-player fork addition (Issue #2454 / ADR 0161): live note for the play mode,
	// the S5B counterpart of Nes_Apu::live_set. Tone `index` (0-2; -1 = none) is played by hand:
	// its own channel keeps running exactly as before but into `sink` (a buffer nothing reads)
	// instead of its output, and an extra tone plays `period` (the 12-bit tone period, the unit of
	// get_osc_state's `period`; 0 = silent) into `out` (the channel's real, unmuted output).
	// See NTCP-MODIFICATIONS.md.
	void live_sink( Blip_Buffer* b ) { sink = b; }
	int  live_channel() const { return live_ch; }
	// Call between frames.
	void live_set( int index, int period, Blip_Buffer* out );
	void live_output( Blip_Buffer* out );
	// nt-chiptune-player fork addition (Issue #2519 / ADR 0161): set by Nsf_Emu once every voice
	// of the song (all chips) has rested for 3 seconds, cleared when one sounds: a rest of the
	// live note then takes the largest volume of a note not in envelope mode since the reset instead of the largest of its last
	// note. Issue #2529: only for a key pressed while it is on (decided at the press, kept until the
	// key is released). Call between frames.
	void live_long_rest( bool on ) { long_rest = on; }

	// Mask and addresses of registers
	static const unsigned int addr_mask = 0xE000;
	static const unsigned int data_addr = 0xE000;
	static const unsigned int latch_addr = 0xC000;

	// (addr & addr_mask) == latch_addr
	void write_latch( int );

	// (addr & addr_mask) == data_addr
	void write_data( blip_time_t, int data );

public:
	Nes_Fme7_Apu();
	BLARGG_DISABLE_NOTHROW
private:
	// noncopyable
	Nes_Fme7_Apu( const Nes_Fme7_Apu& );
	Nes_Fme7_Apu& operator = ( const Nes_Fme7_Apu& );

	static unsigned char const amp_table [16];

	struct {
		Blip_Buffer* output;
		int last_amp;
	} oscs [osc_count];
	blip_time_t last_time;

	static const unsigned int amp_range = 192; // can be any value; this gives best error/quality tradeoff
	Blip_Synth<blip_good_quality,1> synth;

	void run_until( blip_time_t );
	// nt-chiptune-player (Issue #2454): the body of run_until()'s loop for one tone, so that the
	// live tone runs the same code (same arithmetic as upstream).
	void run_tone( Blip_Buffer*, int volume, unsigned period, int& last_amp, uint8_t& phase,
			uint16_t& delay, blip_time_t end_time );

	// nt-chiptune-player fork addition (Issue #2454): live note state (see live_set).
	int live_ch;            // tone played by hand, -1 = none
	int live_period;        // its 12-bit period, 0 = silent
	int live_vol;           // its volume (amp_table index), set by live_refresh
	Blip_Buffer* live_out;  // the live tone's output
	int live_last_amp;      // the live tone's phase, delay and level, as phases [] / delays [] /
	uint8_t live_phase;     // oscs [].last_amp are for the song's tones
	uint16_t live_delay;
	unsigned sink_mask;     // tones whose output goes to `sink`: the live one and those waiting
	                        // for their next note after the live note moved away
	Blip_Buffer* sink;
	Blip_Buffer* outs [osc_count]; // the outputs osc_output() was given
	// Per tone: the visualization's keyon as last seen (`on`) and the largest volume of the
	// current / last note (`max`; 0 until the song sounds the tone). Issue #2519: the largest
	// volume since reset of the notes not in envelope mode (`song_max`).
	struct live_note_t { bool on; unsigned char max; unsigned char song_max; };
	live_note_t notes [osc_count];
	bool long_rest;         // Issue #2519: see live_long_rest()
	bool live_v6;           // Issue #2529: long_rest at the last key press (live_set with a period)

	bool osc_sounding( int index ) const;
	void notes_changed();
	void route_output( int index );
	void live_refresh();
	void live_stop();
	void live_clear();
};

inline void Nes_Fme7_Apu::volume( double v )
{
	synth.volume( 0.38 / amp_range * v ); // to do: fine-tune
}

inline void Nes_Fme7_Apu::treble_eq( blip_eq_t const& eq )
{
	synth.treble_eq( eq );
}

inline void Nes_Fme7_Apu::osc_output( int i, Blip_Buffer* buf )
{
	assert( (unsigned) i < osc_count );
	// nt-chiptune-player fork addition (Issue #2454): remember the output, and keep a tone
	// whose output the live note took away on the sink (route_output).
	outs [i] = buf;
	route_output( i );
}

inline void Nes_Fme7_Apu::route_output( int i )
{
	Blip_Buffer* buf = outs [i];
	if ( buf && (sink_mask >> i & 1) )
		buf = sink;
	oscs [i].output = buf;
}

inline void Nes_Fme7_Apu::output( Blip_Buffer* buf )
{
	for ( int i = 0; i < osc_count; i++ )
		osc_output( i, buf );
}

inline Nes_Fme7_Apu::Nes_Fme7_Apu()
{
	// nt-chiptune-player fork addition (Issue #2454): no live note; set before output() below,
	// which routes through sink_mask. live_clear() sets every field of the live tone, so nothing
	// of it is ever read uninitialized.
	live_ch = -1;
	live_period = 0;
	sink_mask = 0;
	sink = NULL;
	live_clear();
	memset( notes, 0, sizeof notes );
	// nt-chiptune-player fork addition (Issue #2529): set here as well as in reset(), so the rest
	// bookkeeping of the live note never depends on reset() alone to be defined.
	long_rest = false;
	live_v6 = false;

	output( NULL );
	volume( 1.0 );
	reset();
}

inline void Nes_Fme7_Apu::write_latch( int data ) { latch = data; }

inline void Nes_Fme7_Apu::write_data( blip_time_t time, int data )
{
	if ( (unsigned) latch >= reg_count )
	{
		#ifdef debug_printf
			debug_printf( "FME7 write to %02X (past end of sound registers)\n", (int) latch );
		#endif
		return;
	}

	run_until( time );
	regs [latch] = data;
	notes_changed(); // nt-chiptune-player fork addition (Issue #2454)
}

inline void Nes_Fme7_Apu::end_frame( blip_time_t time )
{
	if ( time > last_time )
		run_until( time );

	assert( last_time >= time );
	last_time -= time;
}

inline void Nes_Fme7_Apu::save_state( fme7_apu_state_t* out ) const
{
	*out = *this;
}

inline void Nes_Fme7_Apu::load_state( fme7_apu_state_t const& in )
{
	reset();
	fme7_apu_state_t* state = this;
	*state = in;
}

#endif
