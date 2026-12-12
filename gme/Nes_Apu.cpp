// Nes_Snd_Emu 0.1.8. http://www.slack.net/~ant/
// Modified 2026-09-12, 2026-11-06, 2026-12-07 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md
// Modified 2026-12-12 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md
// Modified 2026-12-13 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md

#include "Nes_Apu.h"

/* Copyright (C) 2003-2006 Shay Green. This module is free software; you
can redistribute it and/or modify it under the terms of the GNU Lesser
General Public License as published by the Free Software Foundation; either
version 2.1 of the License, or (at your option) any later version. This
module is distributed in the hope that it will be useful, but WITHOUT ANY
WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
FOR A PARTICULAR PURPOSE. See the GNU Lesser General Public License for more
details. You should have received a copy of the GNU Lesser General Public
License along with this module; if not, write to the Free Software Foundation,
Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA */

#include "blargg_source.h"
#include <string.h>

static int const amp_range = 15;

Nes_Apu::Nes_Apu() :
	square1( &square_synth ),
	square2( &square_synth ),
	live_sq( &square_synth ) // nt-chiptune-player fork addition (Issue #2446)
{
	// nt-chiptune-player fork addition (Issue #2446): no live note; set before output()
	// below, which routes through sink_mask.
	live_ch = -1;
	live_period = 0;
	sink_mask = 0;
	sink = NULL;
	live_sq.output = NULL;
	live_tri.output = NULL;
	// upstream never clears reg_written (the song oscillators get it from the register writes
	// in reset()); the live oscillators do not go through them.
	memset( live_sq.reg_written, 0, sizeof live_sq.reg_written );
	memset( live_tri.reg_written, 0, sizeof live_tri.reg_written );
	memset( notes, 0, sizeof notes );
	long_rest = false; // Issue #2519
	live_v6 = false;   // Issue #2529

	tempo_ = 1.0;
	dmc.apu = this;
	dmc.prg_reader = NULL;
	irq_notifier_ = NULL;

	oscs [0] = &square1;
	oscs [1] = &square2;
	oscs [2] = &triangle;
	oscs [3] = &noise;
	oscs [4] = &dmc;

	output( NULL );
	volume( 1.0 );
	reset( false );
}

void Nes_Apu::treble_eq( const blip_eq_t& eq )
{
	square_synth.treble_eq( eq );
	triangle.synth.treble_eq( eq );
	live_tri.synth.treble_eq( eq ); // nt-chiptune-player fork addition (Issue #2446)
	noise.synth.treble_eq( eq );
	dmc.synth.treble_eq( eq );
}

void Nes_Apu::enable_nonlinear( double v )
{
	dmc.nonlinear = true;
	square_synth.volume( 1.3 * 0.25751258 / 0.742467605 * 0.25 / amp_range * v );

	const double tnd = 0.48 / 202 * nonlinear_tnd_gain();
	triangle.synth.volume( 3.0 * tnd );
	live_tri.synth.volume( 3.0 * tnd ); // nt-chiptune-player fork addition (Issue #2446)
	noise.synth.volume( 2.0 * tnd );
	dmc.synth.volume( tnd );

	live_sq .last_amp = 0; // nt-chiptune-player fork addition (Issue #2446)
	live_tri.last_amp = 0;
	square1 .last_amp = 0;
	square2 .last_amp = 0;
	triangle.last_amp = 0;
	noise   .last_amp = 0;
	dmc     .last_amp = 0;
}

void Nes_Apu::volume( double v )
{
	dmc.nonlinear = false;
	square_synth.volume(   0.1128  / amp_range * v );
	triangle.synth.volume( 0.12765 / amp_range * v );
	live_tri.synth.volume( 0.12765 / amp_range * v ); // nt-chiptune-player fork addition (Issue #2446)
	noise.synth.volume(    0.0741  / amp_range * v );
	dmc.synth.volume(      0.42545 / 127 * v );
}

void Nes_Apu::output( Blip_Buffer* buffer )
{
	for ( int i = 0; i < osc_count; i++ )
		osc_output( i, buffer );
}

