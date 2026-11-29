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
/* d1inline.c: Parallax's #pragma aux inline maths (LIB/FIX.H, LIB/VECMAT.H) as VC6 functions,
   instruction for instruction. Watcom inlined these with the arguments already in registers; here
   they are naked cdecl functions loading the same registers from the stack. Not Parallax's file, so
   the qpcompat macros are irrelevant here. */

/* fixmul: parm [eax] [edx] = imul edx / shrd eax,edx,16  (64-bit product, arithmetic >> 16) */
__declspec(naked) int fixmul(int a, int b)
{
	__asm {
		mov eax, [esp + 4]
		mov edx, [esp + 8]
		imul edx
		shrd eax, edx, 16
		ret
	}
}

/* fixdiv: parm [eax] [ebx] = mov edx,eax / sar edx,16 / shl eax,16 / idiv ebx
   (a << 16 as a 64-bit dividend; truncates toward zero; faults on b == 0 or overflow, which in the
   shipped game was a crash: div0_init(DM_ERROR), no saturation entries) */
__declspec(naked) int fixdiv(int a, int b)
{
	__asm {
		push ebx
		mov eax, [esp + 8]
		mov ebx, [esp + 12]
		mov edx, eax
		sar edx, 16
		shl eax, 16
		idiv ebx
		pop ebx
		ret
	}
}

/* fixmuldiv: parm [eax] [edx] [ebx] = imul edx / idiv ebx */
__declspec(naked) int fixmuldiv(int a, int b, int c)
{
	__asm {
		push ebx
		mov eax, [esp + 8]
		mov edx, [esp + 12]
		mov ebx, [esp + 16]
		imul edx
		idiv ebx
		pop ebx
		ret
	}
}

/* vm_vec_make: parm [eax] [edx] [ebx] [ecx] value [eax] = mov 0[eax],edx / mov 4[eax],ebx / mov 8[eax],ecx */
typedef struct { int x, y, z; } wc_vector;
wc_vector *vm_vec_make(wc_vector *v, int x, int y, int z)
{
	v->x = x; v->y = y; v->z = z;
	return v;
}

/* vm_angvec_make: parm [eax] [dx] [bx] [cx] value [eax] = mov 0[eax],dx / mov 2[eax],bx / mov 4[eax],cx */
typedef struct { short p, b, h; } wc_angvec;
wc_angvec *vm_angvec_make(wc_angvec *v, short p, short b, short h)
{
	v->p = p; v->b = b; v->h = h;
	return v;
}
