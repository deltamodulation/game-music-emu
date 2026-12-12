// Game_Music_Emu https://bitbucket.org/mpyne/game-music-emu/
// Modified 2026-09-12, 2026-12-08 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md
// Modified 2026-12-12 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md
// Modified 2026-12-13 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md

#include "Nes_Fme7_Apu.h"

#include <string.h>
#include "blargg_source.h"

// nt-chiptune-player fork addition: read-only snapshot of oscillator `index`'s
// raw state, for visualization (see gme_nsf_channel_state in gme.h). regs[7]
// holds the tone/noise disable bits (bit=1 disables) per channel; regs[8+i]
// bits 0-3 select amp_table[] (see run_until() above) when the channel isn't
// in fixed-envelope mode (bit 4 of regs[8+i]); period is regs[2i]/regs[2i+1]
// (12-bit) per run_until()'s tone generator. S5B ("Sunsoft 5B", the extended
// FME-7 variant used by some NSFs) shares this exact register layout.
void Nes_Fme7_Apu::get_osc_state( int index, gme_nsf_channel_state_t* out ) const
{
	require( (unsigned) index < osc_count );
	memset( out, 0, sizeof *out );
	out->chip_id = 5; // S5B (Sunsoft FME-7)
	int const mode = regs[7] >> index;
	int const vol_mode = regs[010 + index];
	bool const tone_on = !(mode & 1);
	bool const noise_on_bit = !(mode & 8);
	// nt-chiptune-player (Issue #2454): the keyon is osc_sounding(), shared with the live note's
	// bookkeeping (same expression as before: tone or noise on, and amp_table [volume] != 0).
	out->enabled = (unsigned char) osc_sounding( index );
	out->noise_on = (unsigned char) (noise_on_bit && !tone_on);
	out->channel_vol = (unsigned char) ((vol_mode & 0x0F));
	out->period = (unsigned short) (regs[2 * index] + (regs[2 * index + 1] & 0x0F) * 0x100);
	out->gain_l = out->gain_r = (short) oscs[index].last_amp;
}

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

void Nes_Fme7_Apu::reset()
{
	last_time = 0;

	// nt-chiptune-player fork addition (Issue #2454): a restart drops the live note and puts every
	// tone back on its own output. Nothing changes unless a live note was used.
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
	live_clear();

	for ( int i = 0; i < osc_count; i++ )
		oscs [i].last_amp = 0;

	fme7_apu_state_t* state = this;
	memset( state, 0, sizeof *state );
}

unsigned char const Nes_Fme7_Apu::amp_table [16] =
{
	#define ENTRY( n ) (unsigned char) (n * amp_range + 0.5)
	ENTRY(0.0000), ENTRY(0.0078), ENTRY(0.0110), ENTRY(0.0156),
	ENTRY(0.0221), ENTRY(0.0312), ENTRY(0.0441), ENTRY(0.0624),
	ENTRY(0.0883), ENTRY(0.1249), ENTRY(0.1766), ENTRY(0.2498),
	ENTRY(0.3534), ENTRY(0.4998), ENTRY(0.7070), ENTRY(1.0000)
	#undef ENTRY
};

void Nes_Fme7_Apu::run_until( blip_time_t end_time )
{
	require( end_time >= last_time );

	for ( int index = 0; index < osc_count; index++ )
	{
		int mode = regs [7] >> index;
		int vol_mode = regs [010 + index];
		int volume = amp_table [vol_mode & 0x0F];

		Blip_Buffer* const osc_output = oscs [index].output;
		if ( !osc_output )
			continue;

		// check for unsupported mode
		#ifndef NDEBUG
			if ( (mode & 011) <= 001 && vol_mode & 0x1F )
				debug_printf( "FME7 used unimplemented sound mode: %02X, vol_mode: %02X\n",
						mode, vol_mode & 0x1F );
		#endif

		if ( (mode & 001) | (vol_mode & 0x10) )
			volume = 0; // noise and envelope aren't supported

		// nt-chiptune-player (Issue #2454): the rest of the loop moved to run_tone() unchanged
		run_tone( osc_output, volume, (regs [index * 2 + 1] & 0x0F) * 0x100 + regs [index * 2],
				oscs [index].last_amp, phases [index], delays [index], end_time );
	}

	// nt-chiptune-player fork addition (Issue #2454): the live note's tone
	if ( live_ch >= 0 )
		run_tone( live_out, amp_table [live_vol], live_period, live_last_amp, live_phase, live_delay, end_time );

	last_time = end_time;
}

