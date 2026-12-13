// Game_Music_Emu https://bitbucket.org/mpyne/game-music-emu/
// Modified 2026-09-22 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md
// Modified 2026-12-07 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md
// Modified 2026-12-08 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md
// Modified 2026-12-12 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md
// Modified 2026-12-13 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md

#include "Nsf_Emu.h"

#include "gme.h" // nt-chiptune-player fork addition: gme_nsf_channel_state C API
#include "blargg_endian.h"
#include <string.h>
#include <stdio.h>
#include <algorithm>

#if !NSF_EMU_APU_ONLY
	#include "Nes_Namco_Apu.h"
	#include "Nes_Vrc6_Apu.h"
	#include "Nes_Fme7_Apu.h"
	#include "Nes_Fds_Apu.h"
	#include "Nes_Mmc5_Apu.h"
	#include "Nes_Vrc7_Apu.h"
#endif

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

static int const vrc6_flag  = 0x01;
static int const vrc7_flag  = 0x02;
static int const fds_flag   = 0x04;
static int const mmc5_flag  = 0x08;
static int const namco_flag = 0x10;
static int const fme7_flag  = 0x20;

static long const clock_divisor = 12;

using std::min;
using std::max;

Nsf_Emu::equalizer_t const Nsf_Emu::nes_eq     =
	Music_Emu::make_equalizer( -1.0, 80 );
Nsf_Emu::equalizer_t const Nsf_Emu::famicom_eq =
	Music_Emu::make_equalizer( -15.0, 80 );

int Nsf_Emu::pcm_read( void* emu, nes_addr_t addr )
{
	return *((Nsf_Emu*) emu)->cpu::get_code( addr );
}

Nsf_Emu::Nsf_Emu()
{
	vrc6  = 0;
	namco = 0;
	fme7  = 0;
	fds   = 0;
	mmc5  = 0;
	vrc7  = 0;
	fds_bankswitched = false;  // PR #580 review L-1: match fds/etc ctor init discipline
	live_voice_ = -1;		  // nt-chiptune-player fork addition (Issue #2446)
	live_apu_   = 0;
	rest_clocks_ = 0;		  // nt-chiptune-player fork addition (Issue #2519)

	set_type( gme_nsf_type );
	set_silence_lookahead( 6 );
	apu.dmc_reader( pcm_read, this );
	Music_Emu::set_equalizer( nes_eq );
	set_gain( 1.4 );
	memset( unmapped_code, Nes_Cpu::bad_opcode, sizeof unmapped_code );
}

Nsf_Emu::~Nsf_Emu() { unload(); }

void Nsf_Emu::unload()
{
	// nt-chiptune-player fork addition (Issue #2446): live_apu_ may point at mmc5
	live_voice_ = -1;
	live_apu_   = 0;

	#if !NSF_EMU_APU_ONLY
	{
		delete vrc6;
		vrc6  = 0;

		delete namco;
		namco = 0;

		delete fme7;
		fme7  = 0;

		delete fds;
		fds   = 0;

		delete mmc5;
		mmc5  = 0;

		delete vrc7;
		vrc7  = 0;
	}
	#endif

	rom.clear();
	Music_Emu::unload();
}

// Track info

static void copy_nsf_fields( Nsf_Emu::header_t const& h, track_info_t* out )
{
	GME_COPY_FIELD( h, out, game );
	GME_COPY_FIELD( h, out, author );
	GME_COPY_FIELD( h, out, copyright );
	if ( h.chip_flags )
		Gme_File::copy_field_( out->system, "Famicom" );
}

blargg_err_t Nsf_Emu::track_info_( track_info_t* out, int ) const
{
	copy_nsf_fields( header_, out );
	return 0;
}

static blargg_err_t check_nsf_header( void const* header )
{
	if ( memcmp( header, "NESM\x1A", 5 ) )
		return gme_wrong_file_type;
	return 0;
}

struct Nsf_File : Gme_Info_
{
	Nsf_Emu::header_t h;

	Nsf_File() { set_type( gme_nsf_type ); }

	blargg_err_t load_( Data_Reader& in )
	{
		blargg_err_t err = in.read( &h, Nsf_Emu::header_size );
		if ( err )
			return (err == in.eof_error ? gme_wrong_file_type : err);

		if ( h.chip_flags & ~(namco_flag | vrc6_flag | fme7_flag | fds_flag | mmc5_flag | vrc7_flag) )
			set_warning( "Uses unsupported audio expansion hardware" );

		set_track_count( h.track_count );
		return check_nsf_header( &h );
	}

	blargg_err_t track_info_( track_info_t* out, int ) const
	{
		copy_nsf_fields( h, out );
		return 0;
	}
};

static Music_Emu* new_nsf_emu () { return BLARGG_NEW Nsf_Emu ; }
static Music_Emu* new_nsf_file() { return BLARGG_NEW Nsf_File; }

static gme_type_t_ const gme_nsf_type_ = { "Nintendo NES", 0, &new_nsf_emu, &new_nsf_file, "NSF", 1 };
extern gme_type_t const gme_nsf_type = &gme_nsf_type_;


// Setup

void Nsf_Emu::set_tempo_( double t )
{
	unsigned playback_rate = get_le16( header_.ntsc_speed );
	unsigned standard_rate = 0x411A;
	clock_rate_ = 1789772.72727;
	play_period = 262 * 341L * 4 - 2; // two fewer PPU clocks every four frames

	if ( pal_only )
	{
		play_period   = 33247 * clock_divisor;
		clock_rate_   = 1662607.125;
		standard_rate = 0x4E20;
		playback_rate = get_le16( header_.pal_speed );
	}

	if ( !playback_rate )
		playback_rate = standard_rate;

	if ( playback_rate != standard_rate || t != 1.0 )
		play_period = long (playback_rate * clock_rate_ / (1000000.0 / clock_divisor * t));

	apu.set_tempo( t );
}

