/*
THE COMPUTER CODE CONTAINED HEREIN IS THE SOLE PROPERTY OF PARALLAX
SOFTWARE CORPORATION ("PARALLAX").  PARALLAX, IN DISTRIBUTING THE CODE TO
END-USERS, AND SUBJECT TO ALL OF THE TERMS AND CONDITIONS HEREIN, GRANTS A
ROYALTY-FREE, PERPETUAL LICENSE TO SUCH END-USERS FOR USE BY SUCH END-USERS
IN USING, DISPLAYING,  AND CREATING DERIVATIVE WORKS THEREOF, SO LONG AS
SUCH USE, DISPLAY OR CREATION IS FOR NON-COMMERCIAL, ROYALTY OR REVENUE
FREE PURPOSES.  IN NO EVENT SHALL THE END-USER USE THE COMPUTER CODE
CONTAINED HEREIN FOR REVENUE-BEARING PURPOSES.  THE END-USER UNDERSTANDS
AND AGREES TO THE TERMS HEREIN AND ACCEPTS THE SAME BY USE OF THIS FILE.
COPYRIGHT 1993-1998 PARALLAX SOFTWARE CORPORATION.  ALL RIGHTS RESERVED.
QuadPyro: derived from Parallax's Descent 1.5 source; see LICENSE.
*/
/* qpsound.c: HMI SOS digital calls (qpsos.h) on DirectSound (DX5), under Parallax's DIGI.C.
   Each sample Parallax starts becomes a voice: a duplicate of one static buffer per sound (made from
   the PIG's 8-bit unsigned mono 11025 Hz data on first use), with volume and pan set from SOS's
   ranges. _MAX_VOICES (32) handles, one per NV1 audio channel. DirectSound mixes on its own, so the
   SOS timer calls do nothing. MIDI: Descent's HMP songs on the Windows MIDI mapper (below). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <dsound.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <stdlib.h>
#include "qpsos.h"

extern int digi_driver_board, digi_midi_type;	/* DIGI.C (CONFIG.C reads them from descent.cfg) */
HWND qp_main_window(void);	/* qpnv.c */
void qp_log(const char *fmt, ...);

#define MAXSND 512	/* > MAX_SOUNDS (250) */
static LPDIRECTSOUND ds;
static LPDIRECTSOUNDBUFFER prim;
static struct { LPDIRECTSOUNDBUFFER b; const void *data; unsigned long len; } base[MAXSND];
static struct { LPDIRECTSOUNDBUFFER b; WORD id; } voice[_MAX_VOICES];
static int ds_failed;
long qp_snd_starts, qp_snd_refused;	/* whole run */

/* -nosound off and no sound card configured: DirectSound is the board (descent.cfg's DOS boards
   mean nothing here); MIDI stays off until the music path exists */
int FindArg(char *s);	/* ARGS.C */
void qp_sound_config(void)
{
	digi_driver_board = QP_DSOUND_BOARD;
	digi_midi_type = FindArg("-nomusic") ? 0 : QP_MIDI_WINMM;
}

static int ds_open(void)
{
	DSBUFFERDESC d;
	WAVEFORMATEX f;
	HRESULT hr;
	if (ds) return 1;
	if (ds_failed) return 0;
	if ((hr = DirectSoundCreate(NULL, &ds, NULL)) != DS_OK) { qp_log("qpsound: DirectSoundCreate failed (%08lx): unsupported, no sound\n", hr); ds_failed = 1; ds = NULL; return 0; }
	if ((hr = IDirectSound_SetCooperativeLevel(ds, qp_main_window(), DSSCL_PRIORITY)) != DS_OK) qp_log("qpsound: SetCooperativeLevel %08lx\n", hr);
	memset(&d, 0, sizeof(d));
	d.dwSize = sizeof(d); d.dwFlags = DSBCAPS_PRIMARYBUFFER;
	if (IDirectSound_CreateSoundBuffer(ds, &d, &prim, NULL) == DS_OK) {
		memset(&f, 0, sizeof(f));
		f.wFormatTag = WAVE_FORMAT_PCM; f.nChannels = 2; f.nSamplesPerSec = 22050; f.wBitsPerSample = 16;
		f.nBlockAlign = 4; f.nAvgBytesPerSec = 22050 * 4;
		hr = IDirectSoundBuffer_SetFormat(prim, &f);
		qp_log("qpsound: DirectSound up; primary 22050 Hz 16-bit stereo: %s\n", hr == DS_OK ? "set" : "refused (device default)");
	} else qp_log("qpsound: DirectSound up (no primary buffer access)\n");
	{	/* emulated (no DirectSound driver for the board: Windows mixes every voice on the CPU) or a driver */
		DSCAPS c;
		memset(&c, 0, sizeof(c)); c.dwSize = sizeof(c);
		if (IDirectSound_GetCaps(ds, &c) == DS_OK)
			qp_log("qpsound: caps: %s, flags %08lx, hw mixing buffers %lu, free %lu\n", (c.dwFlags & DSCAPS_EMULDRIVER) ? "EMULATED (CPU mixing)" : "driver", (unsigned long)c.dwFlags, (unsigned long)c.dwMaxHwMixingAllBuffers, (unsigned long)c.dwFreeHwMixingAllBuffers);
		else qp_log("qpsound: GetCaps failed\n");
	}
	return 1;
}