void Nes_Apu::set_tempo( double t )
{
	tempo_ = t;
	frame_period = (dmc.pal_mode ? 8314 : 7458);
	if ( t != 1.0 )
		frame_period = (int) (frame_period / t) & ~1; // must be even
}

void Nes_Apu::reset( bool pal_mode, int initial_dmc_dac )
{
	dmc.pal_mode = pal_mode;
	set_tempo( tempo_ );

	// nt-chiptune-player fork addition (Issue #2446): a restart drops the live note and puts
	// every oscillator back on its own output. Nothing changes unless a live note was used.
	live_ch = -1;
	live_period = 0;
	if ( sink_mask )
	{
		sink_mask = 0;
		for ( int i = 0; i < osc_count; i++ )
			route_output( i );
	}
	memset( notes, 0, sizeof notes );
	long_rest = false; // Issue #2519
	live_v6 = false;   // Issue #2529
	live_sq.reset();
	live_sq.output = NULL;
	live_tri.reset();
	live_tri.output = NULL;

	square1.reset();
	square2.reset();
	triangle.reset();
	noise.reset();
	dmc.reset();

	last_time = 0;
	last_dmc_time = 0;
	osc_enables = 0;
	irq_flag = false;
	earliest_irq_ = no_irq;
	frame_delay = 1;
	write_register( 0, 0x4017, 0x00 );
	write_register( 0, 0x4015, 0x00 );

	for ( nes_addr_t addr = start_addr; addr <= 0x4013; addr++ )
		write_register( 0, addr, (addr & 3) ? 0x00 : 0x10 );

	dmc.dac = initial_dmc_dac;
	if ( !dmc.nonlinear )
		triangle.last_amp = 15;
	if ( !dmc.nonlinear ) // TODO: remove?
		dmc.last_amp = initial_dmc_dac; // prevent output transition
}

void Nes_Apu::irq_changed()
{
	nes_time_t new_irq = dmc.next_irq;
	if ( dmc.irq_flag | irq_flag ) {
		new_irq = 0;
	}
	else if ( new_irq > next_irq ) {
		new_irq = next_irq;
	}

	if ( new_irq != earliest_irq_ ) {
		earliest_irq_ = new_irq;
		if ( irq_notifier_ )
			irq_notifier_( irq_data );
	}
}

// frames

void Nes_Apu::run_until( nes_time_t end_time )
{
	require( end_time >= last_dmc_time );
	if ( end_time > next_dmc_read_time() )
	{
		nes_time_t start = last_dmc_time;
		last_dmc_time = end_time;
		dmc.run( start, end_time );
	}
}

