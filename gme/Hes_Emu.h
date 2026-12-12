// TurboGrafx-16/PC Engine HES music file emulator

// Game_Music_Emu https://bitbucket.org/mpyne/game-music-emu/
// Modified 2026-08-17, 2026-08-19 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md
// Modified 2026-09-04 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md
// Modified 2026-12-04 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md
// Modified 2026-12-12 by nt-chiptune-player project -- see NTCP-MODIFICATIONS.md
#ifndef HES_EMU_H
#define HES_EMU_H

#include "Classic_Emu.h"
#include "Hes_Apu.h"
#include "Hes_Apu_Adpcm.h"
#include "Hes_Cpu.h"

class Hes_Emu : private Hes_Cpu, public Classic_Emu {
	typedef Hes_Cpu cpu;
public:
	// HES file header
	enum { header_size = 0x20 };
	struct header_t
	{
		byte tag [4];
		byte vers;
		byte first_track;
		byte init_addr [2];
		byte banks [8];
		byte data_tag [4];
		byte size [4];
		byte addr [4];
		byte unused [4];
	};

	// Header for currently loaded file
	header_t const& header() const { return header_; }

	static gme_type_t static_type() { return gme_hes_type; }

	// nt-chiptune-player fork addition: read-only per-channel state snapshot,
	// delegated to the APU (see gme_hes_channel_state in gme.h).
	void channel_state( int i, gme_hes_channel_state_t* out ) const { apu.get_osc_state( i, out ); }

	// nt-chiptune-player fork addition (Issue #321): opt-in observation
	// granularity, delegated to the Classic_Emu base (see
	// gme_hes_set_observe_interval_ms in gme.h).
	blargg_err_t set_observe_interval_ms( int msec ) { return set_buffer_length_ms( msec ); }

	// nt-chiptune-player fork addition (Issue #2391 / ADR 0161): live note for the play mode,
	// delegated to the APU (see gme_hes_set_live_note in gme.h).
	blargg_err_t set_live_note( int index, int period );

public:
	Hes_Emu();
	~Hes_Emu();
protected:
	blargg_err_t track_info_( track_info_t*, int track ) const;
	blargg_err_t load_( Data_Reader& );
	blargg_err_t start_track_( int );
	blargg_err_t run_clocks( blip_time_t&, int );
	void set_tempo_( double );
	void set_voice( int, Blip_Buffer*, Blip_Buffer*, Blip_Buffer* );
	void update_eq( blip_eq_t const& );
	void unload();
public: private: friend class Hes_Cpu;
	byte* write_pages [page_count + 1]; // 0 if unmapped or I/O space

	int cpu_read_( hes_addr_t );
	int cpu_read( hes_addr_t );
	void cpu_write_( hes_addr_t, int data );
	void cpu_write( hes_addr_t, int );
	void cpu_write_vdp( int addr, int data );
	byte const* cpu_set_mmr( int page, int bank );
	int cpu_done();
private:
	Rom_Data<page_size> rom;
	header_t header_;
	hes_time_t play_period;
	hes_time_t last_frame_hook;
	int timer_base;

	struct {
		hes_time_t last_time;
		int32_t count;
		int32_t load;
		int raw_load;
		byte enabled;
		byte fired;
	} timer;

	struct {
		hes_time_t next_vbl;
		byte latch;
		byte control;
	} vdp;

	struct {
		hes_time_t timer;
		hes_time_t vdp;
		byte disables;
	} irq;

	void recalc_timer_load();

	// nt-chiptune-player fork addition (Issue #2391): where the voice that is being played by
	// hand writes its own (silenced) output; cleared after every frame like Nsf_Emu::mute_sink_.
	Blip_Buffer mute_sink_;

	// nt-chiptune-player fork addition (Issue #2519): clocks every voice has rested for (counted
	// up to long_rest_clocks only), see run_clocks().
	enum { long_rest_clocks = 3 * 7159091 };
	blip_time_t rest_clocks_;

	// large items
	Hes_Apu apu;
	Hes_Apu_Adpcm adpcm;
	byte sgx [3 * page_size + cpu_padding];

	void irq_changed();
	void run_until( hes_time_t );
};

#endif