static void voice_free(int h)
{
	if (voice[h].b) { IDirectSoundBuffer_Stop(voice[h].b); IDirectSoundBuffer_Release(voice[h].b); voice[h].b = NULL; }
}

WORD sosDIGIInitSystem(char *path, WORD debug) { (void)path; (void)debug; return 0; }
WORD sosDIGIUnInitSystem(void)
{
	int i;
	for (i = 0; i < _MAX_VOICES; i++) voice_free(i);
	for (i = 0; i < MAXSND; i++) if (base[i].b) { IDirectSoundBuffer_Release(base[i].b); base[i].b = NULL; }
	if (prim) { IDirectSoundBuffer_Release(prim); prim = NULL; }
	if (ds) { IDirectSound_Release(ds); ds = NULL; }
	return 0;
}
WORD sosDIGIInitDriver(WORD board, _SOS_HARDWARE *hw, _SOS_INIT_DRIVER *init, WORD *handle)
{
	(void)hw; (void)init;
	if (board != QP_DSOUND_BOARD || !ds_open()) return 1;
	*handle = 0;
	return 0;
}
WORD sosDIGIUnInitDriver(WORD driver, WORD a, WORD b) { (void)driver; (void)a; (void)b; return sosDIGIUnInitSystem(); }

static LPDIRECTSOUNDBUFFER base_get(WORD id, const void *data, unsigned long len)
{
	DSBUFFERDESC d;
	WAVEFORMATEX f;
	void *p1, *p2;
	DWORD n1, n2;
	if (id >= MAXSND || !data || !len) return NULL;
	if (base[id].b && base[id].data == data && base[id].len == len) return base[id].b;
	if (base[id].b) { IDirectSoundBuffer_Release(base[id].b); base[id].b = NULL; }
	memset(&f, 0, sizeof(f));
	f.wFormatTag = WAVE_FORMAT_PCM; f.nChannels = 1; f.nSamplesPerSec = 11025; f.wBitsPerSample = 8;
	f.nBlockAlign = 1; f.nAvgBytesPerSec = 11025;
	memset(&d, 0, sizeof(d));
	d.dwSize = sizeof(d); d.dwFlags = DSBCAPS_STATIC | DSBCAPS_CTRLVOLUME | DSBCAPS_CTRLPAN | DSBCAPS_GLOBALFOCUS;
	d.dwBufferBytes = len; d.lpwfxFormat = &f;
	if (IDirectSound_CreateSoundBuffer(ds, &d, &base[id].b, NULL) != DS_OK) { base[id].b = NULL; return NULL; }
	if (IDirectSoundBuffer_Lock(base[id].b, 0, len, &p1, &n1, &p2, &n2, 0) == DS_OK) {
		memcpy(p1, data, n1);
		if (p2) memcpy(p2, (const char *)data + n1, n2);
		IDirectSoundBuffer_Unlock(base[id].b, p1, n1, p2, n2);
	}
	base[id].data = data; base[id].len = len;
	return base[id].b;
}