void Nes_Apu::run_until_( nes_time_t end_time )
{
	require( end_time >= last_time );

	if ( end_time == last_time )
		return;

	if ( last_dmc_time < end_time )
	{
		nes_time_t start = last_dmc_time;
		last_dmc_time = end_time;
		dmc.run( start, end_time );
	}

	while ( true )
	{
		// earlier of next frame time or end time
		nes_time_t time = last_time + frame_delay;
		if ( time > end_time )
			time = end_time;
		frame_delay -= time - last_time;

		// run oscs to present
		square1.run( last_time, time );
		square2.run( last_time, time );
		triangle.run( last_time, time );
		noise.run( last_time, time );
		// nt-chiptune-player fork addition (Issue #2446): the live note's oscillator
		if ( live_ch >= 0 )
		{
			if ( live_ch < 2 )
				live_sq.run( last_time, time );
			else if ( live_period )
				live_tri.run( last_time, time );
		}
		last_time = time;

		if ( time == end_time )
			break; // no more frames to run

		// take frame-specific actions
		frame_delay = frame_period;
		switch ( frame++ )
		{
			case 0:
				if ( !(frame_mode & 0xC0) ) {
		 			next_irq = time + frame_period * 4 + 2;
		 			irq_flag = true;
		 		}
		 		// fall through
		 	case 2:
		 		// clock length and sweep on frames 0 and 2
				square1.clock_length( 0x20 );
				square2.clock_length( 0x20 );
				noise.clock_length( 0x20 );
				triangle.clock_length( 0x80 ); // different bit for halt flag on triangle

				square1.clock_sweep( -1 );
				square2.clock_sweep( 0 );

				// frame 2 is slightly shorter in mode 1
				if ( dmc.pal_mode && frame == 3 )
					frame_delay -= 2;
		 		break;

			case 1:
				// frame 1 is slightly shorter in mode 0
				if ( !dmc.pal_mode )
					frame_delay -= 2;
				break;

		 	case 3:
		 		frame = 0;

		 		// frame 3 is almost twice as long in mode 1
		 		if ( frame_mode & 0x80 )
					frame_delay += frame_period - (dmc.pal_mode ? 2 : 6);
				break;
		}

		// clock envelopes and linear counter every frame
		triangle.clock_linear_counter();
		square1.clock_envelope();
		square2.clock_envelope();
		noise.clock_envelope();

		// nt-chiptune-player fork addition (Issue #2446): the live square's own envelope
		// (no length counter, sweep or linear counter: see live_refresh), then the note
		// bookkeeping, which the frame actions above can change.
		if ( (unsigned) live_ch < 2 )
			live_sq.clock_envelope();
		notes_changed();
	}
}

template<class T>
inline void zero_apu_osc( T* osc, nes_time_t time )
{
	Blip_Buffer* output = osc->output;
	int last_amp = osc->last_amp;
	osc->last_amp = 0;
	if ( output && last_amp )
		osc->synth.offset( time, -last_amp, output );
}

void Nes_Apu::end_frame( nes_time_t end_time )
{
	if ( end_time > last_time )
		run_until_( end_time );

	if ( dmc.nonlinear )
	{
		zero_apu_osc( &square1,  last_time );
		zero_apu_osc( &square2,  last_time );
		zero_apu_osc( &triangle, last_time );
		zero_apu_osc( &noise,    last_time );
		zero_apu_osc( &dmc,      last_time );
		// nt-chiptune-player fork addition (Issue #2446)
		if ( live_ch >= 0 )
		{
			zero_apu_osc( &live_sq,  last_time );
			zero_apu_osc( &live_tri, last_time );
		}
	}

	// make times relative to new frame
	last_time -= end_time;
	require( last_time >= 0 );

	last_dmc_time -= end_time;
	require( last_dmc_time >= 0 );

	if ( next_irq != no_irq ) {
		next_irq -= end_time;
		check( next_irq >= 0 );
	}
	if ( dmc.next_irq != no_irq ) {
		dmc.next_irq -= end_time;
		check( dmc.next_irq >= 0 );
	}
	if ( earliest_irq_ != no_irq ) {
		earliest_irq_ -= end_time;
		if ( earliest_irq_ < 0 )
			earliest_irq_ = 0;
	}
}

// registers

static const unsigned char length_table [0x20] = {
	0x0A, 0xFE, 0x14, 0x02, 0x28, 0x04, 0x50, 0x06,
	0xA0, 0x08, 0x3C, 0x0A, 0x0E, 0x0C, 0x1A, 0x0E,
	0x0C, 0x10, 0x18, 0x12, 0x30, 0x14, 0x60, 0x16,
	0xC0, 0x18, 0x48, 0x1A, 0x10, 0x1C, 0x20, 0x1E
};