blargg_err_t Nsf_Emu::init_sound()
{
	if ( header_.chip_flags & ~(namco_flag | vrc6_flag | fme7_flag | fds_flag | mmc5_flag | vrc7_flag) )
		set_warning( "Uses unsupported audio expansion hardware" );

#ifdef NSF_EMU_APU_ONLY
	int const count_total = Nes_Apu::osc_count;
#else
	int const count_total = Nes_Apu::osc_count + Nes_Namco_Apu::osc_count +
	                        Nes_Vrc6_Apu::osc_count + Nes_Fme7_Apu::osc_count +
	                        Nes_Fds_Apu::osc_count + Nes_Mmc5_Apu::osc_count +
	                        Nes_Vrc7_Apu::osc_count;
#endif

	apu_names.resize( count_total );

	int count = 0;

	{
		apu_names[count + 0] = "Square 1";
		apu_names[count + 1] = "Square 2";
		apu_names[count + 2] = "Triangle";
		apu_names[count + 3] = "Noise";
		apu_names[count + 4] = "DMC";
		apu_names[count + 5] = "FM";
		count += Nes_Apu::osc_count;
	}

	// nt-chiptune-player#850: this table used to have exactly 16 entries, which is enough
	// for the "at most one optional expansion chip" case real NSF hardware is limited to
	// (Nes_Apu::osc_count(5) + the largest single expansion, Nes_Namco_Apu::osc_count(8),
	// is 13). nt-chiptune-player's gme_open_data() accepts headers with several expansion
	// chip_flags bits set at once (see init_sound() above), which Classic_Emu::mute_voices_()
	// then indexes with `voice_types[i]` for i up to voice_count()-1 == count_total (can be
	// as high as 29 when every optional chip is enabled simultaneously) -- a global-buffer-
	// overflow read past the end of this table (caught by ASan; see nt-chiptune-player#850).
	// The values only need to be distinct small ints (type_index_mask lets Effects_Buffer
	// derive a stereo-pan bucket via `% 3` -- Multi_Buffer.h/Effects_Buffer.cpp), so this is
	// a plain table-size fix: extend to count_total's maximum (29) continuing the same
	// `wave_type | N` pattern for indices 16-28. Existing indices 0-15 are unchanged.
	static int const types [] = {
		wave_type  | 1, wave_type  | 2, wave_type | 0,
		noise_type | 0, mixed_type | 1,
		wave_type  | 3, wave_type  | 4, wave_type | 5,
		wave_type  | 6, wave_type  | 7, wave_type | 8, wave_type | 9,
		wave_type  |10, wave_type  |11, wave_type |12, wave_type |13,
		wave_type  |14, wave_type  |15, wave_type |16, wave_type |17,
		wave_type  |18, wave_type  |19, wave_type |20, wave_type |21,
		wave_type  |22, wave_type  |23, wave_type |24, wave_type |25,
		wave_type  |26
	};
	#if !NSF_EMU_APU_ONLY
	static_assert(sizeof(types) / sizeof(types[0]) >=
	                  Nes_Apu::osc_count + Nes_Namco_Apu::osc_count + Nes_Vrc6_Apu::osc_count +
	                      Nes_Fme7_Apu::osc_count + Nes_Fds_Apu::osc_count +
	                      Nes_Mmc5_Apu::osc_count + Nes_Vrc7_Apu::osc_count,
	              "types[] must cover the worst case (all optional expansion chips enabled "
	              "at once) -- see nt-chiptune-player#850");
	#endif
	set_voice_types( types ); // common to all sound chip configurations

	double adjusted_gain = gain();

	#if NSF_EMU_APU_ONLY
	{
		if ( header_.chip_flags )
			set_warning( "Uses unsupported audio expansion hardware" );
	}
	#else
	{
		if ( header_.chip_flags & vrc6_flag )
		{
			vrc6 = BLARGG_NEW Nes_Vrc6_Apu;
			CHECK_ALLOC( vrc6 );
			adjusted_gain *= 0.75;

			apu_names[count + 0] = "Saw Wave";
			apu_names[count + 1] = "Square 3";
			apu_names[count + 2] = "Square 4";

			count += Nes_Vrc6_Apu::osc_count;
		}

		if ( header_.chip_flags & namco_flag )
		{
			namco = BLARGG_NEW Nes_Namco_Apu;
			CHECK_ALLOC( namco );
			adjusted_gain *= 0.75;

			apu_names[count + 0] = "Wave 1";
			apu_names[count + 1] = "Wave 2";
			apu_names[count + 2] = "Wave 3";
			apu_names[count + 3] = "Wave 4";
			apu_names[count + 4] = "Wave 5";
			apu_names[count + 5] = "Wave 6";
			apu_names[count + 6] = "Wave 7";
			apu_names[count + 7] = "Wave 8";

			count += Nes_Namco_Apu::osc_count;
		}

		if ( header_.chip_flags & fme7_flag )
		{
			fme7 = BLARGG_NEW Nes_Fme7_Apu;
			CHECK_ALLOC( fme7 );
			adjusted_gain *= 0.75;

			apu_names[count + 0] = "Square 3";
			apu_names[count + 1] = "Square 4";
			apu_names[count + 2] = "Square 5";

			count += Nes_Fme7_Apu::osc_count;
		}

		if ( header_.chip_flags & fds_flag )
		{
			fds = BLARGG_NEW Nes_Fds_Apu;
			CHECK_ALLOC( fds );
			adjusted_gain *= 0.75;

			apu_names[count + 0] = "Wave";

			count += Nes_Fds_Apu::osc_count;
		}

		if ( header_.chip_flags & mmc5_flag )
		{
			mmc5 = BLARGG_NEW Nes_Mmc5_Apu;
			CHECK_ALLOC( mmc5 );
			adjusted_gain *= 0.75;

			apu_names[count + 0] = "Square 3";
			apu_names[count + 1] = "Square 4";
			apu_names[count + 2] = "PCM";

			count += Nes_Mmc5_Apu::osc_count;
		}

		if ( header_.chip_flags & vrc7_flag )
		{
			vrc7 = BLARGG_NEW Nes_Vrc7_Apu;
			CHECK_ALLOC( vrc7 );
			RETURN_ERR( vrc7->init() );
			adjusted_gain *= 0.75;

			apu_names[count + 0] = "FM 1";
			apu_names[count + 1] = "FM 2";
			apu_names[count + 2] = "FM 3";
			apu_names[count + 3] = "FM 4";
			apu_names[count + 4] = "FM 5";
			apu_names[count + 5] = "FM 6";

			count += Nes_Vrc7_Apu::osc_count;
		}

		if ( namco ) namco->volume( adjusted_gain );
		if ( vrc6  ) vrc6 ->volume( adjusted_gain );
		if ( fme7  ) fme7 ->volume( adjusted_gain );
		if ( fds   ) fds  ->volume( adjusted_gain );
		if ( mmc5  ) mmc5 ->volume( adjusted_gain );
		if ( vrc7  ) vrc7 ->volume( adjusted_gain );
	}
	#endif

	set_voice_count( count );
	set_voice_names( &apu_names[0] );

	apu.volume( adjusted_gain );

	return 0;
}