/* SOS volume 0..0x7fff (linear) -> DirectSound hundredths of a dB */
static LONG ds_volume(WORD v)
{
	if (v == 0) return DSBVOLUME_MIN;
	{
		double db = 2000.0 * log10((double)(v > 0x7fff ? 0x7fff : v) / 32767.0);
		return db < DSBVOLUME_MIN ? DSBVOLUME_MIN : (LONG)db;
	}
}
/* SOS pan 0..0xffff (0x8000 centre) -> DirectSound pan (attenuation of the far side, 1/100 dB) */
static LONG ds_pan(WORD p)
{
	double x = ((double)p - 32768.0) / 32768.0, g;
	if (x > 1) x = 1;
	if (x < -1) x = -1;
	g = 1.0 - (x < 0 ? -x : x);
	if (g < 1e-4) return x < 0 ? DSBPAN_LEFT : DSBPAN_RIGHT;
	{
		LONG a = (LONG)(-2000.0 * log10(g));
		if (a > 10000) a = 10000;
		return x < 0 ? -a : a;
	}
}

WORD sosDIGIStartSample(WORD driver, _SOS_START_SAMPLE *s)
{
	LPDIRECTSOUNDBUFFER b;
	int h;
	static int nosfx = -1;	/* -qpnosfx: no sound effects, music still on (timing what each costs) */
	(void)driver;
	if (nosfx < 0) nosfx = FindArg("-qpnosfx") != 0;
	if (!ds || nosfx) return _ERR_NO_SLOTS;
	for (h = 0; h < _MAX_VOICES; h++) {	/* a free voice: none, or one that has finished */
		DWORD st = 0;
		if (!voice[h].b) break;
		if (IDirectSoundBuffer_GetStatus(voice[h].b, &st) == DS_OK && !(st & DSBSTATUS_PLAYING)) { voice_free(h); break; }
	}
	if (h == _MAX_VOICES) { qp_snd_refused++; return _ERR_NO_SLOTS; }
	if ((b = base_get(s->wSampleID, s->lpSamplePtr, s->dwSampleSize)) == NULL) { qp_snd_refused++; return _ERR_NO_SLOTS; }
	if (IDirectSound_DuplicateSoundBuffer(ds, b, &voice[h].b) != DS_OK) { voice[h].b = NULL; qp_snd_refused++; return _ERR_NO_SLOTS; }
	voice[h].id = s->wSampleID;
	IDirectSoundBuffer_SetVolume(voice[h].b, (s->wSampleFlags & _VOLUME) ? ds_volume(s->wVolume) : 0);
	IDirectSoundBuffer_SetPan(voice[h].b, (s->wSampleFlags & _PANNING) ? ds_pan(s->wSamplePanLocation) : 0);
	IDirectSoundBuffer_SetCurrentPosition(voice[h].b, 0);
	IDirectSoundBuffer_Play(voice[h].b, 0, 0, ((s->wSampleFlags & _LOOPING) || s->wLoopCount == 0xffff) ? DSBPLAY_LOOPING : 0);
	qp_snd_starts++;
	return (WORD)h;
}
WORD sosDIGIStopSample(WORD driver, WORD h) { (void)driver; if (h < _MAX_VOICES) voice_free(h); return 0; }
WORD sosDIGISampleDone(WORD driver, WORD h)
{
	DWORD st = 0;
	(void)driver;
	if (h >= _MAX_VOICES || !voice[h].b) return 1;
	if (IDirectSoundBuffer_GetStatus(voice[h].b, &st) != DS_OK) return 1;
	return (st & DSBSTATUS_PLAYING) ? 0 : 1;
}
WORD sosDIGIGetSampleHandle(WORD driver, WORD id)
{
	int h;
	(void)driver;
	for (h = 0; h < _MAX_VOICES; h++) if (voice[h].b && voice[h].id == id && !sosDIGISampleDone(0, (WORD)h)) return (WORD)h;
	return _ERR_NO_SLOTS;
}
WORD sosDIGISetSampleVolume(WORD driver, WORD h, WORD v) { (void)driver; if (h < _MAX_VOICES && voice[h].b) IDirectSoundBuffer_SetVolume(voice[h].b, ds_volume(v)); return 0; }
WORD sosDIGISetPanLocation(WORD driver, WORD h, WORD p) { (void)driver; if (h < _MAX_VOICES && voice[h].b) IDirectSoundBuffer_SetPan(voice[h].b, ds_pan(p)); return 0; }
WORD sosDIGISamplesPlaying(WORD driver) { int h, n = 0; (void)driver; for (h = 0; h < _MAX_VOICES; h++) if (!sosDIGISampleDone(0, (WORD)h)) n++; return (WORD)n; }
char *sosGetErrorString(WORD err) { static char s[48]; sprintf(s, "SOS stand-in error %u (DirectSound)", (unsigned)err); return s; }

