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
/* qpsos.h: the part of HMI's SOS sound library API that Parallax's DIGI.C calls, for the DIGI.C code
   restored from the released source's comments (tools/d1patches.py). Digital samples are played by
   qpsound.c on DirectSound; MIDI music is not here yet (its calls fail, so DIGI.C runs without it).
   Names, fields and value ranges follow DIGI.C's use: volume 0..0x7fff linear, pan 0..0xffff
   (0x8000 centre), handles below _MAX_VOICES, wLoopCount -1 = loop. */
#ifndef QPSOS_H
#define QPSOS_H

#ifndef near
#define near
#endif
#ifndef _far
#define _far
#endif
#define _NULL 0
#define _TRUE 1
#define _FALSE 0
#ifndef LONG
#define LONG long
#endif
typedef unsigned long DWORD_SOS;

#define _MAX_VOICES 32	/* the NV1's 32 audio channels: 16 one-shot channels + 16 sound objects in DIGI.C */
#define _ERR_NO_SLOTS 0xffff
#define _CENTER_CHANNEL 0
#define _VOLUME 0x0001
#define _PANNING 0x0002
#define _LOOPING 0x0004
#define _SOS_DEBUG_NORMAL 0
#define _SOS_DEBUG_NO_TIMER 1
#define _SOS_MIDI_MAX_TRACKS 32
#define _MIDI_MAP_TRACK 0xff

/* board ids DIGI.C compares against (HMI's values are not in the released source; these only need to
   differ from QP_DSOUND_BOARD) */
#define _GUS_8_ST 0xe010
#define _RAP10_8_MONO 0xe011
#define _MIDI_GUS 0xa010
#define _MIDI_FM 0xa011
#define _MIDI_OPL3 0xa012
#define QP_DSOUND_BOARD 0xe0d5	/* ours: DirectSound */
#define QP_MIDI_WINMM 0xa0d5	/* ours: the Windows MIDI mapper (qpsound.c) */

#pragma pack(push, 1)	/* DIGI.C is built /Zp1, qpsound.c with DirectSound's default packing */
typedef struct {
	WORD wLoopCount, wChannel, wVolume, wSampleID;
	DWORD_SOS dwSampleSize, dwSampleByteLength;
	void *lpSamplePtr;
	void *lpCallback;
	WORD wSamplePanLocation, wSamplePanSpeed, wSampleFlags;
} _SOS_START_SAMPLE;
typedef struct {
	WORD wBufferSize, wAllocateBuffer, wSampleRate, wParam;
	void *lpBuffer, *lpDriverMemory, *lpTimerMemory, *lpFillHandler;
} _SOS_INIT_DRIVER;
typedef struct { WORD wPort, wIRQ, wDMA; } _SOS_HARDWARE;
typedef struct { void *lpDriverMemory, *sDIGIInitInfo; } _SOS_MIDI_INIT_DRIVER;
typedef struct { WORD wPort; } _SOS_MIDI_HARDWARE;
typedef struct { void *lpSongData, *lpSongCallback; } _SOS_MIDI_INIT_SONG;
typedef struct { WORD wTrackDevice[_SOS_MIDI_MAX_TRACKS]; } _SOS_MIDI_TRACK_DEVICE;
#pragma pack(pop)

/* digital (qpsound.c) */
WORD sosDIGIInitSystem(char *path, WORD debug);
WORD sosDIGIUnInitSystem(void);
WORD sosDIGIInitDriver(WORD board, _SOS_HARDWARE *hw, _SOS_INIT_DRIVER *init, WORD *handle);
WORD sosDIGIUnInitDriver(WORD driver, WORD a, WORD b);
WORD sosDIGIStartSample(WORD driver, _SOS_START_SAMPLE *s);
WORD sosDIGIStopSample(WORD driver, WORD handle);
WORD sosDIGISampleDone(WORD driver, WORD handle);
WORD sosDIGIGetSampleHandle(WORD driver, WORD sample_id);
WORD sosDIGISetSampleVolume(WORD driver, WORD handle, WORD volume);
WORD sosDIGISetPanLocation(WORD driver, WORD handle, WORD pan);
WORD sosDIGISamplesPlaying(WORD driver);
char *sosGetErrorString(WORD err);
/* timer: DIGI.C's own scheduling of the HMI driver; DirectSound mixes by itself */
WORD sosTIMERInitSystem(WORD rate, WORD debug);
WORD sosTIMERUnInitSystem(WORD a);
WORD sosTIMERRegisterEvent(WORD rate, void *fn, WORD *handle);
WORD sosTIMERRemoveEvent(WORD handle);
void sosTIMERHandler(void);
/* MIDI: not yet (every init fails) */
WORD sosMIDIInitSystem(char *path, WORD debug);
WORD sosMIDIUnInitSystem(void);
WORD sosMIDIInitDriver(WORD type, _SOS_MIDI_HARDWARE *hw, _SOS_MIDI_INIT_DRIVER *init, WORD *handle);
WORD sosMIDIUnInitDriver(WORD driver, WORD a);
WORD sosMIDIResetDriver(WORD driver);
WORD sosMIDIEnableChannelStealing(WORD on);
WORD sosMIDISetInsData(WORD driver, void *data, WORD a);
WORD sosMIDIInitSong(_SOS_MIDI_INIT_SONG *song, _SOS_MIDI_TRACK_DEVICE *map, WORD *handle);
WORD sosMIDIUnInitSong(WORD song);
WORD sosMIDIStartSong(WORD song);
WORD sosMIDIStopSong(WORD song);
WORD sosMIDIPauseSong(WORD song, WORD a);
WORD sosMIDIResumeSong(WORD song);
WORD sosMIDISetMasterVolume(int volume);
void qp_sound_config(void);
typedef char *PSTR;
extern void *_lpSOSMIDITrack[1][_SOS_MIDI_MAX_TRACKS];	/* HMI's per-song track pointers (qpsound.c) */
/* DIGI.C's own functions the restored code calls before their definitions */
void digi_reset_digi_sounds(void);
void reset_sounds_on_channel(int channel);
void digi_start_sound_object(int i);
void digi_unlock_sound_data(int soundnum);	/* qpsound.c: DirectSound as the board, no MIDI yet */
#endif
