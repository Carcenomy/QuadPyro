/* qpsound.c: HMI SOS digital calls (qpsos.h) on DirectSound (DX5), under Parallax's DIGI.C.
   Each sample Parallax starts becomes a voice: a duplicate of one static buffer per sound (made from
   the PIG's 8-bit unsigned mono 11025 Hz data on first use), with volume and pan set from SOS's
   ranges. _MAX_VOICES (32) handles, one per NV1 audio channel. DirectSound mixes on its own, so the
   SOS timer calls do nothing. MIDI: not yet (every call fails; DIGI.C then plays no music). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <dsound.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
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
void qp_sound_config(void)
{
	digi_driver_board = QP_DSOUND_BOARD;
	digi_midi_type = 0;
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
	(void)driver;
	if (!ds) return _ERR_NO_SLOTS;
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
WORD sosMIDIInitSystem(char *path, WORD debug) { (void)path; (void)debug; return 0; }
WORD sosMIDIUnInitSystem(void) { return 0; }
WORD sosMIDIInitDriver(WORD type, _SOS_MIDI_HARDWARE *hw, _SOS_MIDI_INIT_DRIVER *init, WORD *handle) { (void)type; (void)hw; (void)init; *handle = 0xffff; return 1; }
WORD sosMIDIUnInitDriver(WORD driver, WORD a) { (void)driver; (void)a; return 0; }
WORD sosMIDIResetDriver(WORD driver) { (void)driver; return 0; }
WORD sosMIDIEnableChannelStealing(WORD on) { (void)on; return 0; }
WORD sosMIDISetInsData(WORD driver, void *data, WORD a) { (void)driver; (void)data; (void)a; return 1; }
WORD sosMIDIInitSong(_SOS_MIDI_INIT_SONG *song, _SOS_MIDI_TRACK_DEVICE *map, WORD *handle) { (void)song; (void)map; *handle = 0xffff; return 1; }
WORD sosMIDIUnInitSong(WORD song) { (void)song; return 0; }
WORD sosMIDIStartSong(WORD song) { (void)song; return 1; }
WORD sosMIDIStopSong(WORD song) { (void)song; return 0; }
WORD sosMIDIPauseSong(WORD song, WORD a) { (void)song; (void)a; return 0; }
WORD sosMIDIResumeSong(WORD song) { (void)song; return 0; }
WORD sosMIDISetMasterVolume(int volume) { (void)volume; return 0; }

/* Gravis UltraSound patch loading (loadpats.c, not in the released source): MIDI is not here yet */
int loadpats(char *filename) { (void)filename; return 1; }