blargg_err_t Nsf_Emu::load_( Data_Reader& in )
{
	blaarg_static_assert( offsetof (header_t,unused [4]) == header_size, "NSF Header layout incorrect!" );
	RETURN_ERR( rom.load( in, header_size, &header_, 0 ) );

	set_track_count( header_.track_count );
	RETURN_ERR( check_nsf_header( &header_ ) );

	if ( header_.vers != 1 )
		set_warning( "Unknown file version" );

	// sound and memory
	blargg_err_t err = init_sound();
	if ( err )
		return err;

	// set up data
	nes_addr_t load_addr = get_le16( header_.load_addr );
	init_addr = get_le16( header_.init_addr );
	play_addr = get_le16( header_.play_addr );
	if ( !load_addr ) load_addr = rom_begin;
	if ( !init_addr ) init_addr = rom_begin;
	if ( !play_addr ) play_addr = rom_begin;
	// nt-chiptune-player fork addition (Issue #578, PR #580 review M-1/M-2): only
	// FDS-equipped titles that also declare bank switching (header banks[] has a
	// nonzero entry) get the $6000-$7FFF FDS RAM window treatment -- both the
	// relaxed address floor below and the $5FF6/$5FF7 write handling in
	// cpu_write() (nes_cpu_io.h) gate on `fds && fds_bankswitched`. A
	// non-bank-switched FDS title has no declared initial content for that
	// window (no `header_.banks[6]`/`[7]` to seed it) and its `load_addr` still
	// has to land in the single linear $8000-$FFFF bank_count*bank_size region
	// like an ordinary title, so it keeps the original rom_begin ($8000) floor
	// and the original "Corrupt file" rejection for load_addr < $8000 -- see
	// NTCP-MODIFICATIONS.md.
	//
	// `fds_bankswitched` must be known before the address-floor check below, so
	// bank-switch declaration is detected here from the header alone (does not
	// depend on load_addr/rom.set_addr()); the loop further down still performs
	// the actual bank assignment and re-derives the same flag.
	fds_bankswitched = false;
	for ( int i = 0; i < bank_count; i++ )
	{
		if ( header_.banks [i] )
		{
			fds_bankswitched = true;
			break;
		}
	}

	const nes_addr_t addr_floor = (fds && fds_bankswitched) ? sram_addr : rom_begin;
	if ( load_addr < addr_floor || init_addr < addr_floor )
	{
		const char* w = warning();
		if ( !w )
			w = "Corrupt file (invalid load/init/play address)";
		return w;
	}

	rom.set_addr( load_addr % bank_size );
	int total_banks = rom.size() / bank_size;

	// bank switching
	int first_bank = (load_addr - rom_begin) / bank_size;
	for ( int i = 0; i < bank_count; i++ )
	{
		unsigned bank = i - first_bank;
		if ( bank >= (unsigned) total_banks )
			bank = 0;
		initial_banks [i] = bank;

		if ( header_.banks [i] )
		{
			// bank-switched
			memcpy( initial_banks, header_.banks, sizeof initial_banks );
			break;
		}
	}

	pal_only = (header_.speed_flags & 3) == 1;

	#if !NSF_EMU_EXTRA_FLAGS
		header_.speed_flags = 0;
	#endif

	set_tempo( tempo() );

	RETURN_ERR( setup_buffer( (long) (clock_rate_ + 0.5) ) );

	// nt-chiptune-player fork addition (Issue #812): see set_voice(). Same sample rate
	// and clock rate as the main buffer, so the oscillators that derive their timing
	// from the output buffer's rate (Nes_Namco_Apu::run_until() uses resampled_time /
	// resampled_duration) advance identically whether a voice is muted or not. 1000 ms
	// is the largest length Classic_Emu::set_buffer_length_ms() accepts and run_clocks()
	// never emulates more than the main buffer's length.
	RETURN_ERR( mute_sink_.set_sample_rate( sample_rate(), 1000 ) );
	mute_sink_.clock_rate( (uint32_t) (clock_rate_ + 0.5) );

	// nt-chiptune-player fork addition (Issue #2446): the voice played by hand runs into the
	// same discard buffer as a muted voice (see set_live_note).
	apu.live_sink( &mute_sink_ );
	#if !NSF_EMU_APU_ONLY
	if ( mmc5 )
		mmc5->live_sink( &mute_sink_ );
	if ( vrc6 )
		vrc6->live_sink( &mute_sink_ ); // Issue #2453
	if ( fme7 )
		fme7->live_sink( &mute_sink_ ); // Issue #2454
	if ( fds )
		fds->live_sink( &mute_sink_ ); // Issue #2456
	if ( namco )
		namco->live_sink( &mute_sink_ ); // Issue #2457
	#endif
	return 0;
}

