// Nes_Snd_Emu 0.1.8. http://www.slack.net/~ant/
// Modified 2026-09-12, 2026-11-06, 2026-12-08 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md
// Modified 2026-12-12 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md
// Modified 2026-12-13 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md

#include "Nes_Vrc6_Apu.h"

#include <algorithm>
#include <string.h>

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

Nes_Vrc6_Apu::Nes_Vrc6_Apu()
{
	// nt-chiptune-player fork addition (Issue #2453): no live note; set before output() below,
	// which routes through sink_mask. live_clear_osc() sets every field of the live oscillator,
	// so nothing of it is ever read uninitialized.
	live_ch = -1;
	live_period = 0;
	sink_mask = 0;
	sink = NULL;
	live_clear_osc();
	memset( notes, 0, sizeof notes );
	// nt-chiptune-player fork addition (Issue #2529): set here as well as in reset(), so the rest
	// bookkeeping of the live note never depends on reset() alone to be defined.
	long_rest = false;
	live_v6 = false;

	output( NULL );
	volume( 1.0 );
	reset();
}

void Nes_Vrc6_Apu::reset()
{
	last_time = 0;

	// nt-chiptune-player fork addition (Issue #2453): a restart drops the live note and puts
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
	live_clear_osc();

	for ( int i = 0; i < osc_count; i++ )
	{
		Vrc6_Osc& osc = oscs [i];
		for ( int j = 0; j < reg_count; j++ )
			osc.regs [j] = 0;
		osc.delay = 0;
		osc.last_amp = 0;
		osc.phase = 1;
		osc.amp = 0;
	}
}

void Nes_Vrc6_Apu::output( Blip_Buffer* buf )
{
	for ( int i = 0; i < osc_count; i++ )
		osc_output( i, buf );
}

void Nes_Vrc6_Apu::run_until( blip_time_t time )
{
	require( time >= last_time );
	run_square( oscs [0], time );
	run_square( oscs [1], time );
	run_saw( oscs [2], time );
	// nt-chiptune-player fork addition (Issue #2453): the live note's oscillator
	if ( live_ch >= 0 )
	{
		if ( live_ch < 2 )
			run_square( live_osc, time );
		else
			run_saw( live_osc, time );
	}
	last_time = time;
}

void Nes_Vrc6_Apu::write_osc( blip_time_t time, int osc_index, int reg, int data )
{
	require( (unsigned) osc_index < osc_count );
	require( (unsigned) reg < reg_count );

	run_until( time );
	oscs [osc_index].regs [reg] = data;
	notes_changed(); // nt-chiptune-player fork addition (Issue #2453)
}

// nt-chiptune-player fork addition: read-only snapshot of oscillator `index`'s
// raw state, for visualization (see gme_nsf_channel_state in gme.h). Register
// layout matches write_osc()/run_square()/run_saw() above: for the two square
// oscillators (0,1) regs[2] bit 0x80 enables the oscillator (or the "gate" bit
// in regs[0] bit 0x80 forces it on at max volume) and regs[0] bits 0-3 are the
// volume; for the saw oscillator (2) regs[2] bit 0x80 enables it and the
// running accumulator amp approximates loudness (the saw has no discrete
// volume register). period() is shared by all three oscillators.
void Nes_Vrc6_Apu::get_osc_state( int index, gme_nsf_channel_state_t* out ) const
{
	require( (unsigned) index < osc_count );
	memset( out, 0, sizeof *out );
	out->chip_id = 1; // VRC6
	Vrc6_Osc const& osc = oscs[index];
	// nt-chiptune-player (Issue #2453): the keyon is osc_sounding(), shared with the live note's
	// bookkeeping (same expression as before).
	out->enabled = (unsigned char) osc_sounding( index );
	if ( index < 2 )
	{
		bool const gate = (osc.regs[0] & 0x80) != 0;
		out->channel_vol = (unsigned char) (osc.regs[0] & 0x0F);
		// nt-chiptune-player fork addition (Issue #1933): raw duty setting, bits 6-4 of
		// $9000 / $A000 -- the bits run_square() reads. Not meaningful while the "mode"
		// bit (bit 7, `gate` above) forces the output to the constant volume.
		out->duty_valid = (unsigned char) !gate;
		out->duty = (unsigned char) ((osc.regs[0] >> 4) & 7);
	}
	else
	{
		out->channel_vol = (unsigned char)( std::min( osc.amp, 63 ) >> 2 ); // 6-bit accumulator -> 0-15
	}
	out->period = (unsigned short) osc.period();
	out->gain_l = out->gain_r = (short) osc.last_amp;
}

void Nes_Vrc6_Apu::end_frame( blip_time_t time )
{
	if ( time > last_time )
		run_until( time );

	notes_changed(); // nt-chiptune-player fork addition (Issue #2453): the saw's keyon moves while it runs

	assert( last_time >= time );
	last_time -= time;
}

