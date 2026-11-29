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
/* qpinput.c: Parallax's mouse and joystick API (BIOS/MOUSE.C, BIOS/JOY.C) on DirectInput (DX5).
   The DOS versions were interrupt driven: movement accumulated between reads, and each button kept a
   press count and the time held since the game last asked. Here DirectInput is polled from the
   message pump and the frame hook (qp_input_poll) and the same quantities are kept.
   Joystick: the first DirectInput game controller, whatever it is (DirectInput does the device
   handling the DOS calibration screens did). Axes: X, Y = stick 1; Rz (twist / rudder) = stick 2 X;
   the slider (throttle) = stick 2 Y. Each reads 0..255 with centre 128 and fixed calibration values,
   so Descent's calibration step changes nothing. Buttons 0..15, then the POV hat as 16..19 (up,
   right, down, left). Mouse: exclusive while the game window is in front (no Windows cursor). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#define DIRECTINPUT_VERSION 0x0500
#include <dinput.h>
#include <string.h>
#include <stdio.h>

typedef long fix;
fix timer_get_fixed_seconds(void);	/* qpplat.c */
HWND qp_main_window(void);	/* qpnv.c */
void qp_log(const char *fmt, ...);
int FindArg(char *s);

static LPDIRECTINPUT di;
static LPDIRECTINPUTDEVICE mouse_dev, joy_dev;
static LPDIRECTINPUTDEVICE2 joy_dev2;	/* Poll (DX5) */
static int di_failed;

/* ---- button bookkeeping, as the DOS handlers kept it ---- */
typedef struct { int down, downs, ups; fix went_down, held; } btn;
static void btn_set(btn *b, int down, fix now)
{
	if (down && !b->down) { b->down = 1; b->downs++; b->went_down = now; }
	else if (!down && b->down) { b->down = 0; b->ups++; b->held += now - b->went_down; }
}
static fix btn_time(btn *b)	/* time held since the last ask */
{
	fix now = timer_get_fixed_seconds(), t = b->held;
	if (b->down) { t += now - b->went_down; b->went_down = now; }
	b->held = 0;
	return t;
}
static int btn_count(btn *b) { int n = b->downs; b->downs = 0; return n; }

static int di_open(void)
{
	HRESULT hr;
	if (di) return 1;
	if (di_failed) return 0;
	hr = DirectInputCreate(GetModuleHandle(NULL), DIRECTINPUT_VERSION, &di, NULL);
	if (hr != DI_OK) { qp_log("qpinput: DirectInputCreate failed (%08lx): unsupported, keyboard only\n", hr); di_failed = 1; di = NULL; return 0; }
	return 1;
}

/* ================= mouse ================= */
#define MBTNS 4
static btn mb[MBTNS];
static long m_dx, m_dy, m_x, m_y, m_x0, m_y0, m_x1 = 319, m_y1 = 199;
static int mouse_up;

int mouse_init(int enable_cyberman)
{
	HRESULT hr;
	(void)enable_cyberman;
	if (mouse_up) return MBTNS;
	if (FindArg("-nomouse") || !di_open()) return 0;
	if ((hr = IDirectInput_CreateDevice(di, &GUID_SysMouse, &mouse_dev, NULL)) != DI_OK) { qp_log("qpinput: no mouse (%08lx)\n", hr); mouse_dev = NULL; return 0; }
	IDirectInputDevice_SetDataFormat(mouse_dev, &c_dfDIMouse);
	if (IDirectInputDevice_SetCooperativeLevel(mouse_dev, qp_main_window(), DISCL_EXCLUSIVE | DISCL_FOREGROUND) != DI_OK)
		IDirectInputDevice_SetCooperativeLevel(mouse_dev, qp_main_window(), DISCL_NONEXCLUSIVE | DISCL_FOREGROUND);
	IDirectInputDevice_Acquire(mouse_dev);
	mouse_up = 1;
	qp_log("qpinput: mouse up (DirectInput)\n");
	return MBTNS;
}
void mouse_close(void)
{
	if (mouse_dev) { IDirectInputDevice_Unacquire(mouse_dev); IDirectInputDevice_Release(mouse_dev); mouse_dev = NULL; }
	mouse_up = 0;
}
static void mouse_poll(fix now)
{
	DIMOUSESTATE st;
	HRESULT hr;
	int i;
	if (!mouse_dev) return;
	hr = IDirectInputDevice_GetDeviceState(mouse_dev, sizeof(st), &st);
	if (hr == DIERR_INPUTLOST || hr == DIERR_NOTACQUIRED) {
		IDirectInputDevice_Acquire(mouse_dev);
		hr = IDirectInputDevice_GetDeviceState(mouse_dev, sizeof(st), &st);
	}
	if (hr != DI_OK) return;
	m_dx += st.lX; m_dy += st.lY;
	m_x += st.lX; m_y += st.lY;
	if (m_x < m_x0) m_x = m_x0;
	if (m_x > m_x1) m_x = m_x1;
	if (m_y < m_y0) m_y = m_y0;
	if (m_y > m_y1) m_y = m_y1;
	for (i = 0; i < MBTNS; i++) btn_set(&mb[i], (st.rgbButtons[i] & 0x80) != 0, now);
}
void mouse_flush(void) { int i; m_dx = m_dy = 0; for (i = 0; i < MBTNS; i++) { mb[i].downs = mb[i].ups = 0; mb[i].held = 0; mb[i].went_down = timer_get_fixed_seconds(); } }
int mouse_get_btns(void) { int i, b = 0; for (i = 0; i < MBTNS; i++) if (mb[i].down) b |= 1 << i; return b; }
void mouse_get_pos(int *x, int *y) { *x = (int)m_x; *y = (int)m_y; }
void mouse_get_delta(int *dx, int *dy) { *dx = (int)m_dx; *dy = (int)m_dy; m_dx = m_dy = 0; }
void mouse_get_cyberman_pos(int *x, int *y) { *x = *y = 0; }
void mouse_set_pos(int x, int y) { m_x = x; m_y = y; }
int mouse_set_limits(int x1, int y1, int x2, int y2) { m_x0 = x1; m_y0 = y1; m_x1 = x2; m_y1 = y2; return 0; }
fix mouse_button_down_time(int b) { return (b >= 0 && b < MBTNS) ? btn_time(&mb[b]) : 0; }
int mouse_button_down_count(int b) { return (b >= 0 && b < MBTNS) ? btn_count(&mb[b]) : 0; }
int mouse_button_state(int b) { return (b >= 0 && b < MBTNS) ? mb[b].down : 0; }