// nt-chiptune-player fork addition: read-only snapshot of oscillator `index`'s
// raw state, for visualization (see gme_nsf_channel_state in gme.h). Uses the
// same "playing" gate (length_counter > 0) the emulator itself uses to mute
// finished notes (see write_register's 0x4015 handler above); period() divisors
// (16 for pulse, 32 for triangle) are the standard NES APU pitch formulas
// (f = clock / (divisor * (period + 1))), left to the caller (core/ nsf_engine)
// to convert to MIDI keycode alongside the CPU clock constant.
// Issue #572 follow-up: `length_counter > 0` alone is not the same "is this
// oscillator actually producing sound" gate `run()` uses -- both
// Nes_Square::run() and Nes_Noise::run() additionally mute on `volume() == 0`
// (an envelope that decayed to silence, or a driver holding a note at zero
// volume, while the length counter is still running), and Nes_Square::run()
// further mutes when `period < 8` or a sweep push would move the period
// `>= 0x800` (the exact conditions Nes_Square::run() checks -- mirrored here
// verbatim, including the sweep `offset`/`negate_flag` computation). Without
// these, `enabled` (and therefore the keyboard highlight, since keycode_for()
// only looks at `enabled`/`period`) could stay true for a channel `run()`
// itself is not emitting any signal for -- a "silent channel still lit"
// symptom, the same class of bug Issue #572's N163 fix addressed, confirmed
// on real NSF data (King of Kings, Megami Tensei II: PUL1/PUL2 report
// enabled=true/channel_vol=0 for the entire observed duration).
void Nes_Apu::get_osc_state( int index, gme_nsf_channel_state_t* out ) const
{
	require( (unsigned) index < osc_count );
	memset( out, 0, sizeof *out );
	out->chip_id = 0; // 2A03; Nes_Mmc5_Apu::get_osc_state overrides this
	Nes_Osc const& osc = *oscs[index];
	switch ( index )
	{
	case 0: case 1: // square1, square2
	{
		Nes_Square const& sq = (index == 0) ? square1 : square2;
		int const period = sq.period();
		int const volume = sq.volume();
		// mirrors Nes_Square::run()'s sweep-overflow mute check exactly
		// (including negate_flag zeroing offset, so a downward sweep never
		// falsely trips this check).
		int const shift = sq.regs [1] & Nes_Square::shift_mask;
		int offset = period >> shift;
		if ( sq.regs [1] & Nes_Square::negate_flag )
			offset = 0;
		bool const muted = volume == 0 || period < 8 || (period + offset) >= 0x800;
		out->enabled = (unsigned char) (osc.length_counter > 0 && !muted);
		out->channel_vol = (unsigned char) volume;
		out->period = (unsigned short) period;
		// nt-chiptune-player fork addition (Issue #1933): raw duty select, bits 7-6 of
		// the control register -- the same bits Nes_Square::run() reads.
		out->duty_valid = 1;
		out->duty = (unsigned char) ((sq.regs [0] >> 6) & 3);
		break;
	}
	case 2: // triangle
	{
		// mirrors Nes_Triangle::run()'s mute check verbatim: `if (length_counter
		// && linear_counter && timer_period >= 3)` gates output, where
		// `timer_period = period() + 1` (PR #573 review Round 3 M-11 -- the
		// square/noise fix above missed this same class of gap on triangle).
		int const timer_period = osc.period() + 1;
		out->enabled = (unsigned char)
			(osc.length_counter > 0 && triangle.linear_counter > 0 && timer_period >= 3);
		out->channel_vol = out->enabled ? 15 : 0; // triangle has no volume control
		out->period = (unsigned short) osc.period();
		break;
	}
	case 3: // noise
	{
		int const volume = noise.volume();
		out->enabled = (unsigned char) (osc.length_counter > 0 && volume != 0);
		out->noise_on = 1;
		out->channel_vol = (unsigned char) volume;
		// nt-chiptune-player fork addition (Issue #587): not pitched in the musical
		// sense, but the caller (core/ nsf_engine) maps this period-table index to a
		// keyboard position for visualization, so pack it instead of leaving 0.
		out->period = (unsigned short) (osc.regs[2] & 15);
		break;
	}
	case 4: // dmc
		out->enabled = (unsigned char) (dmc.length_counter > 0 || dmc.buf_full);
		out->channel_vol = (unsigned char) (dmc.dac >> 3); // 7-bit DAC -> 0-15
		// nt-chiptune-player fork addition (Issue #651): not a musical pitch, but
		// the caller (core/ nsf_engine) maps this $4010 rate-index (4-bit, 0-15)
		// to a keyboard position for visualization, same convention as the noise
		// voice above (Issue #587).
		out->period = (unsigned short) (dmc.regs[0] & 0x0F);
		break;
	}
	out->gain_l = out->gain_r = (short) osc.last_amp;
}

