// Modified 2026-09-12, 2026-12-08 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md
// Modified 2026-12-12 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md
#include "Nes_Vrc7_Apu.h"

extern "C" {
#include "ext/emu2413.h"
}

#include <string.h>

#include "blargg_source.h"

static int const period = 36; // NES CPU clocks per FM clock

Nes_Vrc7_Apu::Nes_Vrc7_Apu()
{
	opll = 0;
	// nt-chiptune-player fork addition (Issue #2455): no live note, no outputs yet
	live_ch   = -1;
	live_r10  = 0;
	live_r20  = 0;
	live_out  = 0;
	hold_mask = 0;
	memset( song_regs, 0, sizeof song_regs );
	for ( int i = 0; i < osc_count; ++i )
		outs [i] = 0;
	// nt-chiptune-player fork change (Issue #2505): osc_output() looks at the route and the levels it is leaving,
	// and init() calls it before reset(), so they must not be left uninitialized.
	mono.output = 0;
	mono.last_amp = 0;
	for ( int i = 0; i < osc_count; ++i )
	{
		oscs [i].output = 0;
		oscs [i].last_amp = 0;
	}
}

blargg_err_t Nes_Vrc7_Apu::init()
{
	CHECK_ALLOC( opll = OPLL_new( 3579545, 3579545 / 72 ) );
	OPLL_setChipType((OPLL *) opll, 1);
	OPLL_resetPatch((OPLL *) opll, 1);

	set_output( 0 );
	volume( 1.0 );
	reset();
	return 0;
}

Nes_Vrc7_Apu::~Nes_Vrc7_Apu()
{
	if ( opll )
		OPLL_delete( (OPLL *) opll );
}

void Nes_Vrc7_Apu::set_output( Blip_Buffer* buf )
{
	for ( int i = 0; i < osc_count; ++i )
		osc_output( i, buf ); // nt-chiptune-player fork change (Issue #2505): takes the levels off first, see drop_levels()
}

// nt-chiptune-player fork addition (Issue #2505): called before a channel's output changes. Takes every
// channel's current level off the buffer it was added to (at the next sample to synthesize) and starts all of
// them again from 0, as after reset(): the first sample on the new route adds the full levels to the buffers
// it now goes to. Without this the levels of the old route stay on their buffers (they fade out only through
// the buffer's high-pass) and the new route adds the levels from 0 on top of them: a step, heard as a click,
// every time a channel is muted or unmuted in the middle of a song.
void Nes_Vrc7_Apu::drop_levels()
{
	if ( mono.output )
	{
		if ( mono.last_amp )
			synth.offset( next_time, -mono.last_amp, mono.output );
	}
	else
	{
		for ( int i = 0; i < osc_count; ++i )
		{
			Vrc7_Osc& osc = oscs [i];
			if ( osc.output && osc.last_amp )
				synth.offset( next_time, -osc.last_amp, osc.output );
		}
	}
	mono.last_amp = 0;
	for ( int i = 0; i < osc_count; ++i )
		oscs [i].last_amp = 0;
}

void Nes_Vrc7_Apu::output_changed()
{
	mono.output = oscs [0].output;
	for ( int i = osc_count; --i; )
	{
		if ( mono.output != oscs [i].output )
		{
			mono.output = 0;
			break;
		}
	}
	// (the levels of every channel are 0 here: drop_levels() runs before any change of an output)
}

void Nes_Vrc7_Apu::reset()
{
	// nt-chiptune-player fork addition (Issue #2455): the reset drops the live note; the channel
	// played by hand gets its own output back (its level is cleared below with the others').
	if ( live_ch >= 0 )
		oscs [live_ch].output = outs [live_ch];
	live_ch   = -1;
	live_r10  = 0;
	live_r20  = 0;
	live_out  = 0;
	hold_mask = 0;
	memset( song_regs, 0, sizeof song_regs );
	output_changed();

	addr      = 0;
	next_time = 0;
	mono.last_amp = 0;

	for ( int i = osc_count; --i >= 0; )
	{
		Vrc7_Osc& osc = oscs [i];
		osc.last_amp = 0;
		for ( int j = 0; j < 3; ++j )
			osc.regs [j] = 0;
	}

	OPLL_reset( (OPLL *) opll );
}

void Nes_Vrc7_Apu::write_reg( int data )
{
	addr = data;
}