void Nsf_Emu::update_eq( blip_eq_t const& eq )
{
	apu.treble_eq( eq );

	#if !NSF_EMU_APU_ONLY
	{
		if ( namco ) namco->treble_eq( eq );
		if ( vrc6  ) vrc6 ->treble_eq( eq );
		if ( fme7  ) fme7 ->treble_eq( eq );
		if ( fds   ) fds  ->treble_eq( eq );
		if ( mmc5  ) mmc5 ->treble_eq( eq );
		if ( vrc7  ) vrc7 ->treble_eq( eq );
	}
	#endif
}

void Nsf_Emu::set_voice( int i, Blip_Buffer* buf, Blip_Buffer*, Blip_Buffer* )
{
	// nt-chiptune-player fork addition (Issue #812): a muted voice (buf == NULL, from
	// Classic_Emu::mute_voices_) is redirected to mute_sink_ instead of having no output.
	// The oscillators skip advancing their internal state (VRC6 saw accumulator, FDS
	// env_gain/last_amp, DMC dac/silence) when their output is NULL, which froze the
	// values gme_nsf_channel_state() reports and changed visualization / silence
	// detection whenever a voice was muted. With a real (discarded) output they run
	// exactly as when audible; run_clocks() clears the sink every frame.
	if ( !buf )
		buf = &mute_sink_;
	// nt-chiptune-player fork addition (Issue #2446): the voice played by hand ignores the mute
	// mask; its live oscillator follows the buffer the voice has when audible.
	if ( live_voice_ >= 0 && i == live_voice_ )
	{
		Blip_Buffer* center = 0;
		Blip_Buffer* left   = 0;
		Blip_Buffer* right  = 0;
		voice_buffers( i, &center, &left, &right );
		if ( live_apu_ )
			live_apu_->live_output( center );
		#if !NSF_EMU_APU_ONLY
		else if ( vrc6 && vrc6->live_channel() >= 0 )
			vrc6->live_output( center ); // Issue #2453: a VRC6 voice
		else if ( fme7 && fme7->live_channel() >= 0 )
			fme7->live_output( center ); // Issue #2454: an S5B voice
		else if ( fds && fds->live_channel() >= 0 )
			fds->live_output( center ); // Issue #2456: the FDS voice
		else if ( namco && namco->live_channel() >= 0 )
			namco->live_output( center ); // Issue #2457: an N163 channel
		else if ( vrc7 )
			vrc7->live_output( center ); // Issue #2455: a VRC7 voice
		#endif
	}
	if ( i < Nes_Apu::osc_count )
	{
		apu.osc_output( i, buf );
		return;
	}
	i -= Nes_Apu::osc_count;

	#if !NSF_EMU_APU_ONLY
	#define HANDLE_CHIP(class, object) \
		if ( object ) \
		{ \
			if ( i < class::osc_count ) \
			{ \
				object->osc_output( i, buf ); \
				return; \
			} \
			i -= class::osc_count; \
		}
	#define HANDLE_CHIP_VRC6(class, object) \
		if ( object ) \
		{ \
			if ( i < class::osc_count ) \
			{ \
				/* put saw first */ \
				if ( --i < 0 ) \
					i = 2; \
				object->osc_output( i, buf ); \
				return; \
			} \
			i -= class::osc_count; \
		}
	{
		HANDLE_CHIP_VRC6(Nes_Vrc6_Apu, vrc6);
		HANDLE_CHIP(Nes_Namco_Apu, namco);
		HANDLE_CHIP(Nes_Fme7_Apu, fme7);
		HANDLE_CHIP(Nes_Fds_Apu, fds);
		HANDLE_CHIP(Nes_Mmc5_Apu, mmc5);
		HANDLE_CHIP(Nes_Vrc7_Apu, vrc7);
	}
	#undef HANDLE_CHIP
	#undef HANDLE_CHIP_VRC6
	#endif
}

// Emulation

// see nes_cpu_io.h for read/write functions