void Nes_Apu::write_register( nes_time_t time, nes_addr_t addr, int data )
{
	require( addr > 0x20 ); // addr must be actual address (i.e. 0x40xx)
	require( (unsigned) data <= 0xFF );

	// Ignore addresses outside range
	if ( unsigned (addr - start_addr) > end_addr - start_addr )
		return;

	run_until_( time );

	if ( addr < 0x4014 )
	{
		// Write to channel
		int osc_index = (addr - start_addr) >> 2;
		Nes_Osc* osc = oscs [osc_index];

		int reg = addr & 3;
		osc->regs [reg] = data;
		osc->reg_written [reg] = true;

		if ( osc_index == 4 )
		{
			// handle DMC specially
			dmc.write_register( reg, data );
		}
		else if ( reg == 3 )
		{
			// load length counter
			if ( (osc_enables >> osc_index) & 1 )
				osc->length_counter = length_table [(data >> 3) & 0x1F];

			// reset square phase
			if ( osc_index < 2 )
				((Nes_Square*) osc)->phase = Nes_Square::phase_range - 1;
		}
	}
	else if ( addr == 0x4015 )
	{
		// Channel enables
		for ( int i = osc_count; i--; )
			if ( !((data >> i) & 1) )
				oscs [i]->length_counter = 0;

		bool recalc_irq = dmc.irq_flag;
		dmc.irq_flag = false;

		int old_enables = osc_enables;
		osc_enables = data;
		if ( !(data & 0x10) ) {
			dmc.next_irq = no_irq;
			recalc_irq = true;
		}
		else if ( !(old_enables & 0x10) ) {
			dmc.start(); // dmc just enabled
		}

		if ( recalc_irq )
			irq_changed();
	}
	else if ( addr == 0x4017 )
	{
		// Frame mode
		frame_mode = data;

		bool irq_enabled = !(data & 0x40);
		irq_flag &= irq_enabled;
		next_irq = no_irq;

		// mode 1
		frame_delay = (frame_delay & 1);
		frame = 0;

		if ( !(data & 0x80) )
		{
			// mode 0
			frame = 1;
			frame_delay += frame_period;
			if ( irq_enabled )
				next_irq = time + frame_delay + frame_period * 3 + 1;
		}

		irq_changed();
	}

	// nt-chiptune-player fork addition (Issue #2446): an oscillator waiting on the sink for
	// its next note comes back when the song writes its reg 3 (the note-on of the real chip),
	// and the note bookkeeping follows every write that can change a keyon.
	if ( addr < 0x4014 ? (addr - start_addr) < 0x0C : addr == 0x4015 )
	{
		int i = (addr - start_addr) >> 2;
		if ( addr < 0x4014 && (addr & 3) == 3 && (sink_mask >> i & 1) && i != live_ch )
			live_return( i );
		notes_changed();
	}
}

int Nes_Apu::read_status( nes_time_t time )
{
	run_until_( time - 1 );

	int result = (dmc.irq_flag << 7) | (irq_flag << 6);

	for ( int i = 0; i < osc_count; i++ )
		if ( oscs [i]->length_counter )
			result |= 1 << i;

	run_until_( time );

	if ( irq_flag )
	{
		result |= 0x40;
		irq_flag = false;
		irq_changed();
	}

	//debug_printf( "%6d/%d Read $4015->$%02X\n", frame_delay, frame, result );

	return result;
}

// nt-chiptune-player fork addition (Issue #2446 / ADR 0161): the live note. See Nes_Apu.h.

// The level an oscillator's output buffer holds when it has written nothing: 0, except the
// triangle, which reset() starts at last_amp 15 without writing the step (linear mode).
int Nes_Apu::live_base( int i ) const
{
	return (i == 2 && !dmc.nonlinear) ? 15 : 0;
}