void Nes_Vrc7_Apu::write_data( blip_time_t time, int data )
{
	int type = (addr >> 4) - 1;
	int chan = addr & 15;
	if ( (unsigned) type < 3 && chan < osc_count )
		oscs [chan].regs [type] = data;

	if ( addr < 0x08 )
		inst [addr] = data;


	if ( time > next_time )
		run_until( time );

	// nt-chiptune-player fork addition (Issue #2455): the write seam of the live note. The
	// snapshot copy (oscs [].regs, inst) above keeps the song's writes as they are.
	data = seam( addr, data );
	if ( data < 0 )
		return;

	OPLL_writeIO( (OPLL *) opll, 0, addr );
	OPLL_writeIO( (OPLL *) opll, 1, data );
}

// nt-chiptune-player fork addition (Issue #2455 / ADR 0161, Issue #2445 addendum, decision 1.2):
// the write seam. Records the song's $10+ch / $20+ch and returns what goes to the OPLL instead
// of `data` (-1 = nothing). For the channel played by hand, $10+ch is dropped and $20+ch keeps
// only the song's sustain bit, with the key, block and F-number bit 8 of the live note. For a
// channel the live note has left, the song's key is held off until the song's next key 0 -> 1
// (the OPLL's key is level-sensitive: passing the song's key would start the song's note from
// the middle). $30+ch and the instrument registers pass unchanged (decision 2: the volume and
// instrument are the song's).
int Nes_Vrc7_Apu::seam( int reg, int data )
{
	if ( (0x19 <= reg && reg <= 0x1F) || (0x29 <= reg && reg <= 0x2F) )
		reg -= 9; // the OPLL's mirror registers (same folding as OPLL_writeReg)
	int const type = (reg >> 4) - 1; // 0 = $10+ch, 1 = $20+ch
	int const ch   = reg & 15;
	if ( (unsigned) type >= 2 || ch >= osc_count )
		return data;
	int const prev = song_regs [ch] [1];
	song_regs [ch] [type] = (uint8_t) data;
	if ( ch == live_ch )
		return type ? (data & 0x20) | live_r20 : -1;
	if ( type && (hold_mask >> ch & 1) )
	{
		if ( (data & 0x10) && !(prev & 0x10) )
			hold_mask &= ~(1u << ch); // the song's next key 0 -> 1: the channel is the song's again
		else
			data &= ~0x10;
	}
	return data;
}

// nt-chiptune-player fork addition (Issue #2455): a register write straight to the OPLL (the
// address latch of write_reg is left alone).
void Nes_Vrc7_Apu::opll_write( int reg, int data )
{
	OPLL_writeReg( (OPLL *) opll, reg, (uint8_t) data );
}

// nt-chiptune-player fork addition (Issue #2455): writes the live note's $10+ch / $20+ch (with
// the song's sustain bit) to the OPLL.
void Nes_Vrc7_Apu::live_write()
{
	opll_write( 0x10 + live_ch, live_r10 );
	opll_write( 0x20 + live_ch, (song_regs [live_ch] [1] & 0x20) | live_r20 );
}

// nt-chiptune-player fork addition (Issue #2455): the F-number and block for the normalized
// period `period` (hz = 1789772.5 / (period + 1) = fnum * 3579545 / (2^(19 - block) * 72), the
// inverse of get_osc_state), rounded, in the lowest block whose F-number fits 9 bits. false when
// even block 7 needs an F-number above 511 (period < 288, above about 6.2 kHz): such a note is not
// played (ADR 0161, Issue #2445 addendum, decision 9.1 -- not clamped to the highest note).
// false also for period <= 0: -1 would divide by 0 and a lower value gives a negative F-number
// (the only caller of live_set, Nsf_Emu::set_live_note, already rejects a negative period).
static bool live_fnum_block( int period, int* fnum, int* block )
{
	if ( period <= 0 )
		return false;
	for ( int b = 0; b < 8; ++b )
	{
		long const f = ((36L << (19 - b)) * 2 + (period + 1)) / (2L * (period + 1));
		if ( f <= 511 )
		{
			*fnum  = (int) f;
			*block = b;
			return true;
		}
	}
	return false;
}