void Nsf_Emu::cpu_write_misc( nes_addr_t addr, int data )
{
	#if !NSF_EMU_APU_ONLY
	{
		if ( fds )
		{
			if ( (unsigned) (addr - fds->io_addr) < fds->io_size )
			{
				fds->write( time(), addr, data);
				return;
			}
		}

		if ( namco )
		{
			switch ( addr )
			{
			case Nes_Namco_Apu::data_reg_addr:
				namco->write_data( time(), data );
				return;

			case Nes_Namco_Apu::addr_reg_addr:
				namco->write_addr( data );
				return;
			}
		}

		if ( addr >= Nes_Fme7_Apu::latch_addr && fme7 )
		{
			switch ( addr & Nes_Fme7_Apu::addr_mask )
			{
			case Nes_Fme7_Apu::latch_addr:
				fme7->write_latch( data );
				return;

			case Nes_Fme7_Apu::data_addr:
				fme7->write_data( time(), data );
				return;
			}
		}

		if ( vrc6 )
		{
			unsigned reg = addr & (Nes_Vrc6_Apu::addr_step - 1);
			unsigned osc = unsigned (addr - Nes_Vrc6_Apu::base_addr) / Nes_Vrc6_Apu::addr_step;
			if ( osc < Nes_Vrc6_Apu::osc_count && reg < Nes_Vrc6_Apu::reg_count )
			{
				vrc6->write_osc( time(), osc, reg, data );
				return;
			}
		}

		if ( mmc5 )
		{
			if ( (unsigned) (addr - mmc5->regs_addr) < mmc5->regs_size)
			{
				mmc5->write_register( time(), addr, data );
				return;
			}

			int m = addr - 0x5205;
			if ( (unsigned) m < 2 )
			{
				mmc5_mul [m] = data;
				return;
			}

			int i = addr - 0x5C00;
			if ( (unsigned) i < mmc5->exram_size )
			{
				mmc5->exram [i] = data;
				return;
			}
		}

		if ( vrc7 )
		{
			if ( addr == 0x9010 )
			{
				vrc7->write_reg( data );
				return;
			}

			if ( (unsigned) (addr - 0x9028) <= 0x08 )
			{
				vrc7->write_data( time(), data );
				return;
			}
		}
	}
	#endif

	// unmapped write

	#ifndef NDEBUG
	{
		// some games write to $8000 and $8001 repeatedly
		if ( addr == 0x8000 || addr == 0x8001 ) return;

		// probably namco sound mistakenly turned on in mck
		if ( addr == 0x4800 || addr == 0xF800 ) return;

		// memory mapper?
		if ( addr == 0xFFF8 ) return;

		debug_printf( "write_unmapped( 0x%04X, 0x%02X )\n", (unsigned) addr, (unsigned) data );
	}
	#endif
}

blargg_err_t Nsf_Emu::start_track_( int track )
{
	RETURN_ERR( Classic_Emu::start_track_( track ) );

	memset( low_mem, 0, sizeof low_mem );
	memset( sram,    0, sizeof sram );

	cpu::reset( unmapped_code ); // also maps low_mem
	cpu::map_code( sram_addr, sizeof sram, sram );
	for ( int i = 0; i < bank_count; ++i )
		cpu_write( bank_select_addr + i, initial_banks [i] );
	// nt-chiptune-player fork addition (Issue #578): FDS + bank-switched NSFs
	// reuse header banks[6]/[7] (already applied above via $5FFE/$5FFF) as the
	// initial $6000-$7FFF windows, applied via the FDS-only $5FF6/$5FF7
	// registers -- see NTCP-MODIFICATIONS.md.
	if ( fds && fds_bankswitched )
	{
		cpu_write( 0x5FF6, initial_banks [6] );
		cpu_write( 0x5FF7, initial_banks [7] );
	}

	apu.reset( pal_only, (header_.speed_flags & 0x20) ? 0x3F : 0 );
	live_voice_ = -1; // nt-chiptune-player fork addition (Issue #2446): the resets drop the live note
	live_apu_   = 0;
	rest_clocks_ = 0; // nt-chiptune-player fork addition (Issue #2519)
	apu.write_register( 0, 0x4015, 0x0F );
	apu.write_register( 0, 0x4017, (header_.speed_flags & 0x10) ? 0x80 : 0 );
	#if !NSF_EMU_APU_ONLY
	if ( mmc5 )
	{
		mmc5_mul [0] = 0;
		mmc5_mul [1] = 0;
		memset( mmc5->exram, 0, mmc5->exram_size );
	}

	{
		if ( namco ) namco->reset();
		if ( vrc6  ) vrc6 ->reset();
		if ( fme7  ) fme7 ->reset();
		if ( fds   ) fds  ->reset();
		if ( mmc5  ) mmc5 ->reset();
		if ( vrc7  ) vrc7 ->reset();
	}
	#endif

	play_ready = 4;
	play_extra = 0;
	next_play = play_period / clock_divisor;

	saved_state.pc = badop_addr;
	low_mem [0x1FF] = (badop_addr - 1) >> 8;
	low_mem [0x1FE] = (badop_addr - 1) & 0xFF;
	r.sp = 0xFD;
	r.pc = init_addr;
	r.a  = track;
	r.x  = pal_only;

	return 0;
}