// The visualization's keyon (get_osc_state's `enabled`) for oscillators 0-2.
bool Nes_Apu::osc_sounding( int i ) const
{
	if ( i == 2 )
		return triangle.length_counter && triangle.linear_counter && triangle.period() + 1 >= 3;
	Nes_Square const& sq = i ? square2 : square1;
	int const period = sq.period();
	int offset = period >> (sq.regs [1] & Nes_Square::shift_mask);
	if ( sq.regs [1] & Nes_Square::negate_flag )
		offset = 0;
	return sq.volume() != 0 && period >= 8 && (period + offset) < 0x800;
}

// Note bookkeeping, run after every write and frame step that can change a keyon. It never
// reaches the output unless a live note is used. An oscillator whose output the live note took
// away comes back at its next note (keyon false -> true). Issue #2519: a square also keeps the
// largest volume of its constant-volume notes since the reset (`song_max`; the low 4 bits of an
// envelope-mode note are the envelope's period, not a volume).
void Nes_Apu::notes_changed()
{
	for ( int i = 0; i < 3; i++ )
	{
		live_note_t& n = notes [i];
		bool const on = osc_sounding( i );
		if ( on )
		{
			int const v = (i < 2) ? (i ? square2 : square1).volume() : 15;
			if ( !n.on || v > n.max )
				n.max = (unsigned char) v;
			if ( i < 2 && (oscs [i]->regs [0] & 0x10) && v > n.song_max )
				n.song_max = (unsigned char) v;
			n.reg0 = oscs [i]->regs [0];
			n.any = true;
			if ( !n.on && (sink_mask >> i & 1) && i != live_ch )
				live_return( i );
		}
		n.on = on;
	}
	if ( live_ch >= 0 )
		live_refresh();
}

// Put an oscillator that waited on the sink back on its output, at the level its output was
// brought to when the live note took it (see live_set), so the buffer sees a clean start.
void Nes_Apu::live_return( int i )
{
	sink_mask &= ~(1u << i);
	oscs [i]->last_amp = live_base( i );
	route_output( i );
}

void Nes_Apu::live_sink( Blip_Buffer* b )
{
	sink = b;
}

// Re-read what the live oscillator follows from the song oscillator. Square: the control
// register ($4000 / $4004: duty, envelope, volume) -- the song's own while it sounds; while it
// rests, the one of its last note, with that note's largest volume if it was a constant volume
// (ADR 0161, Issue #2445 addendum, decision 2.1) -- or, for a key pressed once every voice of the
// song had rested for 3 seconds (live_v6, decided at the press: Issue #2529), with the largest
// constant volume since the reset (Issue #2519, V6);
// silent if the song has not sounded it yet.
// No length counter, no sweep (the negate bit keeps the sweep's mute test off, and the sweep is
// never clocked), and the period is the host's. Triangle: always sounds while a period is given
// (no length counter, no linear counter, no $4015); with no period its output is brought back
// to zero and it stops.
void Nes_Apu::live_refresh()
{
	if ( live_ch == 2 )
	{
		Nes_Triangle& t = live_tri;
		t.regs [2] = (unsigned char) (live_period & 0xFF);
		t.regs [3] = (unsigned char) ((live_period >> 8) & 7);
		t.length_counter = 1;
		t.linear_counter = 1;
		if ( !live_period )
		{
			if ( t.output && t.last_amp )
			{
				t.synth.offset( last_time, -t.last_amp, t.output );
				t.output->set_modified();
			}
			t.last_amp = 0;
			t.delay = 0;
		}
		return;
	}

	live_note_t const& n = notes [live_ch];
	int r0 = 0x10; // constant volume 0: silent
	if ( live_period && n.any )
	{
		if ( n.on )
			r0 = oscs [live_ch]->regs [0];
		else if ( n.reg0 & 0x10 )
			r0 = (n.reg0 & 0xE0) | 0x10 | (live_v6 ? n.song_max : n.max);
		else
			r0 = n.reg0;
	}
	Nes_Square& q = live_sq;
	q.regs [0] = (unsigned char) r0;
	q.regs [1] = Nes_Square::negate_flag;
	q.regs [2] = (unsigned char) (live_period & 0xFF);
	q.regs [3] = (unsigned char) ((live_period >> 8) & 7);
	q.length_counter = 1;
}