// nt-chiptune-player fork addition (Issue #2455 / ADR 0161): see the header. A different note
// keys off and on again at once, so the OPLL starts the envelope from its head (emu2413's slotOn
// always enters DAMP, whatever the slot was doing; unlike ymfm no synthesis in between is
// needed). The same note again changes nothing (no restart while held, as with MDX).
void Nes_Vrc7_Apu::live_set( int index, int period, Blip_Buffer* out )
{
	// an index outside the channels counts as -1 (same as Nes_Vrc6_Apu / Nes_Fme7_Apu::live_set;
	// the only caller, Nsf_Emu::set_live_note, already passes 0-5 or -1)
	if ( (unsigned) index >= (unsigned) osc_count )
		index = -1;

	if ( live_ch >= 0 && index != live_ch )
	{
		// release: the song's last F-number and block go back to the OPLL with the key off
		int const ch = live_ch;
		live_ch = -1;
		opll_write( 0x10 + ch, song_regs [ch] [0] );
		opll_write( 0x20 + ch, song_regs [ch] [1] & ~0x10 );
		hold_mask |= 1u << ch;
		reroute( ch, outs [ch] );
	}
	if ( index < 0 )
		return;

	if ( index != live_ch )
	{
		// take: the song's note on the channel is keyed off
		live_ch   = index;
		hold_mask &= ~(1u << index);
		live_r10  = song_regs [index] [0];
		live_r20  = song_regs [index] [1] & 0x0F;
		live_write();
	}

	int fnum  = 0;
	int block = 0;
	if ( period && live_fnum_block( period, &fnum, &block ) )
	{
		int const r10 = fnum & 0xFF;
		int r20 = 0x10 | block << 1 | fnum >> 8;
		if ( r10 != live_r10 || r20 != live_r20 )
		{
			if ( live_r20 & 0x10 )
			{
				live_r20 &= ~0x10;
				live_write();
			}
			live_r10 = r10;
			live_r20 = r20;
			live_write();
		}
	}
	else if ( live_r20 & 0x10 )
	{
		live_r20 &= ~0x10; // silent: key off, keeping the pitch
		live_write();
	}
	live_output( out );
}

// nt-chiptune-player fork addition (Issue #2455): the output of the channel played by hand.
void Nes_Vrc7_Apu::live_output( Blip_Buffer* out )
{
	live_out = out;
	if ( live_ch >= 0 )
		reroute( live_ch, out );
}

// nt-chiptune-player fork addition (Issue #2455): sends channel `i` to `out`. Every channel's
// level is first taken off the buffer it went to (drop_levels(), Issue #2505: at the next sample
// to synthesize) and starts again from 0, so no DC is left behind on any buffer whether the
// outputs end up on the mono path or one per channel.
void Nes_Vrc7_Apu::reroute( int i, Blip_Buffer* out )
{
	if ( oscs [i].output == out )
		return;
	drop_levels();
	oscs [i].output = out;
	output_changed();
}

// nt-chiptune-player fork addition: read-only snapshot of oscillator `index`'s
// raw state, for visualization (see gme_nsf_channel_state in gme.h). Register
// layout per write_data() above: regs[0] = F-number low 8 bits ($10+chan),
// regs[1] = key-on (bit 0x10) / sustain / octave (bits 1-3) / F-number bit 8
// (bit 0) ($20+chan), regs[2] = instrument (bits 4-7) / volume (bits 0-3,
// OPLL convention: 0 = loudest, 15 = silent) ($30+chan).
//
// Issue #569: `period` no longer carries the raw 9-bit F-number alone (block
// was missing, so keycode_for() in nsf_engine.cpp could not reconstruct pitch
// -- ADR 0070 "追記: Issue #558" scope cut). It now stores a chip-independent
// *normalized* period N such that hz = nes_cpu_clock / (N + 1) reproduces the
// OPLL note frequency (same convention keycode_for() already uses for 2A03 /
// VRC6 / S5B, divisor=1). This keeps the ABI-frozen struct unchanged while
// moving the FM-specific F-number/block math to the one place that already
// knows it. OPLL note frequency: Fnote = Fnum * extClock / (2^(19-block) *
// opll_divider), extClock/opll_divider = 3579545 / 72 per init() above.
// nes_cpu_clock (1789772.5) is exactly extClock/2 (NTSC colorburn halving,
// same physical clock nsf_engine.h's kNsfApuClockHz=1789773.0 approximates to
// within 1ppm -- immaterial for MIDI-note rounding).
void Nes_Vrc7_Apu::get_osc_state( int index, gme_nsf_channel_state_t* out ) const
{
	require( (unsigned) index < osc_count );
	memset( out, 0, sizeof *out );
	out->chip_id = 2; // VRC7
	Vrc7_Osc const& osc = oscs[index];
	bool const key_on = (osc.regs[1] & 0x10) != 0;
	int const vol_raw = osc.regs[2] & 0x0F; // 0 = loudest (OPLL convention)
	out->enabled = (unsigned char) (key_on && vol_raw != 15);
	out->channel_vol = (unsigned char) (15 - vol_raw);
	int const fnum  = osc.regs[0] | ((osc.regs[1] & 1) << 8);
	int const block = (osc.regs[1] >> 1) & 7;
	out->period = 0;
	if ( out->enabled && fnum != 0 )
	{
		double const hz = (double) fnum * 3579545.0 / ( (double) (1u << (19 - block)) * 72.0 );
		double const nes_clock = 3579545.0 / 2.0;
		long norm = (long) (nes_clock / hz + 0.5) - 1;
		if ( norm < 0 )     norm = 0;
		if ( norm > 65535 ) norm = 65535;
		out->period = (unsigned short) norm;
	}
	out->gain_l = out->gain_r = (short) osc.last_amp;
}

