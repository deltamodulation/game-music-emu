// Nes_Snd_Emu 0.1.8. http://www.slack.net/~ant/
// Modified 2026-09-12 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md
// Modified 2026-12-08 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md
// Modified 2026-12-09 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md
// Modified 2026-12-12 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md
// Modified 2026-12-13 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md

#include "Nes_Namco_Apu.h"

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

Nes_Namco_Apu::Nes_Namco_Apu()
{
	// nt-chiptune-player fork addition (Issue #2457): no live note; set before output(), which
	// routes through sink_mask. reset() below sets the rest.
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

void Nes_Namco_Apu::reset()
{
	last_time = 0;
	addr_reg = 0;

	int i;
	for ( i = 0; i < reg_count; i++ )
		reg [i] = 0;

	for ( i = 0; i < osc_count; i++ )
	{
		Namco_Osc& osc = oscs [i];
		osc.delay = 0;
		osc.last_amp = 0;
		osc.wave_pos = 0;
	}

	// nt-chiptune-player fork addition (Issue #2457): a restart drops the live note and puts the
	// song's channels back on their own outputs. Nothing changes unless a live note was used.
	live_ch = -1;
	live_period = 0;
	if ( sink_mask )
	{
		sink_mask = 0;
		for ( i = 0; i < osc_count; i++ )
			route_output( i );
	}
	memset( notes, 0, sizeof notes );
	long_rest = false; // Issue #2519
	live_v6 = false;   // Issue #2529
	live_clear();
}

void Nes_Namco_Apu::output( Blip_Buffer* buf )
{
	for ( int i = 0; i < osc_count; i++ )
		osc_output( i, buf );
}

/*
void Nes_Namco_Apu::reflect_state( Tagged_Data& data )
{
	reflect_int16( data, BLARGG_4CHAR('A','D','D','R'), &addr_reg );

	static const char hex [17] = "0123456789ABCDEF";
	int i;
	for ( i = 0; i < reg_count; i++ )
		reflect_int16( data, 'RG\0\0' + hex [i >> 4] * 0x100 + hex [i & 15], &reg [i] );

	for ( i = 0; i < osc_count; i++ )
	{
		reflect_int32( data, BLARGG_4CHAR('D','L','Y','0') + i, &oscs [i].delay );
		reflect_int16( data, BLARGG_4CHAR('P','O','S','0') + i, &oscs [i].wave_pos );
	}
}
*/

void Nes_Namco_Apu::end_frame( blip_time_t time )
{
	if ( time > last_time )
		run_until( time );

	assert( last_time >= time );
	last_time -= time;
}

void Nes_Namco_Apu::run_until( blip_time_t nes_end_time )
{
	int active_oscs = (reg [0x7F] >> 4 & 7) + 1;
	for ( int i = osc_count - active_oscs; i < osc_count; i++ )
	{
		Namco_Osc& osc = oscs [i];
		Blip_Buffer* output = osc.output;
		if ( !output )
			continue;
		output->set_modified();

		blip_resampled_time_t time =
				output->resampled_time( last_time ) + osc.delay;
		blip_resampled_time_t end_time = output->resampled_time( nes_end_time );
		osc.delay = 0;
		if ( time < end_time )
		{
			const uint8_t* osc_reg = &reg [i * 8 + 0x40];
			if ( !(osc_reg [4] & 0xE0) )
				continue;

			int volume = osc_reg [7] & 15;
			if ( !volume )
				continue;

			int32_t freq = (osc_reg [4] & 3) * 0x10000 + osc_reg [2] * 0x100L + osc_reg [0];
			if ( freq < 64 * active_oscs )
				continue; // prevent low frequencies from excessively delaying freq changes
			blip_resampled_time_t period =
					output->resampled_duration( 983040 ) / freq * active_oscs;

			int wave_size = 32 - (osc_reg [4] >> 2 & 7) * 4;
			if ( !wave_size )
				continue;

			int last_amp = osc.last_amp;
			int wave_pos = osc.wave_pos;

			do
			{
				// read wave sample
				// 波形 RAM は 256 ニブル。位置は 8 ビットで回り込む (nt-chiptune-player#2452)
				int addr = (wave_pos + osc_reg [6]) & 0xFF;
				int sample = reg [addr >> 1] >> (addr << 2 & 4);
				wave_pos++;
				sample = (sample & 15) * volume;

				// output impulse if amplitude changed
				int delta = sample - last_amp;
				if ( delta )
				{
					last_amp = sample;
					synth.offset_resampled( time, delta, output );
				}

				// next sample
				time += period;
				if ( wave_pos >= wave_size )
					wave_pos = 0;
			}
			while ( time < end_time );

			osc.wave_pos = wave_pos;
			osc.last_amp = last_amp;
		}
		osc.delay = time - end_time;
	}

	if ( live_ch >= 0 )
		run_live( nes_end_time ); // nt-chiptune-player (Issue #2457)

	last_time = nes_end_time;
}

// nt-chiptune-player fork addition: see Nes_Namco_Apu.h. Issue #572 replaced
// the earlier last_amp-based enabled/channel_vol heuristic with a direct
// decode of the same RAM registers run_until() reads (osc_reg[4]&0xE0 gate,
// osc_reg[7]&15 volume, reg[0x7F] active-channel count, and the same
// `freq < 64*active_oscs` low-frequency skip run_until() applies) --
// run_until() only ever updates oscs[i] for i in
// [osc_count-active_oscs, osc_count), so any index outside that range holds
// a stale last_amp from whenever it was last active and must be reported
// disabled regardless of that stale value (this was the "level meter stuck" /
// "silent channel still lit" bug). PR #573 review Round 1 M-4: the low-freq
// skip is folded into `enabled` too, since run_until() also produces no
// output for a channel whose freq falls below that threshold.
// Issue #569's period decode is unchanged: the same chip-independent
// "normalized period N" convention as Nes_Vrc7_Apu (hz = nes_cpu_clock/(N+1)).
// Frequency/wave-size decode mirrors run_until() above exactly (same osc_reg
// layout, active_oscs count, wave_size formula) -- nes_cpu_clock cancels out
// of the ratio the same way it does for FDS, so no clock constant is needed
// here either.
void Nes_Namco_Apu::get_osc_state( int index, gme_nsf_channel_state_t* out ) const
{
	require( (unsigned) index < osc_count );
	memset( out, 0, sizeof *out );
	out->chip_id = 4; // N163 (Namco 106)
	Namco_Osc const& osc = oscs[index];

	int const active_oscs = (reg [0x7F] >> 4 & 7) + 1;
	const uint8_t* osc_reg = &reg [index * 8 + 0x40];
	int const volume = osc_reg [7] & 15;
	int32_t const freq = (osc_reg [4] & 3) * 0x10000 + osc_reg [2] * 0x100L + osc_reg [0];

	out->enabled = (unsigned char) osc_sounding( index ); // Issue #2457: shared with notes_changed
	out->channel_vol = out->enabled ? (unsigned char) volume : 0;
	out->period = 0;
	if ( out->enabled )
	{
		int const wave_size = 32 - (osc_reg [4] >> 2 & 7) * 4;
		// wave_size = 32 - (bits)*4 has a structural minimum of 4 (bits max 7),
		// so `wave_size != 0` can never actually fail -- kept only to mirror the
		// same defensive shape run_until() above already uses for the identical
		// expression (PR #570 review round 1 SEC-L-1: confirmed unreachable, not
		// a real guard). `freq != 0` is likewise unreachable here since
		// `out->enabled` (guarding this whole block) already implies
		// `freq >= 64 * active_oscs >= 64` (PR #573 review Round 2 L-5) -- kept
		// for the same mirror-run_until()-shape reason as `wave_size != 0`.
		if ( freq != 0 && wave_size != 0 )
		{
			double const ratio = 983040.0 * active_oscs * wave_size / (double) freq;
			long norm = (long) (ratio + 0.5) - 1;
			if ( norm < 0 )     norm = 0;
			if ( norm > 65535 ) norm = 65535;
			out->period = (unsigned short) norm;
		}
	}
	out->gain_l = out->gain_r = out->enabled ? osc.last_amp : 0;
}


// nt-chiptune-player fork addition (Issue #2457 / ADR 0161): the live note. See the header and
// Nes_Apu.cpp (Issue #2446), whose 2A03 live note this follows.

// The keyon of channel `index` (the visualization's keyon, get_osc_state's enabled): in the active
// range, the wave-length gate ($4x bits 5-7) set, a volume, and run_until()'s low-frequency floor.
bool Nes_Namco_Apu::osc_sounding( int index ) const
{
	int const active_oscs = (reg [0x7F] >> 4 & 7) + 1;
	const uint8_t* osc_reg = &reg [index * 8 + 0x40];
	int32_t const freq = (osc_reg [4] & 3) * 0x10000 + osc_reg [2] * 0x100L + osc_reg [0];
	// mirrors run_until()'s `if ( freq < 64 * active_oscs ) continue;` guard.
	return index >= osc_count - active_oscs && (osc_reg [4] & 0xE0) && (osc_reg [7] & 15) &&
			freq >= 64 * active_oscs;
}

// Note bookkeeping, run after every write (the keyon only changes on a write). It never reaches the
// output unless a live note is used. A channel whose output the live note took away comes back at
// its next note (keyon false -> true), from level 0 (what was in its output was brought to 0 when
// it was taken away).
void Nes_Namco_Apu::notes_changed()
{
	for ( int i = 0; i < osc_count; i++ )
	{
		live_note_t& n = notes [i];
		bool const on = osc_sounding( i );
		if ( on )
		{
			int const v = reg [i * 8 + 0x47] & 15;
			if ( !n.on || v > n.max )
				n.max = (unsigned char) v;
			if ( v > n.song_max )
				n.song_max = (unsigned char) v; // Issue #2519
			if ( !n.on && (sink_mask >> i & 1) && i != live_ch )
			{
				sink_mask &= ~(1u << i);
				oscs [i].last_amp = 0;
				route_output( i );
			}
		}
		n.on = on;
	}
}

// The live note's oscillator up to `nes_end_time`, the same way run_until() runs a channel: the
// song's wave length, wave place and wave RAM, and the song's volume while the song's note sounds,
// else the largest volume of its last note (ADR 0161, Issue #2445 addendum, decision 2, V2; 0
// before the song has sounded the channel) -- or, for a key pressed once every voice of the song
// had rested for 3 seconds (live_v6, decided at the press: Issue #2529), the largest volume of its
// notes since the reset (Issue #2519, V6). Its frequency is the normalized period back to 18
// bits with the channel count and wave length of now (the inverse of get_osc_state's
// N = round(983040 * active * length / freq) - 1, rounded); a frequency the song's channel could
// not play (above 0x3FFFF, or below run_until()'s floor of 64 * active) is silent. The nibble
// address wraps at 8 bits (inside the 128-byte RAM, as on the chip), and the position is brought
// inside the wave length of now before it is read.
void Nes_Namco_Apu::run_live( blip_time_t nes_end_time )
{
	Namco_Osc& osc = live_osc;
	Blip_Buffer* const output = osc.output;
	if ( !output )
		return;
	output->set_modified();

	int const active_oscs = (reg [0x7F] >> 4 & 7) + 1;
	const uint8_t* osc_reg = &reg [live_ch * 8 + 0x40];
	int const wave_size = 32 - (osc_reg [4] >> 2 & 7) * 4;
	live_note_t const& n = notes [live_ch];
	int const volume = n.on ? (osc_reg [7] & 15) : (live_v6 ? n.song_max : n.max);
	int32_t freq = 0;
	if ( live_period > 0 && wave_size > 0 )
	{
		int32_t const f = (983040L * active_oscs * wave_size * 2 + (live_period + 1)) / (2L * (live_period + 1));
		if ( f >= 64 * active_oscs && f <= 0x3FFFF )
			freq = f;
	}

	blip_resampled_time_t time = output->resampled_time( last_time ) + osc.delay;
	blip_resampled_time_t const end_time = output->resampled_time( nes_end_time );
	osc.delay = 0;
	if ( !freq || !volume )
	{
		// silent: bring what it put in its output back to zero
		if ( osc.last_amp )
		{
			synth.offset( last_time, -osc.last_amp, output );
			osc.last_amp = 0;
		}
		return;
	}
	blip_resampled_time_t const period = output->resampled_duration( 983040 ) / freq * active_oscs;

	int last_amp = osc.last_amp;
	int wave_pos = osc.wave_pos;
	if ( wave_pos >= wave_size ) wave_pos %= wave_size;
	while ( time < end_time )
	{
		int const addr = (wave_pos + osc_reg [6]) & 0xFF;
		int sample = reg [addr >> 1] >> (addr << 2 & 4);
		wave_pos++;
		sample = (sample & 15) * volume;
		int const delta = sample - last_amp;
		if ( delta )
		{
			last_amp = sample;
			synth.offset_resampled( time, delta, output );
		}
		time += period;
		if ( wave_pos >= wave_size )
			wave_pos = 0;
	}
	osc.wave_pos = (short) wave_pos;
	osc.last_amp = (short) last_amp;
	osc.delay = time - end_time;
}

// Every field of the live oscillator, as reset() sets the song's.
void Nes_Namco_Apu::live_clear()
{
	live_osc.delay = 0;
	live_osc.output = NULL;
	live_osc.last_amp = 0;
	live_osc.wave_pos = 0;
}

// Silence the live oscillator: bring what it put in its output back to zero now, then let go. The
// song's channel stays on the sink until its next note (see notes_changed).
void Nes_Namco_Apu::live_stop()
{
	if ( live_osc.output && live_osc.last_amp )
	{
		synth.offset( last_time, -live_osc.last_amp, live_osc.output );
		live_osc.output->set_modified();
	}
	live_ch = -1;
	live_period = 0;
	live_clear();
}

void Nes_Namco_Apu::live_output( Blip_Buffer* out )
{
	if ( live_ch < 0 || live_osc.output == out )
		return;
	if ( live_osc.output && live_osc.last_amp )
	{
		synth.offset( last_time, -live_osc.last_amp, live_osc.output );
		live_osc.output->set_modified();
	}
	live_osc.last_amp = 0;
	live_osc.output = out;
}

void Nes_Namco_Apu::live_set( int index, int period, Blip_Buffer* out )
{
	if ( !sink || (unsigned) index >= (unsigned) osc_count )
		index = -1;
	if ( period < 0 || period > 0xFFFF )
		period = 0;

	// Issue #2529: a key press -- every call with a period, also the same period again -- decides
	// the rest volume of the live note until the next one (see run_live()).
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
			// The song's channel stops sounding: bring what it put in its output back to zero,
			// then let it run on into the sink with the same state it would have had.
			Namco_Osc& song = oscs [index];
			if ( song.output && song.last_amp )
			{
				synth.offset( last_time, -song.last_amp, song.output );
				song.output->set_modified();
			}
			sink_mask |= 1u << index;
			route_output( index );
		}

		live_ch = index;
		live_clear();
		live_osc.output = out;
	}
	live_period = period;
	live_output( out );
}