WORD sosTIMERInitSystem(WORD rate, WORD debug) { (void)rate; (void)debug; return 0; }
WORD sosTIMERUnInitSystem(WORD a) { (void)a; return 0; }
WORD sosTIMERRegisterEvent(WORD rate, void *fn, WORD *handle) { (void)rate; (void)fn; *handle = 0; return 0; }
WORD sosTIMERRemoveEvent(WORD handle) { (void)handle; return 0; }
void sosTIMERHandler(void) { }

void *_lpSOSMIDITrack[1][_SOS_MIDI_MAX_TRACKS];

/* ======== MIDI: Descent's HMI .hmp songs on the Windows MIDI mapper (Wub: the NV1 WaveTable driver) ========
   HMP layout (checked against DESCENT.HOG): "HMIMIDIP" at 0, track count at 0x30, ticks per second at
   0x38 (120), tracks from 0x308, each a 12-byte header (int32 track number, int32 length including the
   header, int32 0) then events: a delay in 7-bit groups, least significant first, the last group's byte
   with bit 7 set; then a full status byte and its data (no running status), FF meta events with a
   standard MIDI length. HMI's own controllers 102..119 (loop markers, values above 127) are dropped.
   All tracks are merged into one time-ordered list and played by a thread with midiOutShortMsg; no
   midiStream and no SysEx (notes/nv1-notes.md: the NV1 driver refuses SysEx and goes silent after a
   stream stop / restart). Master volume scales each channel's controller 7. */
typedef struct { unsigned long tick, seq; DWORD msg; } mev;
static HMIDIOUT hmo;
static int midi_open_ok;
static mev *song_ev;
static int song_n, song_loop, song_tps = 120;
static volatile int play_on, play_quit;
static HANDLE play_thread;
static CRITICAL_SECTION midi_cs;
static int midi_cs_ok;
static int master_vol = 127, chan_vol[16];

static void midi_lock(void) { if (!midi_cs_ok) { InitializeCriticalSection(&midi_cs); midi_cs_ok = 1; } EnterCriticalSection(&midi_cs); }
static void midi_unlock(void) { LeaveCriticalSection(&midi_cs); }

static void midi_send(DWORD m)	/* caller holds the lock */
{
	if (!hmo) return;
	if ((m & 0xf0) == 0xb0 && ((m >> 8) & 0x7f) == 7) {	/* channel volume: remember, send scaled */
		int ch = m & 15, v = (m >> 16) & 0x7f;
		chan_vol[ch] = v;
		m = (m & 0xffff) | ((DWORD)(v * master_vol / 127) << 16);
	}
	midiOutShortMsg(hmo, m);
}
static void midi_all_off(void)	/* caller holds the lock */
{
	int ch;
	if (!hmo) return;
	for (ch = 0; ch < 16; ch++) {
		midiOutShortMsg(hmo, 0xb0 | ch | (64 << 8));	/* sustain off */
		midiOutShortMsg(hmo, 0xb0 | ch | (123 << 8));	/* all notes off */
		midiOutShortMsg(hmo, 0xb0 | ch | (120 << 8));	/* all sound off */
	}
}

