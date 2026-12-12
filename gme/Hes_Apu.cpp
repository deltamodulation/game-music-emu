// Game_Music_Emu https://bitbucket.org/mpyne/game-music-emu/
// Modified 2026-08-17, 2026-08-19, 2026-12-04, 2026-12-12, 2026-12-13 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md

#include "Hes_Apu.h"

#include <string.h>

/* Copyright (C) 2006 Shay Green. This module is free software; you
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

static bool const center_waves = true; // reduces asymmetry and clamping when starting notes

Hes_Apu::Hes_Apu()
{
	Hes_Osc* osc = &oscs [osc_count];
	do
	{
		osc--;
		osc->outputs [0] = 0;
		osc->outputs [1] = 0;
		osc->chans [0] = 0;
		osc->chans [1] = 0;
		osc->chans [2] = 0;
	}
	while ( osc != oscs );

	// nt-chiptune-player fork addition (Issue #2391)
	memset( &live_osc, 0, offsetof (Hes_Osc,outputs) );
	live_osc.outputs [0] = 0;
	live_osc.outputs [1] = 0;
	live_osc.chans [0] = 0;
	live_osc.chans [1] = 0;
	live_osc.chans [2] = 0;
	live_osc.noise_lfsr = 1;
	live_ch = -1;
	live_period = 0;
	sink_mask = 0;
	sink = 0;
	long_rest = false;
	live_v6 = false;

	reset();
}

void Hes_Apu::reset()
{
	latch   = 0;
	balance = 0xFF;

	Hes_Osc* osc = &oscs [osc_count];
	do
	{
		osc--;
		memset( osc, 0, offsetof (Hes_Osc,outputs) );
		osc->noise_lfsr = 1;
		osc->control    = 0x40;
		osc->balance    = 0xFF;
		osc->pan_keep   = 0xFF; // nt-chiptune-player fork addition (Issue #2519)
		osc->snap_keep  = 0xFF;
	}
	while ( osc != oscs );

	// nt-chiptune-player fork addition (Issue #2391): a restart drops the live note. Voices
	// still routed to the sink go back to their real outputs; the volumes are 0 here, so
	// this is the same routing balance_changed() would pick. Not reached (no change at all)
	// unless a live note was used.
	live_ch = -1;
	live_period = 0;
	long_rest = false; // Issue #2519
	live_v6 = false;   // Issue #2529
	memset( &live_osc, 0, offsetof (Hes_Osc,outputs) );
	live_osc.outputs [0] = 0;
	live_osc.outputs [1] = 0;
	live_osc.noise_lfsr = 1;
	if ( sink_mask )
	{
		unsigned mask = sink_mask;
		sink_mask = 0;
		for ( int i = 0; i < osc_count; i++ )
			if ( mask >> i & 1 )
				route_outputs( oscs [i] );
	}
}

void Hes_Apu::osc_output( int index, Blip_Buffer* center, Blip_Buffer* left, Blip_Buffer* right )
{
	require( (unsigned) index < osc_count );
	oscs [index].chans [0] = center;
	oscs [index].chans [1] = left;
	oscs [index].chans [2] = right;

	Hes_Osc* osc = &oscs [osc_count];
	do
	{
		osc--;
		balance_changed( *osc );
	}
	while ( osc != oscs );
}

void Hes_Osc::run_until( synth_t& synth_, blip_time_t end_time )
{
	Blip_Buffer* const osc_outputs_0 = outputs [0]; // cache often-used values
	if ( osc_outputs_0 && control & 0x80 )
	{
		int dac = this->dac;

		int const volume_0 = volume [0];
		{
			int delta = dac * volume_0 - last_amp [0];
			if ( delta )
				synth_.offset( last_time, delta, osc_outputs_0 );
			osc_outputs_0->set_modified();
		}

		Blip_Buffer* const osc_outputs_1 = outputs [1];
		int const volume_1 = volume [1];
		if ( osc_outputs_1 )
		{
			int delta = dac * volume_1 - last_amp [1];
			if ( delta )
				synth_.offset( last_time, delta, osc_outputs_1 );
			osc_outputs_1->set_modified();
		}

		blip_time_t time = last_time + delay;
		if ( time < end_time )
		{
			if ( noise & 0x80 )
			{
				if ( volume_0 | volume_1 )
				{
					// noise
					int const period = (32 - (noise & 0x1F)) * 64; // TODO: correct?
					unsigned noise_lfsr = this->noise_lfsr;
					do
					{
						int new_dac = 0x1F & uMinus(noise_lfsr >> 1 & 1);
						// Implemented using "Galios configuration"
						// TODO: find correct LFSR algorithm
						noise_lfsr = (noise_lfsr >> 1) ^ (0xE008 & uMinus(noise_lfsr & 1));
						//noise_lfsr = (noise_lfsr >> 1) ^ (0x6000 & -(noise_lfsr & 1));
						int delta = new_dac - dac;
						if ( delta )
						{
							dac = new_dac;
							synth_.offset( time, delta * volume_0, osc_outputs_0 );
							if ( osc_outputs_1 )
								synth_.offset( time, delta * volume_1, osc_outputs_1 );
						}
						time += period;
					}
					while ( time < end_time );

					this->noise_lfsr = noise_lfsr;
					assert( noise_lfsr );
				}
			}
			else if ( !(control & 0x40) )
			{
				// wave
				int phase = (this->phase + 1) & 0x1F; // pre-advance for optimal inner loop
				int period = this->period * 2;
				if ( period >= 14 && (volume_0 | volume_1) )
				{
					do
					{
						int new_dac = wave [phase];
						phase = (phase + 1) & 0x1F;
						int delta = new_dac - dac;
						if ( delta )
						{
							dac = new_dac;
							synth_.offset( time, delta * volume_0, osc_outputs_0 );
							if ( osc_outputs_1 )
								synth_.offset( time, delta * volume_1, osc_outputs_1 );
						}
						time += period;
					}
					while ( time < end_time );
				}
				else
				{
					if ( !period )
					{
						// TODO: Gekisha Boy assumes that period = 0 silences wave
						//period = 0x1000 * 2;
						period = 1;
						//if ( !(volume_0 | volume_1) )
						//  debug_printf( "Used period 0\n" );
					}
					// maintain phase when silent
					int32_t count = (end_time - time + period - 1) / period;
					phase += count; // phase will be masked below
					time += count * period;
				}
				this->phase = (phase - 1) & 0x1F; // undo pre-advance
			}
		}
		time -= end_time;
		if ( time < 0 )
			time = 0;
		delay = time;

		this->dac = dac;
		last_amp [0] = dac * volume_0;
		last_amp [1] = dac * volume_1;
	}
	last_time = end_time;
}

// nt-chiptune-player fork addition (Issue #2391): the gain table and the gain computation of
// balance_changed() moved out unchanged so the live oscillator computes its gain the same way.
static short const log_table [32] = { // ~1.5 db per step
	#define ENTRY( factor ) short (factor * Hes_Osc::amp_range / 31.0 + 0.5)
	ENTRY( 0.000000 ),ENTRY( 0.005524 ),ENTRY( 0.006570 ),ENTRY( 0.007813 ),
	ENTRY( 0.009291 ),ENTRY( 0.011049 ),ENTRY( 0.013139 ),ENTRY( 0.015625 ),
	ENTRY( 0.018581 ),ENTRY( 0.022097 ),ENTRY( 0.026278 ),ENTRY( 0.031250 ),
	ENTRY( 0.037163 ),ENTRY( 0.044194 ),ENTRY( 0.052556 ),ENTRY( 0.062500 ),
	ENTRY( 0.074325 ),ENTRY( 0.088388 ),ENTRY( 0.105112 ),ENTRY( 0.125000 ),
	ENTRY( 0.148651 ),ENTRY( 0.176777 ),ENTRY( 0.210224 ),ENTRY( 0.250000 ),
	ENTRY( 0.297302 ),ENTRY( 0.353553 ),ENTRY( 0.420448 ),ENTRY( 0.500000 ),
	ENTRY( 0.594604 ),ENTRY( 0.707107 ),ENTRY( 0.840896 ),ENTRY( 1.000000 ),
	#undef ENTRY
};

static void osc_gains( int channel_volume, int osc_balance, int global_balance, int* left_out, int* right_out )
{
	int vol = channel_volume - 0x1E * 2;

	int left  = vol + (osc_balance >> 3 & 0x1E) + (global_balance >> 3 & 0x1E);
	if ( left  < 0 ) left  = 0;

	int right = vol + (osc_balance << 1 & 0x1E) + (global_balance << 1 & 0x1E);
	if ( right < 0 ) right = 0;

	*left_out  = log_table [left ];
	*right_out = log_table [right];
}

void Hes_Apu::balance_changed( Hes_Osc& osc )
{
	int left, right;
	osc_gains( osc.control & 0x1F, osc.balance, balance, &left, &right );

	if ( center_waves )
	{
		osc.last_amp [0] += (left  - osc.volume [0]) * 16;
		osc.last_amp [1] += (right - osc.volume [1]) * 16;
	}

	osc.volume [0] = left;
	osc.volume [1] = right;
	osc.bal_snap   = balance;

	note_changed( osc );
	route_outputs( osc );
}

// nt-chiptune-player fork addition (Issue #2391): the output routing that used to be inline in
// balance_changed() (same choice: centered voices use the center buffer, panned ones left/right).
// A voice in sink_mask writes into the sink instead -- but only where it would have had an
// output at all, so a muted voice stays frozen exactly as upstream does.
void Hes_Apu::route_outputs( Hes_Osc& osc )
{
	// optimizing for the common case of being centered also allows easy
	// panning using Effects_Buffer
	osc.outputs [0] = osc.chans [0]; // center
	osc.outputs [1] = 0;
	if ( osc.volume [0] != osc.volume [1] )
	{
		osc.outputs [0] = osc.chans [1]; // left
		osc.outputs [1] = osc.chans [2]; // right
	}

	if ( sink_mask >> (&osc - oscs) & 1 )
	{
		if ( osc.outputs [0] ) osc.outputs [0] = sink;
		if ( osc.outputs [1] ) osc.outputs [1] = sink;
	}
}

// nt-chiptune-player fork addition (Issue #2391): note bookkeeping, run after every recomputation
// of a voice's gain. `on` is the visualization's keyon. A voice whose output the live note took
// away comes back at its next note (on goes false -> true), at the center-waves baseline so the
// real buffer, which was brought to zero when the live note took the voice, sees a clean start.
// nt-chiptune-player (Issue #2519): also the bookkeeping of the live note's rests -- the largest
// volume since the reset, whether the note had DDA mode on, and the last non-zero pan / global
// balance. Recorded on every recomputation, whether the voice sounds or not.
// nt-chiptune-player (Issue #2529): the largest volume since the reset counts only a voice that
// sounds in wave mode at that moment (neither DDA, control bit 6, nor noise, noise bit 7).
void Hes_Apu::note_changed( Hes_Osc& osc )
{
	bool on = (osc.control & 0x80) && (osc.volume [0] | osc.volume [1]);
	if ( on )
	{
		if ( !osc.note_on )
		{
			osc.note_max = 0;
			osc.note_dda = 0;
		}
		if ( (osc.control & 0x1F) > osc.note_max )
			osc.note_max = (unsigned char) (osc.control & 0x1F);
		if ( !(osc.control & 0x40) && !(osc.noise & 0x80) && (osc.control & 0x1F) > osc.song_max )
			osc.song_max = (unsigned char) (osc.control & 0x1F);
		if ( osc.control & 0x40 )
			osc.note_dda = 1;
	}
	if ( osc.balance )
		osc.pan_keep = osc.balance;
	if ( osc.bal_snap )
		osc.snap_keep = osc.bal_snap;

	if ( sink_mask )
	{
		int index = (int) (&osc - oscs);
		if ( on && !osc.note_on && (sink_mask >> index & 1) && index != live_ch )
		{
			sink_mask &= ~(1u << index);
			osc.last_amp [0] = osc.volume [0] * 16;
			osc.last_amp [1] = osc.volume [1] * 16;
		}
	}

	osc.note_on = on;
}

void Hes_Apu::write_data( blip_time_t time, int addr, int data )
{
	// nt-chiptune-player fork addition (Issue #2391): while a live note sounds, bring its
	// oscillator up to `time` before a write that can change what it reads (the global balance,
	// or anything of the voice it follows), and re-read afterwards. Otherwise upstream's path.
	if ( live_ch >= 0 && addr != 0x800 && (addr == 0x801 || latch == live_ch) )
	{
		live_osc.run_until( synth, time );
		write_data_( time, addr, data );
		live_refresh();
		return;
	}
	write_data_( time, addr, data );
}

void Hes_Apu::write_data_( blip_time_t time, int addr, int data )
{
	if ( addr == 0x800 )
	{
		latch = data & 7;
	}
	else if ( addr == 0x801 )
	{
		if ( balance != data )
		{
			balance = data;

			Hes_Osc* osc = &oscs [osc_count];
			do
			{
				osc--;
				osc->run_until( synth, time );
				balance_changed( *oscs );
			}
			while ( osc != oscs );
		}
	}
	else if ( latch < osc_count )
	{
		Hes_Osc& osc = oscs [latch];
		osc.run_until( synth, time );
		switch ( addr )
		{
		case 0x802:
			osc.period = (osc.period & 0xF00) | data;
			break;

		case 0x803:
			osc.period = (osc.period & 0x0FF) | ((data & 0x0F) << 8);
			break;

		case 0x804:
			if ( osc.control & 0x40 & ~data )
				osc.phase = 0;
			osc.control = data;
			balance_changed( osc );
			break;

		case 0x805:
			osc.balance = data;
			balance_changed( osc );
			break;

		case 0x806:
			data &= 0x1F;
			if ( !(osc.control & 0x40) )
			{
				osc.wave [osc.phase] = data;
				osc.phase = (osc.phase + 1) & 0x1F;
			}
			else if ( osc.control & 0x80 )
			{
				osc.dac = data;
			}
			break;

		case 0x807:
			if ( &osc >= &oscs [4] )
			{
				osc.noise = data;
				// nt-chiptune-player fork addition (Issue #2529): record the switch between noise
				// and wave mode for the live note (song_max). The keyon does not change here, so
				// this only records (the output routing of note_changed is not reached).
				note_changed( osc );
			}
			break;

		case 0x809:
			if ( !(data & 0x80) && (data & 0x03) != 0 )
				debug_printf( "HES LFO not supported\n" );
		}
	}
}

// nt-chiptune-player fork addition: read-only snapshot of oscillator `index`'s
// raw registers + synthesized gain, for visualization (see gme_hes_channel_state
// in gme.h). Register bit layout matches write_data() above:
// control bit7 = enabled, bit6 = DDA mode, bits4-0 = channel volume;
// noise bit7 = noise mode (channels 4/5 only), bits4-0 = noise frequency;
// balance bits7-4 = left weight, bits3-0 = right weight; volume[0/1] is the
// already-synthesized linear gain computed by balance_changed().
void Hes_Apu::get_osc_state( int index, gme_hes_channel_state_t* out ) const
{
	require( (unsigned) index < osc_count );
	Hes_Osc const& osc = oscs [index];
	out->enabled     = (unsigned char) ((osc.control & 0x80) != 0);
	out->dda_mode    = (unsigned char) ((osc.control & 0x40) != 0);
	out->noise_on    = (unsigned char) ((osc.noise   & 0x80) != 0);
	out->channel_vol = (unsigned char) (osc.control & 0x1F);
	out->balance     = osc.balance;
	out->period      = (unsigned short) osc.period;
	out->noise_freq  = (unsigned char) (osc.noise & 0x1F);
	out->gain_l      = osc.volume [0];
	out->gain_r      = osc.volume [1];
}

void Hes_Apu::end_frame( blip_time_t end_time )
{
	Hes_Osc* osc = &oscs [osc_count];
	do
	{
		osc--;
		if ( end_time > osc->last_time )
			osc->run_until( synth, end_time );
		assert( osc->last_time >= end_time );
		osc->last_time -= end_time;
	}
	while ( osc != oscs );

	// nt-chiptune-player fork addition (Issue #2391)
	if ( live_ch >= 0 )
	{
		if ( end_time > live_osc.last_time )
			live_osc.run_until( synth, end_time );
		live_osc.last_time -= end_time;
	}
}

// nt-chiptune-player fork addition (Issue #2391 / ADR 0161): the live note. See Hes_Apu.h.

void Hes_Apu::live_sink( Blip_Buffer* b )
{
	sink = b;
}

void Hes_Apu::live_output( Blip_Buffer* c, Blip_Buffer* l, Blip_Buffer* r )
{
	if ( live_ch < 0 )
		return;
	live_osc.chans [0] = c;
	live_osc.chans [1] = l;
	live_osc.chans [2] = r;
	live_refresh();
}

// Re-read what the live oscillator follows from the song voice (wave memory, pan, volume) and
// recompute its outputs. The oscillator is silent -- volume 0, which also ramps its output back
// to zero on its next run -- while no key is down, or while the song voice is in DDA or noise
// mode (its wave memory is not what the song plays then), or rests after a note that had DDA
// mode on (Issue #2519, D1: same reason). Volume: the song's own while the voice sounds; during
// a rest the largest volume of the last note (ADR 0161 decision 2), or, for a key pressed once
// every voice had rested for 3 seconds (live_v6, decided at the press and kept until the key is
// released: Issue #2529), the largest wave-mode volume the voice has played since the reset
// (Issue #2519, V6; the last note's if the voice has played no wave-mode note yet). The pan
// and the global balance are the song voice's, computed with the balance as it was when the song
// voice's own gain was last computed (upstream refreshes only voice 0 on a $801 write, so the
// other voices keep an older balance; the live note follows the voice it replaces) -- except
// that a pan or global balance of 0 (both sides 0: the song silences the voice) is replaced by
// the last non-zero one, also while the voice sounds (Issue #2519, P3).
void Hes_Apu::live_refresh()
{
	Hes_Osc const& song = oscs [live_ch];
	Hes_Osc& live = live_osc;

	memcpy( live.wave, song.wave, sizeof live.wave );
	live.period  = live_period;
	live.control = 0x80; // enabled, wave mode
	live.noise   = 0;

	int left = 0, right = 0;
	if ( live_period && !(song.control & 0x40) && !(song.noise & 0x80) && (song.note_on || !song.note_dda) )
	{
		int const vol = song.note_on ? (song.control & 0x1F) : ((live_v6 && song.song_max) ? song.song_max : song.note_max);
		int const pan = song.balance  ? song.balance  : song.pan_keep;
		int const bal = song.bal_snap ? song.bal_snap : song.snap_keep;
		osc_gains( vol, pan, bal, &left, &right );
	}

	Blip_Buffer* out0 = live.chans [0]; // center
	Blip_Buffer* out1 = 0;
	if ( left != right )
	{
		out0 = live.chans [1]; // left
		out1 = live.chans [2]; // right
	}

	if ( out0 != live.outputs [0] || out1 != live.outputs [1] )
	{
		// The oscillator moves to other buffers (center <-> left/right, e.g. a panned voice's
		// volume going to 0 on release). What it left in the old buffers has to be brought back to
		// zero there, the way live_set() does for the song voice: Stereo_Buffer adds the center
		// buffer to both sides, so a level stranded in left/right while the ramp to zero goes
		// into center leaves the opposite side with a step. The new buffers start from level 0.
		for ( int k = 0; k < 2; k++ )
		{
			int level = live.last_amp [k] - live.volume [k] * 16;
			if ( live.outputs [k] && level )
			{
				synth.offset( live.last_time, -level, live.outputs [k] );
				live.outputs [k]->set_modified();
			}
		}
		live.last_amp [0] = left  * 16;
		live.last_amp [1] = right * 16;
	}
	else if ( center_waves )
	{
		live.last_amp [0] += (left  - live.volume [0]) * 16;
		live.last_amp [1] += (right - live.volume [1]) * 16;
	}
	live.volume [0] = left;
	live.volume [1] = right;
	live.outputs [0] = out0;
	live.outputs [1] = out1;
}

// nt-chiptune-player fork addition (Issue #2519): see Hes_Apu.h. Issue #2529: a voice in DDA
// mode now (its keyon can stay true with no audible output) does not count as sounding.
bool Hes_Apu::all_resting() const
{
	for ( int i = 0; i < osc_count; i++ )
		if ( oscs [i].note_on && !(oscs [i].control & 0x40) )
			return false;
	return true;
}

// Silence the live oscillator: it ramps what it put in the real buffers back to zero at time 0 of
// the next frame, then lets go. The song voice stays on the sink (see note_changed()).
void Hes_Apu::live_stop()
{
	live_period = 0;
	live_refresh();
	live_osc.run_until( synth, 0 );
	live_osc.outputs [0] = 0;
	live_osc.outputs [1] = 0;
	live_ch = -1;
}

void Hes_Apu::live_set( int index, int period, Blip_Buffer* c, Blip_Buffer* l, Blip_Buffer* r )
{
	if ( !sink )
		index = -1;

	// nt-chiptune-player fork addition (Issue #2529): a key press -- every call with a period, also
	// the same period again (the host may pass only the latest of a release and a press) -- decides
	// the rest volume of the live note until the next one (see live_refresh()).
	if ( index >= 0 && period )
		live_v6 = long_rest;

	if ( index == live_ch )
	{
		if ( index >= 0 )
		{
			live_period = period;
			live_output( c, l, r );
		}
		return;
	}

	if ( live_ch >= 0 )
		live_stop();
	if ( index < 0 )
		return;

	Hes_Osc& song = oscs [index];
	if ( !(sink_mask >> index & 1) )
	{
		// The song voice stops sounding: bring what it put in the real buffers back to zero
		// (its level there is last_amp less the center-waves offset), then let it run on into
		// the sink with the same state it would have had.
		for ( int k = 0; k < 2; k++ )
		{
			int level = song.last_amp [k] - song.volume [k] * 16;
			if ( song.outputs [k] && level )
			{
				synth.offset( song.last_time, -level, song.outputs [k] );
				song.outputs [k]->set_modified();
			}
			song.last_amp [k] = song.volume [k] * 16;
		}
		sink_mask |= 1u << index;
		route_outputs( song );
	}

	memset( &live_osc, 0, offsetof (Hes_Osc,outputs) );
	live_osc.noise_lfsr = 1;
	live_ch = index;
	live_period = period;
	live_output( c, l, r );
}