void Nes_Vrc6_Apu::save_state( vrc6_apu_state_t* out ) const
{
	blaarg_static_assert( sizeof (vrc6_apu_state_t) == 20, "VRC APU State layout incorrect!" );
	out->saw_amp = oscs [2].amp;
	for ( int i = 0; i < osc_count; i++ )
	{
		Vrc6_Osc const& osc = oscs [i];
		for ( int r = 0; r < reg_count; r++ )
			out->regs [i] [r] = osc.regs [r];

		out->delays [i] = osc.delay;
		out->phases [i] = osc.phase;
	}
}

void Nes_Vrc6_Apu::load_state( vrc6_apu_state_t const& in )
{
	reset();
	oscs [2].amp = in.saw_amp;
	for ( int i = 0; i < osc_count; i++ )
	{
		Vrc6_Osc& osc = oscs [i];
		for ( int r = 0; r < reg_count; r++ )
			osc.regs [r] = in.regs [i] [r];

		osc.delay = in.delays [i];
		osc.phase = in.phases [i];
	}
	if ( !oscs [2].phase )
		oscs [2].phase = 1;
}

void Nes_Vrc6_Apu::run_square( Vrc6_Osc& osc, blip_time_t end_time )
{
	Blip_Buffer* output = osc.output;
	if ( !output )
		return;
	output->set_modified();

	int volume = osc.regs [0] & 15;
	if ( !(osc.regs [2] & 0x80) )
		volume = 0;

	int gate = osc.regs [0] & 0x80;
	int duty = ((osc.regs [0] >> 4) & 7) + 1;
	int delta = ((gate || osc.phase < duty) ? volume : 0) - osc.last_amp;
	blip_time_t time = last_time;
	if ( delta )
	{
		osc.last_amp += delta;
		square_synth.offset( time, delta, output );
	}

	time += osc.delay;
	osc.delay = 0;
	int period = osc.period();
	if ( volume && !gate && period > 4 )
	{
		if ( time < end_time )
		{
			int phase = osc.phase;

			do
			{
				phase++;
				if ( phase == 16 )
				{
					phase = 0;
					osc.last_amp = volume;
					square_synth.offset( time, volume, output );
				}
				if ( phase == duty )
				{
					osc.last_amp = 0;
					square_synth.offset( time, -volume, output );
				}
				time += period;
			}
			while ( time < end_time );

			osc.phase = phase;
		}
		osc.delay = time - end_time;
	}
}

void Nes_Vrc6_Apu::run_saw( Vrc6_Osc& osc, blip_time_t end_time )
{
	Blip_Buffer* output = osc.output;
	if ( !output )
		return;
	output->set_modified();

	int amp = osc.amp;
	int amp_step = osc.regs [0] & 0x3F;
	blip_time_t time = last_time;
	int last_amp = osc.last_amp;
	if ( !(osc.regs [2] & 0x80) || !(amp_step | amp) )
	{
		osc.delay = 0;
		int delta = (amp >> 3) - last_amp;
		last_amp = amp >> 3;
		saw_synth.offset( time, delta, output );
	}
	else
	{
		time += osc.delay;
		if ( time < end_time )
		{
			int period = osc.period() * 2;
			int phase = osc.phase;

			do
			{
				if ( --phase == 0 )
				{
					phase = 7;
					amp = 0;
				}

				int delta = (amp >> 3) - last_amp;
				if ( delta )
				{
					last_amp = amp >> 3;
					saw_synth.offset( time, delta, output );
				}

				time += period;
				amp = (amp + amp_step) & 0xFF;
			}
			while ( time < end_time );

			osc.phase = phase;
			osc.amp = amp;
		}

		osc.delay = time - end_time;
	}

	osc.last_amp = last_amp;
}


// nt-chiptune-player fork addition (Issue #2453 / ADR 0161): the live note. See the header and
// Nes_Apu.cpp (Issue #2446), whose 2A03 live note this follows.

// The visualization's keyon (get_osc_state's `enabled`): enabled, and for a square the mode bit
// or a non-zero volume, for the saw a non-zero accumulator.
bool Nes_Vrc6_Apu::osc_sounding( int i ) const
{
	Vrc6_Osc const& osc = oscs [i];
	if ( !(osc.regs [2] & 0x80) )
		return false;
	if ( i < 2 )
		return (osc.regs [0] & 0x80) || (osc.regs [0] & 0x0F);
	return osc.amp != 0;
}

void Nes_Vrc6_Apu::offset_level( int i, int delta, Blip_Buffer* buf )
{
	if ( i == 2 )
		saw_synth.offset( last_time, delta, buf );
	else
		square_synth.offset( last_time, delta, buf );
}

// Every field of the live oscillator, as reset() sets the song's (phase 1, accumulator 0).
void Nes_Vrc6_Apu::live_clear_osc()
{
	memset( live_osc.regs, 0, sizeof live_osc.regs );
	live_osc.output = NULL;
	live_osc.delay = 0;
	live_osc.last_amp = 0;
	live_osc.phase = 1;
	live_osc.amp = 0;
}

