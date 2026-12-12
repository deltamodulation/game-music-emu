// Nintendo NES/Famicom NSF music file emulator

// Game_Music_Emu https://bitbucket.org/mpyne/game-music-emu/
// Modified 2026-09-22 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md
// Modified 2026-12-07 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md
// Modified 2026-12-08 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md
// Modified 2026-12-12 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md
#ifndef NSF_EMU_H
#define NSF_EMU_H

#include "Classic_Emu.h"
#include "Nes_Apu.h"
#include "Nes_Cpu.h"

class Nsf_Emu : private Nes_Cpu, public Classic_Emu {
	typedef Nes_Cpu cpu;
public:
	// Equalizer profiles for US NES and Japanese Famicom
	static equalizer_t const nes_eq;
	static equalizer_t const famicom_eq;

	// NSF file header
	enum { header_size = 0x80 };
	struct header_t
	{
		char tag [5];
		byte vers;
		byte track_count;
		byte first_track;
		byte load_addr [2];
		byte init_addr [2];
		byte play_addr [2];
		char game [32];
		char author [32];
		char copyright [32];
		byte ntsc_speed [2];
		byte banks [8];
		byte pal_speed [2];
		byte speed_flags;
		byte chip_flags;
		byte unused [4];
	};

	// Header for currently loaded file
	header_t const& header() const { return header_; }

	static gme_type_t static_type() { return gme_nsf_type; }

public:
	// deprecated
	using Music_Emu::load;
	blargg_err_t load( header_t const& h, Data_Reader& in ) // use Remaining_Reader
			{ return load_remaining_( &h, sizeof h, in ); }

public:
	Nsf_Emu();
	~Nsf_Emu();
	Nes_Apu* apu_() { return &apu; }

	// nt-chiptune-player fork addition (Issue #558): read-only per-channel
	// state snapshot, dispatched to whichever chip owns voice `i` (see
	// gme_nsf_channel_state in gme.h). index ordering matches set_voice()/
	// gme_voice_count() exactly (same dispatch order, including the VRC6
	// "saw first" reordering below).
	void channel_state( int i, struct gme_nsf_channel_state_t* out ) const;

	// nt-chiptune-player fork addition (Issue #558): opt-in observation
	// granularity, delegated to the Classic_Emu base (see
	// gme_nsf_set_observe_interval_ms in gme.h).
	blargg_err_t set_observe_interval_ms( int msec ) { return set_buffer_length_ms( msec ); }

	// nt-chiptune-player fork addition (Issue #2446 / ADR 0161): live note for the play mode,
	// handed to the chip that owns voice `index` (see gme_nsf_set_live_note in gme.h).
	blargg_err_t set_live_note( int index, int period );
protected:
	blargg_err_t track_info_( track_info_t*, int track ) const;
	blargg_err_t load_( Data_Reader& );
	blargg_err_t start_track_( int );
	blargg_err_t run_clocks( blip_time_t&, int );
	void set_tempo_( double );
	void set_voice( int, Blip_Buffer*, Blip_Buffer*, Blip_Buffer* );
	void update_eq( blip_eq_t const& );
	void unload();
protected:
	enum { bank_count = 8 };
	byte initial_banks [bank_count];
	// nt-chiptune-player fork addition (Issue #578): true when the header
	// declares bank switching (see load_()). Gates whether banks[6]/[7] are
	// also applied to the FDS-only $5FF6/$5FF7 registers ($6000-$7FFF window)
	// in start_track_ -- see NTCP-MODIFICATIONS.md.
	bool fds_bankswitched;
	nes_addr_t init_addr;
	nes_addr_t play_addr;
	double clock_rate_;
	// nt-chiptune-player fork addition (Issue #812): destination for voices muted
	// by mute_voices_(). See set_voice() in Nsf_Emu.cpp.
	Blip_Buffer mute_sink_;
	bool pal_only;
	// nt-chiptune-player fork addition (Issue #2446): the voice played by hand (-1 = none) and
	// the APU that plays it (apu, or mmc5 for the MMC5 squares; 0 for a VRC6 voice, which vrc6
	// plays -- Issue #2453 --, for an S5B voice, which fme7 plays -- Issue #2454 --, for the FDS
	// voice, which fds plays -- Issue #2456 -- and for a VRC7 voice, which vrc7 plays through its
	// write seam, not an oscillator -- Issue #2455).
	int live_voice_;
	Nes_Apu* live_apu_;
	Nes_Apu* live_target( int index, int* local );
	int vrc6_osc_of( int index ) const;
	int fme7_osc_of( int index ) const;
	int fds_osc_of( int index ) const;  // Issue #2456
	int namco_osc_of( int index ) const; // Issue #2457
	int vrc7_osc_of( int index ) const; // Issue #2455
	// nt-chiptune-player fork addition (Issue #2519): CPU clocks every voice has rested for
	// (counted up to 3 seconds only), see run_clocks().
	long rest_clocks_;
	void live_rest_changed( int duration );

	// timing
	Nes_Cpu::registers_t saved_state;
	nes_time_t next_play;
	nes_time_t play_period;
	int play_extra;
	int play_ready;

	enum { rom_begin = 0x8000 };
	enum { bank_select_addr = 0x5FF8 };
	enum { bank_size = 0x1000 };
	Rom_Data<bank_size> rom;

public: private: friend class Nes_Cpu;
	void cpu_jsr( nes_addr_t );
	int cpu_read( nes_addr_t );
	void cpu_write( nes_addr_t, int );
	void cpu_write_misc( nes_addr_t, int );
	enum { badop_addr = bank_select_addr };

private:
	byte mmc5_mul [2];

	class Nes_Namco_Apu* namco;
	class Nes_Vrc6_Apu*  vrc6;
	class Nes_Fme7_Apu*  fme7;
	class Nes_Fds_Apu*   fds;
	class Nes_Mmc5_Apu*  mmc5;
	class Nes_Vrc7_Apu*  vrc7;
	Nes_Apu apu;
	blargg_vector<const char*> apu_names;
	static int pcm_read( void*, nes_addr_t );
	blargg_err_t init_sound();

	header_t header_;

	enum { sram_addr = 0x6000 };
	byte sram [0x2000];
	byte unmapped_code [Nes_Cpu::page_size + 8];
};

#endif