static int ev_cmp(const void *a, const void *b)
{
	const mev *x = (const mev *)a, *y = (const mev *)b;
	if (x->tick != y->tick) return x->tick < y->tick ? -1 : 1;
	return x->seq < y->seq ? -1 : x->seq > y->seq ? 1 : 0;	/* same tick: file order */
}
static int hmi_var(const unsigned char *p, const unsigned char *e, unsigned long *v)
{
	const unsigned char *s = p;
	unsigned long x = 0;
	int sh = 0;
	while (p < e && !(*p & 0x80)) { x |= (unsigned long)(*p++) << sh; sh += 7; }
	if (p >= e) return 0;
	x |= (unsigned long)(*p++ & 0x7f) << sh;
	*v = x;
	return (int)(p - s);
}
static int std_var(const unsigned char *p, const unsigned char *e, unsigned long *v)
{
	const unsigned char *s = p;
	unsigned long x = 0;
	while (p < e) { x = (x << 7) | (*p & 0x7f); if (!(*p++ & 0x80)) { *v = x; return (int)(p - s); } }
	return 0;
}
/* the song as one sorted event list; 0 if not an HMP */
static int hmp_parse(const unsigned char *d, long len)
{
	long o = 0x308;
	int ntr, t, cap = 4096, n = 0;
	mev *ev;
	if (len < 0x308 || memcmp(d, "HMIMIDIP", 8)) return 0;
	ntr = *(const int *)(d + 0x30);
	song_tps = *(const int *)(d + 0x38);
	if (song_tps < 1 || song_tps > 10000) song_tps = 120;
	if (ntr < 1 || ntr > 64) return 0;
	ev = (mev *)malloc(cap * sizeof(mev));
	if (!ev) return 0;
	for (t = 0; t < ntr && o + 12 <= len; t++) {
		long tl = *(const int *)(d + o + 4);
		const unsigned char *p = d + o + 12, *e = d + o + tl;
		unsigned long tick = 0;
		if (tl < 12 || o + tl > len) break;
		while (p < e) {
			unsigned long dt, ml;
			int k = hmi_var(p, e, &dt), st, nd;
			if (!k) break;
			p += k; tick += dt;
			if (p >= e) break;
			st = *p++;
			if (st == 0xff) {	/* meta: type, length, data */
				if (p >= e) break;
				p++;
				k = std_var(p, e, &ml);
				if (!k) break;
				p += k + ml;
				continue;
			}
			if (st == 0xf0 || st == 0xf7) {	/* SysEx: skipped */
				k = std_var(p, e, &ml);
				if (!k) break;
				p += k + ml;
				continue;
			}
			if (!(st & 0x80)) break;	/* not an event: stop this track */
			nd = ((st & 0xf0) == 0xc0 || (st & 0xf0) == 0xd0) ? 1 : 2;
			if (p + nd > e) break;
			if ((st & 0xf0) == 0xb0 && p[0] >= 102 && p[0] <= 119) { p += nd; continue; }	/* HMI's controllers */
			if (n == cap) { mev *ne = (mev *)realloc(ev, (cap *= 2) * sizeof(mev)); if (!ne) break; ev = ne; }
			ev[n].tick = tick; ev[n].seq = (unsigned long)n;
			ev[n].msg = (DWORD)st | ((DWORD)(p[0] & 0x7f) << 8) | (nd > 1 ? ((DWORD)(p[1] & 0x7f) << 16) : 0);
			n++;
			p += nd;
		}
		o += tl;
	}
	qsort(ev, n, sizeof(mev), ev_cmp);
	song_ev = ev; song_n = n;
	return n > 0;
}

/* The player sleeps until the next event is due (at most 20 ms, so a song started or stopped is picked up
   promptly) instead of waking every 5 ms: each wake pauses the game mid-frame, and the NV1's FIFO holds
   only ~5 us of work, so the card idles through it (Wub ROUTE1: music on cost ~10% of the frame rate).
   Events are sent exactly when they were before (same clock, same order). -qpmidipoll: the old 5 ms poll.
   qp_midi_wakes counts wakes (qpprof4). */
long qp_midi_wakes;
static DWORD WINAPI play_proc(LPVOID arg)
{
	DWORD t0 = timeGetTime();
	int i = 0, poll = FindArg("-qpmidipoll") != 0;
	(void)arg;
	while (!play_quit) {
		DWORD wait = 20;
		midi_lock();
		qp_midi_wakes++;
		if (play_on && song_ev) {
			unsigned long now = (unsigned long)((timeGetTime() - t0) * (__int64)song_tps / 1000);
			while (i < song_n && song_ev[i].tick <= now) midi_send(song_ev[i++].msg);
			if (i >= song_n) {
				if (song_loop) { i = 0; t0 = timeGetTime(); wait = 0; }
				else play_on = 0;
			} else if (song_tps > 0) {	/* ms until the next event's tick (rounded down: never late) */
				__int64 due = (__int64)song_ev[i].tick * 1000 / song_tps;
				__int64 el = (__int64)(timeGetTime() - t0);
				wait = due > el ? (DWORD)(due - el) : 0;
				if (wait > 20) wait = 20;
			}
		} else { i = 0; t0 = timeGetTime(); }
		midi_unlock();
		Sleep(poll ? 5 : (wait ? wait : 1));
	}
	return 0;
}

