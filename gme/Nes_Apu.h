// NES 2A03 APU sound chip emulator

// Nes_Snd_Emu 0.1.8
// Modified 2026-09-12 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md
// Modified 2026-12-07 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md
// Modified 2026-12-12 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md
// Modified 2026-12-13 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md
#ifndef NES_APU_H
#define NES_APU_H

#include "blargg_common.h"
#include "gme.h" // nt-chiptune-player fork addition: gme_nsf_channel_state_t

typedef int32_t nes_time_t; // CPU clock cycle count
typedef unsigned nes_addr_t; // 16-bit memory address

#include "Nes_Oscs.h"

struct apu_state_t;
class Nes_Buffer;

class Nes_Apu {
public:
	// Set buffer to generate all sound into, or disable sound if NULL
	void output( Blip_Buffer* );

	// Set memory reader callback used by DMC oscillator to fetch samples.
	// When callback is invoked, 'user_data' is passed unchanged as the
	// first parameter.
	void dmc_reader( int (*callback)( void* user_data, nes_addr_t ), void* user_data = NULL );

	// All time values are the number of CPU clock cycles relative to the
	// beginning of the current time frame. Before resetting the CPU clock
	// count, call end_frame( last_cpu_time ).

	// Write to register (0x4000-0x4017, except 0x4014 and 0x4016)
	static const unsigned int start_addr = 0x4000;
	static const unsigned int end_addr   = 0x4017;
	void write_register( nes_time_t, nes_addr_t, int data );

	// Read from status register at 0x4015
	static const unsigned int status_addr = 0x4015;
	int read_status( nes_time_t );

	// Run all oscillators up to specified time, end current time frame, then
	// start a new time frame at time 0. Time frames have no effect on emulation
	// and each can be whatever length is convenient.
	void end_frame( nes_time_t );

// Additional optional features (can be ignored without any problem)

	// Reset internal frame counter, registers, and all oscillators.
	// Use PAL timing if pal_timing is true, otherwise use NTSC timing.
	// Set the DMC oscillator's initial DAC value to initial_dmc_dac without
	// any audible click.
	void reset( bool pal_mode = false, int initial_dmc_dac = 0 );

	// Adjust frame period
	void set_tempo( double );

	// Save/load exact emulation state
	void save_state( apu_state_t* out ) const;
	void load_state( apu_state_t const& );

	// Set overall volume (default is 1.0)
	void volume( double );

	// Set treble equalization (see notes.txt)
	void treble_eq( const blip_eq_t& );

	// Set sound output of specific oscillator to buffer. If buffer is NULL,
	// the specified oscillator is muted and emulation accuracy is reduced.
	// The oscillators are indexed as follows: 0) Square 1, 1) Square 2,
	// 2) Triangle, 3) Noise, 4) DMC.
	static const int osc_count = 5;
	void osc_output( int index, Blip_Buffer* buffer );

	// nt-chiptune-player fork addition: read-only snapshot of oscillator `index`'s
	// current raw state, for visualization (see gme_nsf_channel_state in gme.h).
	// chip_id is always 0 (2A03) except when called through Nes_Mmc5_Apu, which
	// overrides chip_id to 6 (see Nes_Mmc5_Apu::get_osc_state).
	void get_osc_state( int index, gme_nsf_channel_state_t* out ) const;

	// Set IRQ time callback that is invoked when the time of earliest IRQ
	// may have changed, or NULL to disable. When callback is invoked,
	// 'user_data' is passed unchanged as the first parameter.
	void irq_notifier( void (*callback)( void* user_data ), void* user_data = NULL );

	// Get time that APU-generated IRQ will occur if no further register reads
	// or writes occur. If IRQ is already pending, returns irq_waiting. If no
	// IRQ will occur, returns no_irq.
	static const unsigned int no_irq = INT_MAX / 2 + 1;
	static const unsigned int irq_waiting = 0;
	nes_time_t earliest_irq( nes_time_t ) const;

	// Count number of DMC reads that would occur if 'run_until( t )' were executed.
	// If last_read is not NULL, set *last_read to the earliest time that
	// 'count_dmc_reads( time )' would result in the same result.
	int count_dmc_reads( nes_time_t t, nes_time_t* last_read = NULL ) const;

	// Time when next DMC memory read will occur
	nes_time_t next_dmc_read_time() const;

	// Run DMC until specified time, so that any DMC memory reads can be
	// accounted for (i.e. inserting CPU wait states).
	void run_until( nes_time_t );