blargg_err_t Nsf_Emu::run_clocks( blip_time_t& duration, int )
{
	set_time( 0 );
	while ( time() < duration )
	{
		nes_time_t end = min( (blip_time_t) next_play, duration );
		end = min( end, time() + 32767 ); // allows CPU to use 16-bit time delta
		if ( cpu::run( end ) )
		{
			if ( r.pc != badop_addr )
			{
				set_warning( "Emulation error (illegal instruction)" );
				r.pc++;
			}
			else
			{
				play_ready = 1;
				if ( saved_state.pc != badop_addr )
				{
					cpu::r = saved_state;
					saved_state.pc = badop_addr;
				}
				else
				{
					set_time( end );
				}
			}
		}

		if ( time() >= next_play )
		{
			nes_time_t period = (play_period + play_extra) / clock_divisor;
			play_extra = play_period - period * clock_divisor;
			next_play += period;
			if ( play_ready && !--play_ready )
			{
				check( saved_state.pc == badop_addr );
				if ( r.pc != badop_addr )
					saved_state = cpu::r;

				r.pc = play_addr;
				low_mem [0x100 + r.sp--] = (badop_addr - 1) >> 8;
				low_mem [0x100 + r.sp--] = (badop_addr - 1) & 0xFF;
				GME_FRAME_HOOK( this );
			}
		}
	}

	if ( cpu::error_count() )
	{
		cpu::clear_error_count();
		set_warning( "Emulation error (illegal instruction)" );
	}

	duration = time();
	next_play -= duration;
	check( next_play >= 0 );
	if ( next_play < 0 )
		next_play = 0;

	apu.end_frame( duration );

	#if !NSF_EMU_APU_ONLY
	{
		if ( namco ) namco->end_frame( duration );
		if ( vrc6  ) vrc6 ->end_frame( duration );
		if ( fme7  ) fme7 ->end_frame( duration );
		if ( fds   ) fds  ->end_frame( duration );
		if ( mmc5  ) mmc5 ->end_frame( duration );
		if ( vrc7  ) vrc7 ->end_frame( duration );
	}
	#endif

	// nt-chiptune-player fork addition (Issue #812): drop what the muted voices wrote
	// into mute_sink_ (nothing reads it). Must come after every end_frame() above, since
	// the expansion chips run their oscillators there. No sink end_frame(): it is never
	// read, so its time offset is never advanced and clear() alone resets it.
	if ( mute_sink_.clear_modified() )
		mute_sink_.clear();

	live_rest_changed( duration ); // nt-chiptune-player fork addition (Issue #2519)

	return 0;
}

// nt-chiptune-player fork addition (Issue #2519 / ADR 0161): how long every voice of the song has
// rested (the visualization's keyon of every row, across the 2A03 and the expansion chips, is
// false), in emulated clocks, checked once per frame (the observation interval). Once every voice
// has rested for 3 seconds, a live note pressed from then on rests at the largest volume of the
// whole run instead of the largest of its last note; the choice is made at the key press (the
// chips' live_v6) and kept until the key is released, so the chips' live_long_rest only stores
// the flag (Issue #2529; the VRC7 and the triangle have no such rest volume). It never reaches
// the output unless a live note is used.
void Nsf_Emu::live_rest_changed( int duration )
{
	bool any = false;
	for ( int i = 0; i < voice_count() && !any; i++ )
	{
		gme_nsf_channel_state_t st;
		channel_state( i, &st );
		any = st.enabled != 0;
	}
	long const limit = (long) (clock_rate_ * 3 + 0.5);
	if ( any )
		rest_clocks_ = 0;
	else if ( rest_clocks_ < limit )
		rest_clocks_ += duration;
	bool const long_rest = rest_clocks_ >= limit;
	apu.live_long_rest( long_rest );
	#if !NSF_EMU_APU_ONLY
	if ( mmc5  ) mmc5 ->live_long_rest( long_rest );
	if ( vrc6  ) vrc6 ->live_long_rest( long_rest );
	if ( fme7  ) fme7 ->live_long_rest( long_rest );
	if ( fds   ) fds  ->live_long_rest( long_rest );
	if ( namco ) namco->live_long_rest( long_rest );
	#endif
}

// nt-chiptune-player fork addition (Issue #558): read-only per-channel state
// snapshot. Dispatch mirrors set_voice() above exactly (same osc_count
// subtraction chain and the same VRC6 "put saw first" reindexing), so index
// `i` always names the same voice gme_voice_count()/apu_names does.
void Nsf_Emu::channel_state( int i, gme_nsf_channel_state_t* out ) const
{
	memset( out, 0, sizeof *out );
	if ( i < Nes_Apu::osc_count )
	{
		apu.get_osc_state( i, out );
		return;
	}
	i -= Nes_Apu::osc_count;

	#if !NSF_EMU_APU_ONLY
	#define HANDLE_CHIP_STATE(class, object) \
		if ( object ) \
		{ \
			if ( i < class::osc_count ) \
			{ \
				object->get_osc_state( i, out ); \
				return; \
			} \
			i -= class::osc_count; \
		}
	{
		if ( vrc6 )
		{
			if ( i < Nes_Vrc6_Apu::osc_count )
			{
				int j = i;
				if ( --j < 0 )
					j = 2; // put saw first, same remap as set_voice()
				vrc6->get_osc_state( j, out );
				return;
			}
			i -= Nes_Vrc6_Apu::osc_count;
		}
		HANDLE_CHIP_STATE(Nes_Namco_Apu, namco);
		HANDLE_CHIP_STATE(Nes_Fme7_Apu, fme7);
		HANDLE_CHIP_STATE(Nes_Fds_Apu, fds);
		HANDLE_CHIP_STATE(Nes_Mmc5_Apu, mmc5);
		HANDLE_CHIP_STATE(Nes_Vrc7_Apu, vrc7);
	}
	#undef HANDLE_CHIP_STATE
	#endif
}

// nt-chiptune-player fork addition (LGPL-2.1 modification): C API for
// gme_nsf_channel_state (declared in gme.h). This file is only compiled when
// USE_GME_NSF is enabled (see gme/CMakeLists.txt), so no #ifdef guard is
// needed here.
extern "C" BLARGG_EXPORT gme_err_t gme_nsf_channel_state( Music_Emu const* me, int index, gme_nsf_channel_state_t* out )
{
	if ( !me || !out )
		return "NULL parameter";
	if ( me->type() != Nsf_Emu::static_type() )
		return "Not an NSF emulator";
	Nsf_Emu const* nsf = static_cast<Nsf_Emu const*>( me );
	if ( (unsigned) index >= (unsigned) nsf->voice_count() )
		return "Voice index out of range";
	nsf->channel_state( index, out );
	return 0;
}