WORD sosMIDIInitSystem(char *path, WORD debug) { (void)path; (void)debug; return 0; }
WORD sosMIDIUnInitSystem(void) { return 0; }
WORD sosMIDIInitDriver(WORD type, _SOS_MIDI_HARDWARE *hw, _SOS_MIDI_INIT_DRIVER *init, WORD *handle)
{
	MMRESULT r;
	DWORD tid;
	(void)hw; (void)init;
	if (type != QP_MIDI_WINMM) return 1;
	if (!hmo) {
		if ((r = midiOutOpen(&hmo, MIDI_MAPPER, 0, 0, CALLBACK_NULL)) != MMSYSERR_NOERROR) { qp_log("qpsound: midiOutOpen failed (%u): no music\n", (unsigned)r); hmo = NULL; return 1; }
		{
			MIDIOUTCAPS caps;
			if (midiOutGetDevCaps((UINT)MIDI_MAPPER, &caps, sizeof(caps)) == MMSYSERR_NOERROR) qp_log("qpsound: MIDI out through \"%s\"\n", caps.szPname);
		}
	}
	if (!play_thread) {
		timeBeginPeriod(1);
		play_quit = 0;
		play_thread = CreateThread(NULL, 0, play_proc, NULL, 0, &tid);	/* Win95: lpThreadId must not be NULL */
		if (play_thread) SetThreadPriority(play_thread, THREAD_PRIORITY_HIGHEST);
	}
	*handle = 0;
	return 0;
}
WORD sosMIDIUnInitDriver(WORD driver, WORD a)
{
	(void)driver; (void)a;
	if (play_thread) { play_quit = 1; WaitForSingleObject(play_thread, 1000); CloseHandle(play_thread); play_thread = NULL; timeEndPeriod(1); }
	if (hmo) { midi_lock(); midi_all_off(); midi_unlock(); midiOutClose(hmo); hmo = NULL; }
	return 0;
}
WORD sosMIDIResetDriver(WORD driver) { (void)driver; if (hmo) { midi_lock(); midi_all_off(); midi_unlock(); } return 0; }
WORD sosMIDIEnableChannelStealing(WORD on) { (void)on; return 0; }
WORD sosMIDISetInsData(WORD driver, void *data, WORD a) { (void)driver; (void)data; (void)a; return 0; }
WORD sosMIDIInitSong(_SOS_MIDI_INIT_SONG *song, _SOS_MIDI_TRACK_DEVICE *map, WORD *handle)
{
	(void)map;
	*handle = 0xffff;
	if (!hmo || !song || !song->lpSongData) return 1;
	midi_lock();
	play_on = 0;
	free(song_ev); song_ev = NULL; song_n = 0;
	if (!hmp_parse((const unsigned char *)song->lpSongData, 1L << 24)) { midi_unlock(); qp_log("qpsound: song not HMP: no music\n"); return 1; }
	song_loop = song->lpSongCallback != NULL;	/* DIGI.C loops a song through this callback */
	midi_unlock();
	*handle = 0;
	return 0;
}
WORD sosMIDIUnInitSong(WORD song)
{
	(void)song;
	midi_lock();
	play_on = 0; midi_all_off();
	free(song_ev); song_ev = NULL; song_n = 0;
	midi_unlock();
	return 0;
}
WORD sosMIDIStartSong(WORD song)
{
	int ch;
	(void)song;
	if (!song_ev) return 1;
	midi_lock();
	for (ch = 0; ch < 16; ch++) chan_vol[ch] = 100;
	midi_all_off();
	play_on = 1;
	midi_unlock();
	return 0;
}
WORD sosMIDIStopSong(WORD song) { (void)song; midi_lock(); play_on = 0; midi_all_off(); midi_unlock(); return 0; }
WORD sosMIDIPauseSong(WORD song, WORD a) { (void)a; return sosMIDIStopSong(song); }
WORD sosMIDIResumeSong(WORD song) { (void)song; if (song_ev) { midi_lock(); play_on = 1; midi_unlock(); } return 0; }
WORD sosMIDISetMasterVolume(int volume)
{
	int ch;
	if (volume < 0) volume = 0;
	if (volume > 127) volume = 127;
	if (!hmo) { master_vol = volume; return 0; }
	midi_lock();
	master_vol = volume;
	for (ch = 0; ch < 16; ch++) midiOutShortMsg(hmo, 0xb0 | ch | (7 << 8) | ((DWORD)(chan_vol[ch] * master_vol / 127) << 16));
	midi_unlock();
	return 0;
}

/* Gravis UltraSound patch loading (loadpats.c, not in the released source): not used (General MIDI) */
int loadpats(char *filename) { (void)filename; return 1; }
