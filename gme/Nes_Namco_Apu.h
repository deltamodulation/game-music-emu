// Namco 106 sound chip emulator

// Nes_Snd_Emu 0.1.8
// Modified 2026-09-12 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md
// Modified 2026-12-08 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md
// Modified 2026-12-12 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md
// Modified 2026-12-13 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md
#ifndef NES_NAMCO_APU_H
#define NES_NAMCO_APU_H

#include "blargg_common.h"
#include "Blip_Buffer.h"
#include "gme.h" // nt-chiptune-player fork addition: gme_nsf_channel_state_t

struct namco_state_t;

class Nes_Namco_Apu {
public:
	// See Nes_Apu.h for reference.
	void volume( double );
	void treble_eq( const blip_eq_t& );
	void output( Blip_Buffer* );
	static const int osc_count = 8;
	void osc_output( int index, Blip_Buffer* );
	void reset();
	void end_frame( blip_time_t );

	// Read/write data register is at 0x4800
	static const unsigned int data_reg_addr = 0x4800;
	void write_data( blip_time_t, int );
	int read_data();

	// Write-only address register is at 0xF800
	static const unsigned int addr_reg_addr = 0xF800;
	void write_addr( int );

	// to do: implement save/restore
	void save_state( namco_state_t* out ) const;

	// nt-chiptune-player fork addition: read-only snapshot of oscillator `index`'s
	// current raw state, for visualization (see gme_nsf_channel_state in gme.h).
	// Issue #572: enabled/channel_vol/period are all decoded directly from the
	// shared 0x80-byte register file (register $7F bits 4-6 gate active-channel
	// count, per-channel volume/frequency/wave-size registers) -- see the
	// comment on get_osc_state's definition.
	void get_osc_state( int index, struct gme_nsf_channel_state_t* out ) const;
	void load_state( namco_state_t const& );

	// nt-chiptune-player fork addition (Issue #2457 / ADR 0161): live note for the play mode,
	// the N163 counterpart of Nes_Apu::live_set. Channel `index` (0-7; -1 = none) is played by
	// hand: the song's channel keeps running exactly as before but into `sink` (a buffer nothing
	// reads) instead of its output, and a second oscillator plays `period` (the normalized period
	// N of get_osc_state, hz = clock/(N+1); 0 = silent) into `out` (the real, unmuted output). The
	// period goes back to an 18-bit frequency with the channel count and wave length of the moment,
	// on every synthesis. The second oscillator has its own position, but only reads the song's
	// wave length, wave place, volume and wave RAM; it never writes them, and is not counted as an
	// active channel. See NTCP-MODIFICATIONS.md.
	void live_sink( Blip_Buffer* b ) { sink = b; }
	int  live_channel() const { return live_ch; }
	// Call between frames (the oscillators' time is 0 then).
	void live_set( int index, int period, Blip_Buffer* out );
	void live_output( Blip_Buffer* out );
	// nt-chiptune-player fork addition (Issue #2519 / ADR 0161): set by Nsf_Emu once every voice
	// of the song (all chips) has rested for 3 seconds, cleared when one sounds: a rest of the
	// live note then takes the largest volume since the reset instead of the largest of its last
	// note. Issue #2529: only for a key pressed while it is on (decided at the press, kept until the
	// key is released). Call between frames.
	void live_long_rest( bool on ) { long_rest = on; }

public:
	Nes_Namco_Apu();
	BLARGG_DISABLE_NOTHROW
private:
	// noncopyable
	Nes_Namco_Apu( const Nes_Namco_Apu& );
	Nes_Namco_Apu& operator = ( const Nes_Namco_Apu& );

	struct Namco_Osc {
		int32_t delay;
		Blip_Buffer* output;
		short last_amp;
		short wave_pos;
	};

	Namco_Osc oscs [osc_count];

	blip_time_t last_time;
	int addr_reg;

	static const int reg_count = 0x80;
	uint8_t reg [reg_count];
	Blip_Synth<blip_good_quality,15> synth;

	uint8_t& access();
	void run_until( blip_time_t );

	// nt-chiptune-player fork addition (Issue #2457): live note state (see live_set).
	Namco_Osc live_osc;            // the second oscillator; its output is the live note's buffer
	int live_ch;                   // the channel played by hand, -1 = none
	int live_period;               // its normalized period N, 0 = silent
	unsigned sink_mask;            // bit i: channel i goes to `sink` (while played by hand, and
	                               // after that until its next note, see notes_changed)
	Blip_Buffer* sink;
	Blip_Buffer* outs [osc_count]; // the outputs osc_output() gave
	struct live_note_t { bool on; unsigned char max; unsigned char song_max; };
	live_note_t notes [osc_count]; // keyon now, the largest volume of its last note, and (Issue
	                               // #2519) the largest volume of its notes since reset
	bool long_rest;                // Issue #2519: see live_long_rest()
	bool live_v6;                  // Issue #2529: long_rest at the last key press (live_set with a period)
	bool osc_sounding( int index ) const;
	void route_output( int i ) { oscs [i].output = (outs [i] && (sink_mask >> i & 1)) ? sink : outs [i]; }
	void notes_changed();
	void run_live( blip_time_t );
	void live_stop();
	void live_clear();
};
/*
struct namco_state_t
{
	uint8_t regs [0x80];
	uint8_t addr;
	uint8_t unused;
	uint8_t positions [8];
	uint32_t delays [8];
};
*/

inline uint8_t& Nes_Namco_Apu::access()
{
	int addr = addr_reg & 0x7F;
	if ( addr_reg & 0x80 )
		addr_reg = (addr + 1) | 0x80;
	return reg [addr];
}

inline void Nes_Namco_Apu::volume( double v ) { synth.volume( 0.10 / osc_count * v ); }

inline void Nes_Namco_Apu::treble_eq( const blip_eq_t& eq ) { synth.treble_eq( eq ); }

inline void Nes_Namco_Apu::write_addr( int v ) { addr_reg = v; }

inline int Nes_Namco_Apu::read_data() { return access(); }

inline void Nes_Namco_Apu::osc_output( int i, Blip_Buffer* buf )
{
	assert( (unsigned) i < osc_count );
	outs [i] = buf; // nt-chiptune-player (Issue #2457): the output is `sink` while played by hand
	route_output( i );
}

inline void Nes_Namco_Apu::write_data( blip_time_t time, int data )
{
	run_until( time );
	access() = data;
	notes_changed(); // nt-chiptune-player (Issue #2457)
}

#endif