// nt-chiptune-player fork addition (Issue #2446 / ADR 0161): the APU that plays voice `index` by
// hand, and its oscillator there. Same dispatch order as set_voice() and channel_state(). Only
// the Nes_Apu-based voices are returned: the 2A03's squares and triangle and the MMC5's squares
// (ADR 0161, Issue #2445 addendum). Every other voice gets 0: the VRC6 voices (Issue #2453), the
// S5B tones (Issue #2454), the FDS wave (Issue #2456) and the N163 channels (Issue #2457) have a
// live oscillator too, but in Nes_Vrc6_Apu / Nes_Fme7_Apu / Nes_Fds_Apu / Nes_Namco_Apu, and the
// VRC7 channels (Issue #2455) are played through a write seam in Nes_Vrc7_Apu instead of an
// oscillator, so set_live_note() routes them through vrc6_osc_of() / fme7_osc_of() /
// fds_osc_of() / namco_osc_of() / vrc7_osc_of() instead. The other voices (2A03 noise and DMC,
// MMC5 PCM) have none.
Nes_Apu* Nsf_Emu::live_target( int i, int* local )
{
	*local = i;
	if ( i < Nes_Apu::osc_count )
		return i < 3 ? &apu : 0;
	i -= Nes_Apu::osc_count;

	#if !NSF_EMU_APU_ONLY
	{
		if ( vrc6 )
		{
			if ( i < Nes_Vrc6_Apu::osc_count ) return 0;
			i -= Nes_Vrc6_Apu::osc_count;
		}
		if ( namco )
		{
			if ( i < Nes_Namco_Apu::osc_count ) return 0;
			i -= Nes_Namco_Apu::osc_count;
		}
		if ( fme7 )
		{
			if ( i < Nes_Fme7_Apu::osc_count ) return 0;
			i -= Nes_Fme7_Apu::osc_count;
		}
		if ( fds )
		{
			if ( i < Nes_Fds_Apu::osc_count ) return 0;
			i -= Nes_Fds_Apu::osc_count;
		}
		if ( mmc5 )
		{
			if ( i < Nes_Mmc5_Apu::osc_count )
			{
				*local = i;
				return i < 2 ? mmc5 : 0;
			}
		}
	}
	#endif
	return 0;
}

// nt-chiptune-player fork addition (Issue #2453 / ADR 0161): the VRC6 oscillator of voice `index`
// (0, 1 = squares, 2 = saw), or -1. Same dispatch order as set_voice(): the VRC6 voices come right
// after the 2A03's, saw first.
int Nsf_Emu::vrc6_osc_of( int i ) const
{
	#if !NSF_EMU_APU_ONLY
	i -= Nes_Apu::osc_count;
	if ( vrc6 && (unsigned) i < (unsigned) Nes_Vrc6_Apu::osc_count )
		return i ? i - 1 : 2; // put saw first
	#endif
	return -1;
}

// nt-chiptune-player fork addition (Issue #2457 / ADR 0161): the N163 channel of voice `index`
// (0-7), or -1. Same dispatch order as set_voice(): the N163 voices come after the 2A03's and the
// VRC6's.
int Nsf_Emu::namco_osc_of( int i ) const
{
	#if !NSF_EMU_APU_ONLY
	i -= Nes_Apu::osc_count;
	if ( vrc6 )
		i -= Nes_Vrc6_Apu::osc_count;
	if ( namco && (unsigned) i < (unsigned) Nes_Namco_Apu::osc_count )
		return i;
	#endif
	return -1;
}

// nt-chiptune-player fork addition (Issue #2454 / ADR 0161): the S5B tone of voice `index` (0-2),
// or -1. Same dispatch order as set_voice(): the S5B voices come after the 2A03's, the VRC6's and
// the N163's.
int Nsf_Emu::fme7_osc_of( int i ) const
{
	#if !NSF_EMU_APU_ONLY
	i -= Nes_Apu::osc_count;
	if ( vrc6 )
		i -= Nes_Vrc6_Apu::osc_count;
	if ( namco )
		i -= Nes_Namco_Apu::osc_count;
	if ( fme7 && (unsigned) i < (unsigned) Nes_Fme7_Apu::osc_count )
		return i;
	#endif
	return -1;
}

// nt-chiptune-player fork addition (Issue #2456 / ADR 0161): the FDS wave of voice `index` (0), or
// -1. Same dispatch order as set_voice(): the FDS voice comes after the 2A03's, the VRC6's, the
// N163's and the S5B's.
int Nsf_Emu::fds_osc_of( int i ) const
{
	#if !NSF_EMU_APU_ONLY
	i -= Nes_Apu::osc_count;
	if ( vrc6 )
		i -= Nes_Vrc6_Apu::osc_count;
	if ( namco )
		i -= Nes_Namco_Apu::osc_count;
	if ( fme7 )
		i -= Nes_Fme7_Apu::osc_count;
	if ( fds && (unsigned) i < (unsigned) Nes_Fds_Apu::osc_count )
		return i;
	#endif
	return -1;
}

// nt-chiptune-player fork addition (Issue #2455 / ADR 0161): the VRC7 FM channel of voice `index`
// (0-5), or -1. Same dispatch order as set_voice(): the VRC7 voices come last.
int Nsf_Emu::vrc7_osc_of( int i ) const
{
	#if !NSF_EMU_APU_ONLY
	i -= Nes_Apu::osc_count;
	if ( vrc6 )
		i -= Nes_Vrc6_Apu::osc_count;
	if ( namco )
		i -= Nes_Namco_Apu::osc_count;
	if ( fme7 )
		i -= Nes_Fme7_Apu::osc_count;
	if ( fds )
		i -= Nes_Fds_Apu::osc_count;
	if ( mmc5 )
		i -= Nes_Mmc5_Apu::osc_count;
	if ( vrc7 && (unsigned) i < (unsigned) Nes_Vrc7_Apu::osc_count )
		return i;
	#endif
	return -1;
}