// Silence the live oscillator: bring what it put in its output back to zero now, then let go.
// The song oscillator stays on the sink until its next note (see notes_changed).
void Nes_Apu::live_stop()
{
	Nes_Osc& live = (live_ch == 2) ? (Nes_Osc&) live_tri : (Nes_Osc&) live_sq;
	if ( live.output && live.last_amp )
	{
		if ( live_ch == 2 )
			live_tri.synth.offset( last_time, -live.last_amp, live.output );
		else
			square_synth.offset( last_time, -live.last_amp, live.output );
		live.output->set_modified();
	}
	live.last_amp = 0;
	live.output = NULL;
	live_ch = -1;
	live_period = 0;
}

void Nes_Apu::live_output( Blip_Buffer* out )
{
	if ( live_ch < 0 )
		return;
	Nes_Osc& live = (live_ch == 2) ? (Nes_Osc&) live_tri : (Nes_Osc&) live_sq;
	if ( live.output != out )
	{
		int const ch = live_ch;
		Blip_Buffer* const old = live.output;
		if ( old && live.last_amp )
		{
			if ( ch == 2 )
				live_tri.synth.offset( last_time, -live.last_amp, old );
			else
				square_synth.offset( last_time, -live.last_amp, old );
			old->set_modified();
		}
		live.last_amp = 0;
		live.output = out;
	}
	live_refresh();
}

void Nes_Apu::live_set( int index, int period, Blip_Buffer* out )
{
	if ( !sink || (unsigned) index > 2 )
		index = -1;

	// Issue #2529: a key press -- every call with a period, also the same period again -- decides
	// the rest volume of the live square until the next one (see live_refresh()).
	if ( index >= 0 && period )
		live_v6 = long_rest;

	if ( index != live_ch )
	{
		if ( live_ch >= 0 )
			live_stop();
		if ( index < 0 )
			return;

		if ( !(sink_mask >> index & 1) )
		{
			// The song oscillator stops sounding: bring what it put in its output back to the
			// level of an oscillator that wrote nothing, then let it run on into the sink with
			// the same state it would have had.
			Nes_Osc& song = *oscs [index];
			int const level = song.last_amp - live_base( index );
			if ( song.output && level )
			{
				if ( index == 2 )
					triangle.synth.offset( last_time, -level, song.output );
				else
					square_synth.offset( last_time, -level, song.output );
				song.output->set_modified();
			}
			sink_mask |= 1u << index;
			route_output( index );
		}

		live_ch = index;
		if ( index < 2 )
		{
			live_sq.reset();
			live_sq.phase = Nes_Square::phase_range - 1; // as a reg 3 write does
			// clock_envelope() reads reg_written [3] from the next frame step on, also while the
			// period is 0 (selected but not played), so it must not be left uninitialized.
			memset( live_sq.reg_written, 0, sizeof live_sq.reg_written );
		}
		else
		{
			live_tri.reset();
		}
		live_period = 0;
		Nes_Osc& live = (index == 2) ? (Nes_Osc&) live_tri : (Nes_Osc&) live_sq;
		live.output = out;
	}
	else if ( index < 0 )
	{
		return;
	}

	// A press or a new note: the period changes (the phase does not restart, so there is no
	// click), and the live square's envelope starts again from the top (ADR 0161, Issue #2445
	// addendum, decision 1.5; it matters only when the control register is in envelope mode).
	live_period = period;
	live_output( out );
	if ( index < 2 && period )
	{
		live_sq.envelope = 15;
		live_sq.env_delay = live_sq.regs [0] & 15;
		live_sq.reg_written [3] = false;
	}
}