void Nes_Vrc7_Apu::end_frame( blip_time_t time )
{
	if ( time > next_time )
		run_until( time );

	next_time -= time;
	assert( next_time >= 0 );

	for ( int i = osc_count; --i >= 0; )
	{
		Blip_Buffer* output = oscs [i].output;
		if ( output )
			output->set_modified();
	}
}

void Nes_Vrc7_Apu::save_snapshot( vrc7_snapshot_t* out ) const
{
	out->latch = addr;
	out->delay = next_time;
	for ( int i = osc_count; --i >= 0; )
	{
		for ( int j = 0; j < 3; ++j )
			out->regs [i] [j] = oscs [i].regs [j];
	}
	memcpy( out->inst, inst, 8 );
}

void Nes_Vrc7_Apu::load_snapshot( vrc7_snapshot_t const& in )
{
	assert( offsetof (vrc7_snapshot_t,delay) == 28 - 1 );

	reset();
	next_time = in.delay;
	write_reg( in.latch );
	int i;

	for ( i = 0; i < osc_count; ++i )
	{
		for ( int j = 0; j < 3; ++j )
			oscs [i].regs [j] = in.regs [i] [j];
	}

	memcpy( inst, in.inst, 8 );
	for ( i = 0; i < 8; ++i )
	{
		OPLL_writeIO( (OPLL *) opll, 0, i );
		OPLL_writeIO( (OPLL *) opll, 1, in.inst [i] );
	}

	for ( i = 0; i < 3; ++i )
	{
		for ( int j = 0; j < 6; ++j )
		{
			OPLL_writeIO( (OPLL *) opll, 0, 0x10 + i * 0x10 + j );
			OPLL_writeIO( (OPLL *) opll, 1, oscs [j].regs [i] );
		}
	}
}

void Nes_Vrc7_Apu::run_until( blip_time_t end_time )
{
	require( end_time > next_time );

	blip_time_t time = next_time;
	void* opll = this->opll; // cache
	Blip_Buffer* const mono_output = mono.output;
	int32_t buffer [2];

	if ( mono_output )
	{
		// optimal case
		do
		{
			OPLL_calc_stereo( (OPLL *) opll, buffer );
			int amp = buffer [0] + buffer [1];
			int delta = amp - mono.last_amp;
			if ( delta )
			{
				mono.last_amp = amp;
				synth.offset_inline( time, delta, mono_output );
			}
			time += period;
		}
		while ( time < end_time );
	}
	else
	{
		mono.last_amp = 0;
		do
		{
			OPLL_calc_stereo( (OPLL *) opll, buffer );
			for ( int i = 0; i < osc_count; ++i )
			{
				Vrc7_Osc& osc = oscs [i];
				if ( osc.output )
				{
					// nt-chiptune-player fork change (Issue #2486): twice the channel's own output, the same
					// scale as the optimal case above (OPLL_calc_stereo puts every channel on both L and R, pan
					// 1.0, so buffer [0] + buffer [1] is 2 * the sum of ch_out). Without the factor the
					// channels left sounding when another one is muted would play at half level.
					int amp = ((OPLL *) opll)->ch_out[i] * 2;
					int delta = amp - osc.last_amp;
					if ( delta )
					{
						osc.last_amp = amp;
						synth.offset( time, delta, osc.output );
					}
				}
			}
			time += period;
		}
		while ( time < end_time );
	}

	next_time = time;
}