// nt-chiptune-player fork addition (Issue #2446 / ADR 0161): see gme_nsf_set_live_note in gme.h.
blargg_err_t Nsf_Emu::set_live_note( int index, int period )
{
	if ( index < -1 || index >= voice_count() )
		return "Voice index out of range";
	// The largest value the row's chip takes, in the unit of gme_nsf_channel_state_t.period
	// (ADR 0161, Issue #2445 addendum, decision 9.1). -1 (none) takes any of them.
	int limit = 0xFFFF;
	if ( index >= 0 )
	{
		gme_nsf_channel_state_t st;
		channel_state( index, &st );
		switch ( st.chip_id )
		{
		case 1:  limit = 0x1000; break; // VRC6: register value + 1
		case 5:  limit = 0x0FFF; break; // S5B (FME-7): 12-bit tone period
		case 2:						 // VRC7, FDS, N163: the normalized period
		case 3:
		case 4:  limit = 0xFFFF; break;
		default: limit = 0x07FF; break; // 2A03, MMC5: 11-bit timer period
		}
	}
	if ( period < 0 || period > limit )
		return "Period out of range";

	int local = 0;
	Nes_Apu* const target = (index >= 0) ? live_target( index, &local ) : 0;
	int const v6 = (index >= 0 && !target) ? vrc6_osc_of( index ) : -1; // Issue #2453
	int const s5 = (index >= 0 && !target && v6 < 0) ? fme7_osc_of( index ) : -1; // Issue #2454
	int const fd = (index >= 0 && !target && v6 < 0 && s5 < 0) ? fds_osc_of( index ) : -1; // Issue #2456
	int const nm = (index >= 0 && !target && v6 < 0 && s5 < 0 && fd < 0) ? namco_osc_of( index ) : -1; // Issue #2457
	int const v7 = (index >= 0 && !target && v6 < 0 && s5 < 0 && fd < 0 && nm < 0) ? vrc7_osc_of( index ) : -1; // Issue #2455
	if ( live_apu_ && live_apu_ != target )
		live_apu_->live_set( -1, 0, 0 );
	#if !NSF_EMU_APU_ONLY
	if ( vrc6 && v6 < 0 && vrc6->live_channel() >= 0 )
		vrc6->live_set( -1, 0, 0 );
	if ( fme7 && s5 < 0 && fme7->live_channel() >= 0 )
		fme7->live_set( -1, 0, 0 ); // Issue #2454
	if ( fds && fd < 0 && fds->live_channel() >= 0 )
		fds->live_set( -1, 0, 0 ); // Issue #2456
	if ( namco && nm < 0 && namco->live_channel() >= 0 )
		namco->live_set( -1, 0, 0 ); // Issue #2457
	if ( vrc7 && v7 < 0 && vrc7->live_channel() >= 0 )
		vrc7->live_set( -1, 0, 0 ); // Issue #2455
	#endif
	live_apu_   = target;
	live_voice_ = (target || v6 >= 0 || s5 >= 0 || fd >= 0 || nm >= 0 || v7 >= 0) ? index : -1;
	if ( live_voice_ < 0 )
		return 0; // no live note (-1, or a row without a live oscillator: nothing is replaced)

	Blip_Buffer* center = 0;
	Blip_Buffer* left   = 0;
	Blip_Buffer* right  = 0;
	voice_buffers( index, &center, &left, &right );
	if ( target )
		target->live_set( local, period, center );
	#if !NSF_EMU_APU_ONLY
	else if ( v6 >= 0 )
		vrc6->live_set( v6, period, center );
	else if ( s5 >= 0 )
		fme7->live_set( s5, period, center ); // Issue #2454
	else if ( fd >= 0 )
		fds->live_set( fd, period, center ); // Issue #2456
	else if ( nm >= 0 )
		namco->live_set( nm, period, center ); // Issue #2457
	else
		vrc7->live_set( v7, period, center ); // Issue #2455
	#endif
	return 0;
}

// nt-chiptune-player fork addition (Issue #2446 / ADR 0161): C API for gme_nsf_set_live_note
// (declared in gme.h). Same type check as the accessors around it.
extern "C" BLARGG_EXPORT gme_err_t gme_nsf_set_live_note( Music_Emu* me, int index, int period )
{
	if ( !me )
		return "NULL parameter";
	if ( me->type() != Nsf_Emu::static_type() )
		return "Not an NSF emulator";
	return static_cast<Nsf_Emu*>( me )->set_live_note( index, period );
}

// nt-chiptune-player fork addition (Issue #558): C API for
// gme_nsf_set_observe_interval_ms (declared in gme.h). Same rationale as
// gme_hes_set_observe_interval_ms (see Hes_Emu.cpp) -- the type check goes
// through gme_type_t because libgme is built with RTTI disabled.
extern "C" BLARGG_EXPORT gme_err_t gme_nsf_set_observe_interval_ms( Music_Emu* me, int msec )
{
	if ( !me )
		return "NULL parameter";
	if ( me->type() != Nsf_Emu::static_type() )
		return "Not an NSF emulator";
	return static_cast<Nsf_Emu*>( me )->set_observe_interval_ms( msec );
}
