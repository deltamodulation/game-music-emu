// Game_Music_Emu https://bitbucket.org/mpyne/game-music-emu/

// Konami VRC7 sound chip emulator
// Modified 2026-09-12 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md
// Modified 2026-12-08 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md
// Modified 2026-12-12 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md

#ifndef NES_VRC7_APU_H
#define NES_VRC7_APU_H

#include "blargg_common.h"
#include "Blip_Buffer.h"
#include "gme.h" // nt-chiptune-player fork addition: gme_nsf_channel_state_t

struct vrc7_snapshot_t;

class Nes_Vrc7_Apu {
public:
	blargg_err_t init();

	// See Nes_Apu.h for reference
	void reset();
	void volume( double );
	void treble_eq( blip_eq_t const& );
	void set_output( Blip_Buffer* );
	enum { osc_count = 6 };
	void osc_output( int index, Blip_Buffer* );
	void end_frame( blip_time_t );
	void save_snapshot( vrc7_snapshot_t* ) const;

	// nt-chiptune-player fork addition: read-only snapshot of oscillator `index`'s
	// current raw state, for visualization (see gme_nsf_channel_state in gme.h).
	void get_osc_state( int index, struct gme_nsf_channel_state_t* out ) const;
	void load_snapshot( vrc7_snapshot_t const& );

	void write_reg( int reg );
	void write_data( blip_time_t, int data );

	// nt-chiptune-player fork addition (Issue #2455 / ADR 0161): live note for the play mode.
	// The VRC7 has no oscillator beside the OPLL to play a note with, so FM channel `index`
	// (0-5; -1 or any other value = none) is played by hand through a write seam instead (see seam()): the OPLL's
	// own channel plays `period` (the normalized period of get_osc_state, hz = 1789772.5 /
	// (period + 1); 0 or negative = silent) with the song's instrument, volume and sustain, and its output
	// goes to `out` (the channel's real, unmuted output). The song's F-number, block and key
	// for that channel are held back from the OPLL while it is played; on release the song's
	// last F-number and block go back to the OPLL and the song's channel sounds again from its
	// next key 0 -> 1. See NTCP-MODIFICATIONS.md.
	int  live_channel() const { return live_ch; }
	// Call between frames.
	void live_set( int index, int period, Blip_Buffer* out );
	void live_output( Blip_Buffer* out );

public:
	Nes_Vrc7_Apu();
	~Nes_Vrc7_Apu();
	BLARGG_DISABLE_NOTHROW
private:
	// noncopyable
	Nes_Vrc7_Apu( const Nes_Vrc7_Apu& );
	Nes_Vrc7_Apu& operator = ( const Nes_Vrc7_Apu& );

	struct Vrc7_Osc
	{
		uint8_t regs [3];
		Blip_Buffer* output;
		int last_amp;
	};

	Vrc7_Osc oscs [osc_count];
	uint8_t kon;
	uint8_t inst [8];
	void* opll;
	int addr;
	blip_time_t next_time;
	struct {
		Blip_Buffer* output;
		int last_amp;
	} mono;

	Blip_Synth<blip_med_quality,1> synth;

	// nt-chiptune-player fork addition (Issue #2455): live note state (see live_set).
	int live_ch;                       // FM channel played by hand, -1 = none
	int live_r10;                      // its $10+ch (F-number bits 0-7) ...
	int live_r20;                      // ... and $20+ch without the sustain bit (key, block, F-number bit 8)
	Blip_Buffer* live_out;             // its output
	unsigned hold_mask;                // channels whose song key is held off until the song's next key 0 -> 1
	uint8_t song_regs [osc_count] [2]; // the song's last $10+ch / $20+ch, mirrors folded
	Blip_Buffer* outs [osc_count];     // each channel's output as given by set_output / osc_output
	int  seam( int reg, int data );
	void opll_write( int reg, int data );
	void live_write();
	void reroute( int index, Blip_Buffer* out );

	void run_until( blip_time_t );
	void output_changed();
	void drop_levels(); // nt-chiptune-player fork addition (Issue #2505): see Nes_Vrc7_Apu.cpp
};

struct vrc7_snapshot_t
{
	uint8_t latch;
	uint8_t inst [8];
	uint8_t regs [6] [3];
	uint8_t delay;
};

inline void Nes_Vrc7_Apu::osc_output( int i, Blip_Buffer* buf )
{
	assert( (unsigned) i < osc_count );
	outs [i] = buf; // nt-chiptune-player fork addition (Issue #2455): the channel played by hand keeps live_out
	Blip_Buffer* const out = (i == live_ch) ? live_out : buf;
	if ( oscs [i].output != out )
		drop_levels(); // nt-chiptune-player fork change (Issue #2505)
	oscs [i].output = out;
	output_changed();
}

// DB2LIN_AMP_BITS == 11, * 2
inline void Nes_Vrc7_Apu::volume( double v ) { synth.volume( 1.0 / 3 / 4096 * v ); }

inline void Nes_Vrc7_Apu::treble_eq( blip_eq_t const& eq ) { synth.treble_eq( eq ); }

#endif
