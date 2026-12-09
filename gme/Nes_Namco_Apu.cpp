// Nes_Snd_Emu 0.1.8. http://www.slack.net/~ant/
// Modified 2026-09-12 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md
// Modified 2026-12-09 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md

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
	bool const in_active_range = index >= osc_count - active_oscs;
	const uint8_t* osc_reg = &reg [index * 8 + 0x40];
	int const volume = osc_reg [7] & 15;
	bool const freq_gate = (osc_reg [4] & 0xE0) != 0;
	int32_t const freq = (osc_reg [4] & 3) * 0x10000 + osc_reg [2] * 0x100L + osc_reg [0];
	// mirrors run_until()'s `if ( freq < 64 * active_oscs ) continue;` guard.
	bool const freq_above_floor = freq >= 64 * active_oscs;

	out->enabled = (unsigned char)
		(in_active_range && freq_gate && volume != 0 && freq_above_floor);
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