/* ================= joystick ================= */
#define JBTNS 20
char joy_present, joy_installed;
static btn jb[JBTNS];
static int j_axis[4], j_has[4];
static GUID joy_guid;
static int joy_found;

static BOOL CALLBACK joy_enum(LPCDIDEVICEINSTANCE d, LPVOID ctx)
{
	(void)ctx;
	joy_guid = d->guidInstance; joy_found = 1;
	qp_log("qpinput: joystick \"%s\"\n", d->tszProductName);
	return DIENUM_STOP;
}
static int axis_range(DWORD ofs)
{
	DIPROPRANGE r;
	DIPROPDWORD dz;
	memset(&r, 0, sizeof(r));
	r.diph.dwSize = sizeof(r); r.diph.dwHeaderSize = sizeof(r.diph); r.diph.dwObj = ofs; r.diph.dwHow = DIPH_BYOFFSET;
	r.lMin = 0; r.lMax = 255;
	if (IDirectInputDevice_SetProperty(joy_dev, DIPROP_RANGE, &r.diph) != DI_OK) return 0;
	memset(&dz, 0, sizeof(dz));
	dz.diph.dwSize = sizeof(dz); dz.diph.dwHeaderSize = sizeof(dz.diph); dz.diph.dwObj = ofs; dz.diph.dwHow = DIPH_BYOFFSET;
	dz.dwData = 0;	/* Descent applies its own null zone (KCONFIG.C joy_null_value) */
	IDirectInputDevice_SetProperty(joy_dev, DIPROP_DEADZONE, &dz.diph);
	return 1;
}
int joy_init(void)
{
	HRESULT hr;
	if (joy_present) return 1;
	if (FindArg("-nojoystick") || !di_open()) return 0;
	IDirectInput_EnumDevices(di, DIDEVTYPE_JOYSTICK, joy_enum, NULL, DIEDFL_ATTACHEDONLY);
	if (!joy_found) { qp_log("qpinput: no joystick attached\n"); return 0; }
	if ((hr = IDirectInput_CreateDevice(di, &joy_guid, &joy_dev, NULL)) != DI_OK) { qp_log("qpinput: joystick CreateDevice failed (%08lx)\n", hr); joy_dev = NULL; return 0; }
	IDirectInputDevice_SetDataFormat(joy_dev, &c_dfDIJoystick);
	IDirectInputDevice_SetCooperativeLevel(joy_dev, qp_main_window(), DISCL_NONEXCLUSIVE | DISCL_BACKGROUND);
	if (IDirectInputDevice_QueryInterface(joy_dev, &IID_IDirectInputDevice2, (void **)&joy_dev2) != DI_OK) joy_dev2 = NULL;
	j_has[0] = axis_range(DIJOFS_X);
	j_has[1] = axis_range(DIJOFS_Y);
	j_has[2] = axis_range(DIJOFS_RZ);
	j_has[3] = axis_range(DIJOFS_SLIDER(0));
	IDirectInputDevice_Acquire(joy_dev);
	joy_present = joy_installed = 1;
	j_axis[0] = j_axis[1] = j_axis[2] = 128; j_axis[3] = 255;
	qp_log("qpinput: joystick up: axes x %d y %d rz %d slider %d\n", j_has[0], j_has[1], j_has[2], j_has[3]);
	return 1;
}
void joy_close(void)
{
	if (joy_dev2) { IDirectInputDevice2_Release(joy_dev2); joy_dev2 = NULL; }
	if (joy_dev) { IDirectInputDevice_Unacquire(joy_dev); IDirectInputDevice_Release(joy_dev); joy_dev = NULL; }
	joy_present = 0;
}
static void joy_poll(fix now)
{
	DIJOYSTATE st;
	HRESULT hr;
	int i;
	if (!joy_dev) return;
	if (joy_dev2) IDirectInputDevice2_Poll(joy_dev2);
	hr = IDirectInputDevice_GetDeviceState(joy_dev, sizeof(st), &st);
	if (hr == DIERR_INPUTLOST || hr == DIERR_NOTACQUIRED) {
		IDirectInputDevice_Acquire(joy_dev);
		if (joy_dev2) IDirectInputDevice2_Poll(joy_dev2);
		hr = IDirectInputDevice_GetDeviceState(joy_dev, sizeof(st), &st);
	}
	if (hr != DI_OK) return;
	j_axis[0] = st.lX; j_axis[1] = st.lY; j_axis[2] = st.lRz; j_axis[3] = st.rglSlider[0];
	for (i = 0; i < 16; i++) btn_set(&jb[i], (st.rgbButtons[i] & 0x80) != 0, now);
	{	/* the hat: centred is 0xffff in the low word; else hundredths of a degree clockwise from up */
		DWORD p = st.rgdwPOV[0];
		int c = (LOWORD(p) == 0xffff), up = 0, rt = 0, dn = 0, lf = 0;
		if (!c) {
			up = (p >= 31500 || p <= 4500); rt = (p >= 4500 && p <= 13500);
			dn = (p >= 13500 && p <= 22500); lf = (p >= 22500 && p <= 31500);
		}
		btn_set(&jb[16], up, now); btn_set(&jb[17], rt, now); btn_set(&jb[18], dn, now); btn_set(&jb[19], lf, now);
	}
}
void joy_flush(void) { int i; for (i = 0; i < JBTNS; i++) { jb[i].downs = jb[i].ups = 0; jb[i].held = 0; jb[i].went_down = timer_get_fixed_seconds(); } }
unsigned char joy_get_present_mask(void) { int i; unsigned char m = 0; if (!joy_present) return 0; for (i = 0; i < 4; i++) if (j_has[i]) m |= 1 << i; return m; }
unsigned char joystick_read_raw_axis(unsigned char mask, int *axis)
{
	int i;
	unsigned char got = 0;
	for (i = 0; i < 4; i++) {
		axis[i] = j_axis[i];
		if ((mask & (1 << i)) && j_has[i] && joy_present) got |= 1 << i;
	}
	return got;
}
int joy_get_btns(void) { int i, b = 0; for (i = 0; i < 4; i++) if (jb[i].down) b |= 1 << i; return b; }
void joy_get_pos(int *x, int *y) { *x = j_axis[0]; *y = j_axis[1]; }
/* JOY.C's scaling against the (here fixed) calibration: -128..127 */
int joy_get_scaled_reading(int raw, int axn)
{
	int x;
	(void)axn;
	raw -= 128;
	x = raw < 0 ? (raw << 7) / 128 : (raw << 7) / 127;
	if (x < -128) x = -128;
	if (x > 127) x = 127;
	return x;
}
void joy_get_cal_vals(int *mn, int *ce, int *mx) { int i; for (i = 0; i < 4; i++) { mn[i] = 0; ce[i] = 128; mx[i] = 255; } }
void joy_set_cal_vals(int *mn, int *ce, int *mx) { (void)mn; (void)ce; (void)mx; }	/* DirectInput calibrates */
void joy_set_cen(void) { }
void joy_set_slow_reading(int flag) { (void)flag; }
void joy_set_timer_rate(int max_value) { (void)max_value; }
void joy_set_btn_values(int b, int state, fix td, int dc, int uc)
{
	if (b < 0 || b >= JBTNS) return;
	jb[b].down = state; jb[b].held = td; jb[b].downs = dc; jb[b].ups = uc; jb[b].went_down = timer_get_fixed_seconds();
}
int joy_get_button_state(int b) { return (b >= 0 && b < JBTNS) ? jb[b].down : 0; }
int joy_get_button_down_cnt(int b) { return (b >= 0 && b < JBTNS) ? btn_count(&jb[b]) : 0; }
fix joy_get_button_down_time(int b) { return (b >= 0 && b < JBTNS) ? btn_time(&jb[b]) : 0; }

/* from qpnv.c's message pump and frame hook */
double qp_input_polled_at;	/* CPU cycles at the last poll (qpnv.c's latency: the sample the controls use) */
double nvd_rdtsc(void);
void qp_input_poll(void)
{
	fix now;
	qp_input_polled_at = nvd_rdtsc();	/* the keyboard's messages are taken in the same pump */
	if (!mouse_dev && !joy_dev) return;
	now = timer_get_fixed_seconds();
	mouse_poll(now);
	joy_poll(now);
}