// Note bookkeeping, run after every write and at the end of every frame (the saw's keyon depends
// on its accumulator, which moves while it runs). It never reaches the output unless a live note
// is used. An oscillator whose output the live note took away comes back at its next note
// (keyon false -> true), from level 0.
void Nes_Vrc6_Apu::notes_changed()
{
	for ( int i = 0; i < osc_count; i++ )
	{
		live_note_t& n = notes [i];
		bool const on = osc_sounding( i );
		if ( on )
		{
			int const v = oscs [i].regs [0] & (i < 2 ? 0x0F : 0x3F);
			if ( !n.on || v > n.max )
				n.max = (unsigned char) v;
			if ( v > n.song_max )
				n.song_max = (unsigned char) v; // Issue #2519
			n.reg0 = oscs [i].regs [0];
			if ( !n.on && (sink_mask >> i & 1) && i != live_ch )
			{
				sink_mask &= ~(1u << i);
				oscs [i].last_amp = 0;
				route_output( i );
			}
		}
		n.on = on;
	}
	if ( live_ch >= 0 )
		live_refresh();
}

// Re-read what the live oscillator follows from the song oscillator (ADR 0161, Issue #2445
// addendum, decisions 2, 2.1 and 4). Square: $x000 (mode, duty, volume) -- the song's own while it
// sounds; while it rests, the duty of its last note with that note's largest volume. Saw: the
// accumulator rate ($B000 bits 0-5), the song's own while it sounds, the largest of its last note
// while it rests. For a key pressed once every voice of the song had rested for 3 seconds
// (live_v6, decided at the press: Issue #2529), a rest takes the largest of all its notes since
// the reset instead (Issue #2519, V6). Silent if the song has not sounded the voice yet (`max` is still 0 then), and a
// square also while the song's current $x000 has the mode bit (constant output). The period is
// the host's.
void Nes_Vrc6_Apu::live_refresh()
{
	Vrc6_Osc const& song = oscs [live_ch];
	live_note_t const& n = notes [live_ch];
	int r0 = 0; // square: volume 0, saw: rate 0 -- silent
	if ( live_period && !(live_ch < 2 && (song.regs [0] & 0x80)) )
	{
		if ( n.on )
			r0 = song.regs [0];
		else if ( live_ch < 2 )
			r0 = (n.reg0 & 0x70) | (live_v6 ? n.song_max : n.max);
		else
			r0 = live_v6 ? n.song_max : n.max;
	}
	int const r = live_period ? live_period - 1 : 0;
	live_osc.regs [0] = (uint8_t) r0;
	live_osc.regs [1] = (uint8_t) (r & 0xFF);
	live_osc.regs [2] = (uint8_t) (live_period ? 0x80 | ((r >> 8) & 0x0F) : 0);
	if ( !live_period )
		live_osc.amp = 0; // a disabled saw holds its accumulator as its output: bring it to zero
}

// Silence the live oscillator: bring what it put in its output back to zero now, then let go.
// The song oscillator stays on the sink until its next note (see notes_changed).
void Nes_Vrc6_Apu::live_stop()
{
	if ( live_osc.output && live_osc.last_amp )
	{
		offset_level( live_ch, -live_osc.last_amp, live_osc.output );
		live_osc.output->set_modified();
	}
	live_ch = -1;
	live_period = 0;
	live_clear_osc();
}

void Nes_Vrc6_Apu::live_output( Blip_Buffer* out )
{
	if ( live_ch < 0 )
		return;
	if ( live_osc.output != out )
	{
		Blip_Buffer* const old = live_osc.output;
		if ( old && live_osc.last_amp )
		{
			offset_level( live_ch, -live_osc.last_amp, old );
			old->set_modified();
		}
		live_osc.last_amp = 0;
		live_osc.output = out;
	}
	live_refresh();
}

void Nes_Vrc6_Apu::live_set( int index, int period, Blip_Buffer* out )
{
	if ( !sink || (unsigned) index >= (unsigned) osc_count )
		index = -1;

	// Issue #2529: a key press -- every call with a period, also the same period again -- decides
	// the rest volume of the live note until the next one (see live_refresh()).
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
			// The song oscillator stops sounding: bring what it put in its output back to zero,
			// then let it run on into the sink with the same state it would have had.
			Vrc6_Osc& song = oscs [index];
			if ( song.output && song.last_amp )
			{
				offset_level( index, -song.last_amp, song.output );
				song.output->set_modified();
			}
			sink_mask |= 1u << index;
			route_output( index );
		}

		live_ch = index;
		live_clear_osc();
		live_osc.output = out;
	}
	else if ( index < 0 )
	{
		return;
	}

	// A press or a new note: only the period changes (the phase does not restart, so there is no
	// click; ADR 0161, Issue #2445 addendum, decision 1.5).
	live_period = period;
	live_output( out );
}