	// nt-chiptune-player fork addition (Issue #2446 / ADR 0161): live note for the play mode.
	// Oscillator `index` (0 = square 1, 1 = square 2, 2 = triangle; -1 = none) is played by
	// hand: its own oscillator keeps running exactly as before but into `sink` (a buffer
	// nothing reads) instead of its output, and an extra oscillator of the same kind plays
	// `period` (the 11-bit timer period, the unit of get_osc_state's `period`; 0 = silent)
	// into `out` (the oscillator's real, unmuted output). See NTCP-MODIFICATIONS.md.
	void live_sink( Blip_Buffer* );
	int  live_channel() const { return live_ch; }
	// Call between frames (the oscillators' time is 0 then).
	void live_set( int index, int period, Blip_Buffer* out );
	void live_output( Blip_Buffer* out );
	// nt-chiptune-player fork addition (Issue #2519 / ADR 0161): set by Nsf_Emu once every voice
	// of the song (all chips) has rested for 3 seconds, cleared when one sounds. A key press made
	// while it is on (Issue #2529: decided at the press, kept until the key is released) makes a
	// rest of a live square take the largest constant volume since the reset instead of the
	// largest of its last note. Call between frames.
	void live_long_rest( bool on ) { long_rest = on; }

public:
	Nes_Apu();
	BLARGG_DISABLE_NOTHROW
private:
	friend class Nes_Nonlinearizer;
	void enable_nonlinear( double volume );
	static double nonlinear_tnd_gain() { return 0.75; }
private:
	friend struct Nes_Dmc;

	// noncopyable
	Nes_Apu( const Nes_Apu& );
	Nes_Apu& operator = ( const Nes_Apu& );

	Nes_Osc*            oscs [osc_count];
	Nes_Square          square1;
	Nes_Square          square2;
	Nes_Noise           noise;
	Nes_Triangle        triangle;
	Nes_Dmc             dmc;

	double tempo_;
	nes_time_t last_time; // has been run until this time in current frame
	nes_time_t last_dmc_time;
	nes_time_t earliest_irq_;
	nes_time_t next_irq;
	int frame_period;
	int frame_delay; // cycles until frame counter runs next
	int frame; // current frame (0-3)
	int osc_enables;
	int frame_mode;
	bool irq_flag;
	void (*irq_notifier_)( void* user_data );
	void* irq_data;
	Nes_Square::Synth square_synth; // shared by squares

	void irq_changed();
	void state_restored();
	void run_until_( nes_time_t );

	// nt-chiptune-player fork addition (Issue #2446): live note state (see live_set).
	Nes_Square   live_sq;   // plays the live note of square 1 or 2
	Nes_Triangle live_tri;  // plays the live note of the triangle
	int live_ch;            // oscillator played by hand, -1 = none
	int live_period;        // its period, 0 = silent
	unsigned sink_mask;     // oscillators whose output goes to `sink`: the live one and those
	                        // waiting for their next note after the live note moved away
	Blip_Buffer* sink;
	Blip_Buffer* outs [osc_count]; // the outputs osc_output() was given
	// Per oscillator 0-2: the visualization's keyon as last seen (`on`), whether it has
	// sounded since reset (`any`), the largest volume of the current / last note (`max`) and
	// the control register ($4000 / $4004) at the last moment it sounded (`reg0`); Issue #2519:
	// the largest volume of its constant-volume notes since reset (`song_max`, squares only).
	struct live_note_t { bool on; bool any; unsigned char max; unsigned char reg0; unsigned char song_max; };
	live_note_t notes [3];
	bool long_rest;         // Issue #2519: see live_long_rest()
	bool live_v6;           // Issue #2529: long_rest at the last key press (live_set with a period)

	bool osc_sounding( int index ) const;
	void notes_changed();
	void route_output( int index );
	void live_refresh();
	void live_stop();
	void live_return( int index );
	int  live_base( int index ) const;

	// TODO: remove
	friend class Nes_Core;
};

inline void Nes_Apu::osc_output( int osc, Blip_Buffer* buf )
{
	assert( (unsigned) osc < osc_count );
	// nt-chiptune-player fork addition (Issue #2446): remember the output, and keep an
	// oscillator whose output the live note took away on the sink (route_output).
	outs [osc] = buf;
	route_output( osc );
}

inline void Nes_Apu::route_output( int osc )
{
	Blip_Buffer* buf = outs [osc];
	if ( buf && (sink_mask >> osc & 1) )
		buf = sink;
	oscs [osc]->output = buf;
}

inline nes_time_t Nes_Apu::earliest_irq( nes_time_t ) const
{
	return earliest_irq_;
}

inline void Nes_Apu::dmc_reader( int (*func)( void*, nes_addr_t ), void* user_data )
{
	dmc.prg_reader_data = user_data;
	dmc.prg_reader = func;
}

inline void Nes_Apu::irq_notifier( void (*func)( void* user_data ), void* user_data )
{
	irq_notifier_ = func;
	irq_data = user_data;
}

inline int Nes_Apu::count_dmc_reads( nes_time_t time, nes_time_t* last_read ) const
{
	return dmc.count_reads( time, last_read );
}

inline nes_time_t Nes_Dmc::next_read_time() const
{
	if ( length_counter == 0 )
		return Nes_Apu::no_irq; // not reading

	return apu->last_dmc_time + delay + long (bits_remain - 1) * period;
}

inline nes_time_t Nes_Apu::next_dmc_read_time() const { return dmc.next_read_time(); }

#endif