// nt-chiptune-player (Issue #2454): upstream's run_until() loop body for one tone, from the period
// on (`reg_period` = the 12-bit tone period, `volume` = amp_table [] or 0). Same arithmetic.
void Nes_Fme7_Apu::run_tone( Blip_Buffer* osc_output, int volume, unsigned reg_period, int& last_amp,
		uint8_t& phase, uint16_t& delay, blip_time_t end_time )
{
	if ( !osc_output )
		return;
	osc_output->set_modified();

	// period
	int const period_factor = 16;
	unsigned period = reg_period * period_factor;
	if ( period < 50 ) // around 22 kHz
	{
		volume = 0;
		if ( !period ) // on my AY-3-8910A, period doesn't have extra one added
			period = period_factor;
	}

	// current amplitude
	int amp = volume;
	if ( !phase )
		amp = 0;
	{
		int delta = amp - last_amp;
		if ( delta )
		{
			last_amp = amp;
			synth.offset( last_time, delta, osc_output );
		}
	}

	blip_time_t time = last_time + delay;
	if ( time < end_time )
	{
		int delta = amp * 2 - volume;
		if ( volume )
		{
			do
			{
				delta = -delta;
				synth.offset_inline( time, delta, osc_output );
				time += period;
			}
			while ( time < end_time );

			last_amp = (delta + volume) >> 1;
			phase = (delta > 0);
		}
		else
		{
			// maintain phase when silent
			int count = (end_time - time + period - 1) / period;
			phase ^= count & 1;
			time += (int32_t) count * period;
		}
	}

	delay = time - end_time;
}

// nt-chiptune-player fork addition (Issue #2454 / ADR 0161): the live note. See the header and
// Nes_Vrc6_Apu.cpp (Issue #2453), whose live note this follows.

// The visualization's keyon (get_osc_state's `enabled`): the tone or the noise enabled in the
// mixer, and a non-zero volume.
bool Nes_Fme7_Apu::osc_sounding( int i ) const
{
	int const mode = regs [7] >> i;
	bool const tone_on = !(mode & 1);
	bool const noise_on = !(mode & 8);
	return (tone_on || noise_on) && amp_table [regs [010 + i] & 0x0F] != 0;
}

// Every field of the live tone, as reset() sets the song's (phase 0, delay 0, level 0).
void Nes_Fme7_Apu::live_clear()
{
	live_vol = 0;
	live_out = NULL;
	live_last_amp = 0;
	live_phase = 0;
	live_delay = 0;
}

// Note bookkeeping, run after every register write (the keyon depends on the registers only). It
// never reaches the output unless a live note is used. A tone whose output the live note took away
// comes back at its next note (keyon false -> true), from level 0.
void Nes_Fme7_Apu::notes_changed()
{
	for ( int i = 0; i < osc_count; i++ )
	{
		live_note_t& n = notes [i];
		bool const on = osc_sounding( i );
		if ( on )
		{
			int const v = regs [010 + i] & 0x0F;
			if ( !n.on || v > n.max )
				n.max = (unsigned char) v;
			if ( !(regs [010 + i] & 0x10) && v > n.song_max )
				n.song_max = (unsigned char) v; // Issue #2519: not in envelope mode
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

// Re-read the volume the live tone follows from the song's tone (ADR 0161, Issue #2445 addendum,
// decisions 2 and 4): the song's own volume while it sounds, the largest of its last note while it
// rests -- or, for a key pressed once every voice of the song had rested for 3 seconds (live_v6,
// decided at the press: Issue #2529), the largest volume since the reset of its notes not in
// envelope mode (Issue #2519, V6). Silent if the song has not sounded the tone yet (`max` is still 0 then), and while the
// song's tone is noise only (tone off, noise on in the mixer) or in envelope mode (volume bit 4):
// libgme plays neither noise nor envelope. The period is the host's.
void Nes_Fme7_Apu::live_refresh()
{
	live_note_t const& n = notes [live_ch];
	int const mode = regs [7] >> live_ch;
	int const vol_mode = regs [010 + live_ch];
	bool const noise_only = (mode & 001) && !(mode & 010);
	bool const envelope = (vol_mode & 0x10) != 0;
	int v = 0;
	if ( live_period && !noise_only && !envelope )
		v = n.on ? (vol_mode & 0x0F) : (live_v6 ? n.song_max : n.max);
	live_vol = v;
}

// Silence the live tone: bring what it put in its output back to zero now, then let go. The song's
// tone stays on the sink until its next note (see notes_changed).
void Nes_Fme7_Apu::live_stop()
{
	if ( live_out && live_last_amp )
	{
		synth.offset( last_time, -live_last_amp, live_out );
		live_out->set_modified();
	}
	live_ch = -1;
	live_period = 0;
	live_clear();
}

void Nes_Fme7_Apu::live_output( Blip_Buffer* out )
{
	if ( live_ch < 0 )
		return;
	if ( live_out != out )
	{
		Blip_Buffer* const old = live_out;
		if ( old && live_last_amp )
		{
			synth.offset( last_time, -live_last_amp, old );
			old->set_modified();
		}
		live_last_amp = 0;
		live_out = out;
	}
	live_refresh();
}

void Nes_Fme7_Apu::live_set( int index, int period, Blip_Buffer* out )
{
	if ( !sink || (unsigned) index >= (unsigned) osc_count )
		index = -1;

	// Issue #2529: a key press -- every call with a period, also the same period again -- decides
	// the rest volume of the live tone until the next one (see live_refresh()).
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
			// The song's tone stops sounding: bring what it put in its output back to zero, then
			// let it run on into the sink with the same state it would have had.
			if ( oscs [index].output && oscs [index].last_amp )
			{
				synth.offset( last_time, -oscs [index].last_amp, oscs [index].output );
				oscs [index].output->set_modified();
			}
			sink_mask |= 1u << index;
			route_output( index );
		}

		live_ch = index;
		live_clear();
		live_out = out;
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

