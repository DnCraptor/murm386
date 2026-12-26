// incomplete x87 emulation, use at your own risk!
// no exception, no tag word, no float80
#include "fpu.h"
#include "fpu_state.h"
#include "i386.h"
#include <stddef.h>
#include <string.h>
#include <stdlib.h>
#include <assert.h>

typedef struct {
	uint32_t mant0;
	uint32_t mant1;
	uint16_t high;
} F80;

union union64 {
	double f;
	uint64_t i;
};

union union32 {
	float f;
	uint32_t i;
};

#ifndef USE_FLOAT80
#include <math.h>
#define BIAS80 16383
#define BIAS64 1023
static F80 tof80(double val)
{
	union union64 u = { .f = val };
	uint64_t v = u.i;
	int sign = v >> 63;
	int exp = (v >> 52) & ((1 << 11) - 1);
	uint64_t mant80 = (v & (((uint64_t) 1 << 52) - 1)) << 11;
	if (exp == 0) {
		// zero or subnormal
		if (mant80 != 0) {
			// subnormal
			int shift = __builtin_clzll(mant80);
			mant80 <<= shift;
			exp += BIAS80 - BIAS64 + 1 - shift;
		}
	} else if (exp == (1 << 11) - 1) {
		// inf or nan
		mant80 |= (uint64_t) 1 << 63;
		exp = 0x7fff;
	} else {
		// normal
		mant80 |= (uint64_t) 1 << 63;
		exp += BIAS80 - BIAS64;
	}

	F80 res;
	res.high = (sign << 15) | (uint16_t) exp;
	res.mant1 = mant80 >> 32;
	res.mant0 = mant80;
	return res;
}

static double fromf80(F80 f80)
{
	int sign = f80.high >> 15;
	int exp = f80.high & 0x7fff;
	uint64_t mant80 = f80.mant1;
	mant80 = (mant80 << 32) | f80.mant0;

	uint64_t mant64;
	if (exp == 0) {
		// f80 subnormal/zero => f64 zero
		mant64 = 0;
	} else if (exp == 0x7fff) {
		// inf or nan
		exp = (1 << 11) - 1;
		mant64 = (mant80 << 1) >> 12;
		if (mant64 == 0 && mant80 << 1)
			mant64 = 1;
	} else {
		// normal: to the nearest, 0.1 has to be the 0.1 of a double
		// (printf() multiplies 10 by it and wants 1)
		exp += BIAS64 - BIAS80;
		if (exp < -52) {
			// => f64 zero
			exp = 0;
			mant64 = 0;
		} else if (exp >= (1 << 11) - 1) {
			// => f64 inf
			exp = (1 << 11) - 1;
			mant64 = 0;
		} else {
			// exp <= 0: f64 subnormal
			const int shift = exp > 0 ? 11 : 12 - exp;
			mant80 |= (uint64_t) 1 << 63;
			const uint64_t rest = shift < 64 ? mant80 << (64 - shift) : mant80;
			mant64 = shift < 64 ? mant80 >> shift : 0;
			mant64 += rest > (uint64_t) 1 << 63 || (rest == (uint64_t) 1 << 63 && (mant64 & 1));
			// bit 52 is there, or a carry goes to the exponent
			exp = exp > 0 ? exp - 1 : 0;
		}
	}

	uint64_t res = (((uint64_t) sign << 63) | ((uint64_t) exp << 52)) + mant64;
	union union64 u = { .i = res };
	return u.f;
}
#else
// if USE_FLOAT80 is defined, we have native f80 support (e.g. x87)
#include <tgmath.h>

union union80 {
	__float80 f;
	F80 f80;
};

static F80 tof80(long double val)
{
	union union80 u = { .f = val };
	return u.f80;
}

static long double fromf80(F80 f80)
{
	union union80 u = { .f80 = f80 };
	return u.f;
}

#define double long double
#define sincos sincosl
#endif

/* A register is in f[] when a float has its value, and then only there: with a
 * precision of 24 bits (CW), as games have it, that is nearly always so, and
 * the host's FPU does the arithmetic. Else (wide) it is in st[] or rawst[].
 * fast32_m33.S does the same with this structure (fpu_state.h). */
struct FPU {
	uint32_t mode;		// FPSCR: the rounding of CW
	u8 wide;		// these are not in f[], by register number
	u8 precise;		// CW wants more than 24 bits
	u8 top;
	u8 rounding;		// as CW has it (a trace compares these four at once)
	u16 cw, sw; // TODO: tag word
	float f[8];

	double st[8];
	F80 rawst[8];
	u8 rawtagr;
	u8 rawtagw;
};
_Static_assert(offsetof(struct FPU, mode) == FPU_MODE && offsetof(struct FPU, wide) == FPU_WIDE &&
	       offsetof(struct FPU, precise) == FPU_WIDE + 1 && offsetof(struct FPU, cw) == FPU_CW &&
	       offsetof(struct FPU, sw) == FPU_SW && offsetof(struct FPU, top) == FPU_TOP &&
	       offsetof(struct FPU, f) == FPU_F && offsetof(struct FPU, st) == FPU_ST &&
	       offsetof(struct FPU, rawst) == FPU_RAW && sizeof(F80) == 12 && offsetof(struct FPU, rawtagr) == FPU_TAGR &&
	       offsetof(struct FPU, rawtagw) == FPU_TAGW, "fpu_state.h");

static void setcw(FPU *fpu, u16 cw)
{
	fpu->cw = cw;
	fpu->precise = cw >> 8 & 3;
	fpu->rounding = cw >> 10 & 3;
	fpu->mode = (cw >> 10 & 1u) << 23 | (cw >> 11 & 1u) << 22 |	/* down is 2 there, up is 1 */
		    (fpu->precise ? 0 : FPU_INEXACT);
}

static u16 getsw(FPU *fpu)
{
	return (fpu->sw & 0xc7ff) | (fpu->top << 11);
}

static void setsw(FPU *fpu, u16 sw)
{
	fpu->sw = sw;
	fpu->top = (sw >> 11) & 7;
}

FPU *fpu_new()
{
	FPU *fpu = malloc(sizeof(FPU));
	memset(fpu, 0, sizeof(FPU));
	setcw(fpu, 0x37f);	/* the BIOS runs FNINIT */
	return fpu;
}

void fpu_delete(FPU *fpu)
{
	free(fpu);
}

/* Is a float exactly that? */
static bool as_float(double val, float *res)
{
	const union union64 u = { .f = val };
	const uint32_t lo = (uint32_t)u.i, hi = (uint32_t)(u.i >> 32), e = hi >> 20 & 0x7ff;
	union union32 r;
	if (lo & 0x1fffffff)
		return false;
	if (e - 897u < 254u)
		r.i = (hi & 0x80000000u) | (e - 896u) << 23 | (hi << 3 & 0x7fffffu) | lo >> 29;
	else if (!(lo | hi << 1))
		r.i = hi;
	else if (e == 0x7ff)
		r.i = (hi & 0x80000000u) | 0x7f800000u | (hi << 3 & 0x7fffffu) | lo >> 29;
	else if (e > 896u || e < 873u)
		return false;
	else {					/* a denormal */
		r.f = (float)val;
		if (r.f != val)
			return false;
	}
	*res = r.f;
	return true;
}

static double fpget(FPU *fpu, int i)
{
	unsigned int idx = (fpu->top + i) & 7;
	unsigned int mask = 1 << idx;
	if (!(fpu->wide & mask))
		return fpu->f[idx];
	if (!(fpu->rawtagr & mask) && !(fpu->rawtagw & mask)) {
		fpu->st[idx] = fromf80(fpu->rawst[idx]);
		fpu->rawtagr |= mask;
	}
	return fpu->st[idx];
}

static void fpset(FPU *fpu, int i, double val)
{
	unsigned int idx = (fpu->top + i) & 7;
	unsigned int mask = 1 << idx;
	if (as_float(val, &fpu->f[idx])) {
		fpu->wide &= ~mask;
		return;
	}
	fpu->wide |= mask;
	fpu->st[idx] = val;
	fpu->rawtagw |= mask;
}

static F80 getraw(FPU *fpu, unsigned int idx)
{
	unsigned int mask = 1u << idx;
	if (!(fpu->wide & mask))
		return tof80(fpu->f[idx]);
	return fpu->rawtagw & mask ? tof80(fpu->st[idx]) : fpu->rawst[idx];
}

/* All 80 bits stay until an arithmetic operation changes the register. */
static void setraw(FPU *fpu, unsigned int idx, F80 raw)
{
	unsigned int mask = 1u << idx;
	if (!raw.mant0 && !(raw.mant1 & 0xff) && raw.mant1 >> 31 && (raw.high & 0x7fffu) - (BIAS80 - 126u) < 254u) {
		const union union32 u = { .i = (uint32_t)(raw.high >> 15) << 31 |
			((raw.high & 0x7fffu) - (BIAS80 - 127u)) << 23 | (raw.mant1 >> 8 & 0x7fffffu) };
		fpu->f[idx] = u.f;
		fpu->wide &= ~mask;
		return;
	}
	if (!(raw.mant0 | raw.mant1 | (raw.high & 0x7fffu))) {
		const union union32 u = { .i = (uint32_t)raw.high << 16 };
		fpu->f[idx] = u.f;
		fpu->wide &= ~mask;
		return;
	}
	fpu->rawst[idx] = raw;
	fpu->rawtagr &= ~mask;
	fpu->rawtagw &= ~mask;
	fpu->wide |= mask;
}

/* ST(to) = ST(from), and FXCH: with all bits */
static void fpcopy(FPU *fpu, unsigned int to, unsigned int from)
{
	from = (fpu->top + from) & 7;
	to = (fpu->top + to) & 7;
	const uint32_t bits = (fpu->wide >> from & 1u) | (fpu->rawtagr >> from & 1u) << 1 | (fpu->rawtagw >> from & 1u) << 2;
	fpu->f[to] = fpu->f[from];
	fpu->wide = (fpu->wide & ~(1u << to)) | (bits & 1u) << to;
	if (!(bits & 1u))
		return;
	fpu->st[to] = fpu->st[from];
	fpu->rawst[to] = fpu->rawst[from];
	fpu->rawtagr = (fpu->rawtagr & ~(1u << to)) | (bits >> 1 & 1u) << to;
	fpu->rawtagw = (fpu->rawtagw & ~(1u << to)) | (bits >> 2) << to;
}

static void fpxchg(FPU *fpu, unsigned int i)
{
	const unsigned int a = fpu->top & 7, b = (fpu->top + i) & 7;
	const float f = fpu->f[a];
	const double st = fpu->st[a];
	const F80 raw = fpu->rawst[a];
	const uint32_t bits = (fpu->wide >> a & 1u) | (fpu->rawtagr >> a & 1u) << 1 | (fpu->rawtagw >> a & 1u) << 2;
	fpcopy(fpu, 0, i);
	fpu->f[b] = f;
	fpu->wide = (fpu->wide & ~(1u << b)) | (bits & 1u) << b;
	if (!(bits & 1u))
		return;
	fpu->st[b] = st;
	fpu->rawst[b] = raw;
	fpu->rawtagr = (fpu->rawtagr & ~(1u << b)) | (bits >> 1 & 1u) << b;
	fpu->rawtagw = (fpu->rawtagw & ~(1u << b)) | (bits >> 2) << b;
}

static void fppush(FPU *fpu, double val)
{
	fpu->top = (fpu->top - 1) & 7;
	// set tw
	fpset(fpu, 0, val);
}

static void fppop(FPU *fpu)
{
	fpu->wide &= ~(1u << fpu->top);		/* it is empty now */
	fpu->top = (fpu->top + 1) & 7;
	// set tw
}

/* To 24 bits, with the rounding of CW; the exponent stays as wide as it is. */
static double round24(double val, int rc)
{
	union union64 u = { .f = val };
	const uint32_t rest = (uint32_t)u.i & 0x1fffffff;
	if (!rest || (u.i >> 52 & 0x7ff) == 0x7ff)
		return val;
	if (!rc)
		u.i += 0x0fffffffu + ((uint32_t)u.i >> 29 & 1u);
	else if (rc == ((u.i >> 63) ? 1 : 2))
		u.i += 0x1fffffffu;
	u.i &= ~(uint64_t)0x1fffffff;
	return u.f;
}
static int rounding(const FPU *fpu) { return fpu->cw >> 10 & 3; }

/* The host's a op b with the rounding of CW. False: another way must do it
 * (overflow, underflow, division by 0, an invalid operation; with more than
 * 24 bits: a result that is not exact). */
#if defined(__ARM_FP)
static bool host_arith(const FPU *fpu, int group, float a, float b, float *res)
{
	uint32_t flags;
	float c;
#define HOST(op, x, y) \
	__asm__ volatile("vmsr fpscr, %4\n\t" op ".f32 %0, %2, %3\n\tvmrs %1, fpscr\n\tvmsr fpscr, %5" \
			 : "=&t"(c), "=&r"(flags) : "t"(x), "t"(y), "r"(fpu->mode), "r"(0) : "cc")
	switch (group) {
	case 0: HOST("vadd", a, b); break;
	case 1: HOST("vmul", a, b); break;
	case 4: HOST("vsub", a, b); break;
	case 5: HOST("vsub", b, a); break;
	case 6: HOST("vdiv", a, b); break;
	default: HOST("vdiv", b, a); break;
	}
#undef HOST
	*res = c;
	return !((flags ^ fpu->mode) & (15 | FPU_INEXACT));
}
static bool host_sqrt(const FPU *fpu, float a, float *res)
{
	uint32_t flags;
	__asm__ volatile("vmsr fpscr, %3\n\tvsqrt.f32 %0, %2\n\tvmrs %1, fpscr\n\tvmsr fpscr, %4"
			 : "=&t"(*res), "=&r"(flags) : "t"(a), "r"(fpu->mode), "r"(0) : "cc");
	return !(flags & 15);
}
#else
#include <fenv.h>
static bool host_arith(const FPU *fpu, int group, float a, float b, float *res)
{
	static const int modes[4] = { FE_TONEAREST, FE_DOWNWARD, FE_UPWARD, FE_TOWARDZERO };
	volatile float x = a, y = b, c;
	feclearexcept(FE_ALL_EXCEPT);
	fesetround(modes[rounding(fpu)]);
	switch (group) {
	case 0: c = x + y; break;
	case 1: c = x * y; break;
	case 4: c = x - y; break;
	case 5: c = y - x; break;
	case 6: c = x / y; break;
	default: c = y / x; break;
	}
	fesetround(FE_TONEAREST);
	*res = c;
	return !fetestexcept(FE_INVALID | FE_DIVBYZERO | FE_OVERFLOW | FE_UNDERFLOW | (fpu->precise ? FE_INEXACT : 0));
}
static bool host_sqrt(const FPU *fpu, float a, float *res)
{
	static const int modes[4] = { FE_TONEAREST, FE_DOWNWARD, FE_UPWARD, FE_TOWARDZERO };
	volatile float x = a, c;
	feclearexcept(FE_ALL_EXCEPT);
	fesetround(modes[rounding(fpu)]);
	c = sqrtf(x);
	fesetround(FE_TONEAREST);
	*res = c;
	return !fetestexcept(FE_INVALID | FE_DIVBYZERO | FE_OVERFLOW | FE_UNDERFLOW);
}
#endif

bool cpu_load8(void *cpu, int seg, uword addr, u8 *res);
bool cpu_store8(void *cpu, int seg, uword addr, u8 val);
bool cpu_load16(void *cpu, int seg, uword addr, u16 *res);
bool cpu_store16(void *cpu, int seg, uword addr, u16 val);
bool cpu_load32(void *cpu, int seg, uword addr, u32 *res);
bool cpu_store32(void *cpu, int seg, uword addr, u32 val);

static bool fploadf32(void *cpu, int seg, uword addr, double *res)
{
	union union32 u;
	if(!cpu_load32(cpu, seg, addr, &u.i))
		return false;
	*res = u.f;
	return true;
}

static bool fploadf64(void *cpu, int seg, uword addr, double *res)
{
	u32 v1, v2;
	if(!cpu_load32(cpu, seg, addr, &v1))
		return false;
	if(!cpu_load32(cpu, seg, addr + 4, &v2))
		return false;
	uint64_t v = v2;
	v = (v << 32) | v1;
	union union64 u = { .i = v };
	*res = u.f;
	return true;
}

static bool fploadf80(void *cpu, int seg, uword addr, F80 *res)
{
	if(!cpu_load32(cpu, seg, addr, &res->mant0))
		return false;
	if(!cpu_load32(cpu, seg, addr + 4, &res->mant1))
		return false;
	if(!cpu_load16(cpu, seg, addr + 8, &res->high))
		return false;
	return true;
}

static bool fploadi16(void *cpu, int seg, uword addr, double *res)
{
	u16 v;
	if(!cpu_load16(cpu, seg, addr, &v))
		return false;
	*res = (s16) v;
	return true;
}

static bool fploadi32(void *cpu, int seg, uword addr, double *res)
{
	u32 v;
	if(!cpu_load32(cpu, seg, addr, &v))
		return false;
	*res = (s32) v;
	return true;
}

static bool fploadi64(void *cpu, int seg, uword addr, double *res)
{
	u32 v1, v2;
	if(!cpu_load32(cpu, seg, addr, &v1))
		return false;
	if(!cpu_load32(cpu, seg, addr + 4, &v2))
		return false;
	int64_t v = v2;
	v = (v << 32) | v1;
	*res = v;
	return true;
}

static int bcd100(u8 b)
{
	return b - (6 * (b >> 4));
}

static bool fploadbcd(void *cpu, int seg, uword addr, double *res)
{
	u32 lo, mi;
	u16 hi;
	if(!cpu_load32(cpu, seg, addr, &lo))
		return false;
	if(!cpu_load32(cpu, seg, addr + 4, &mi))
		return false;
	if(!cpu_load16(cpu, seg, addr + 8, &hi))
		return false;

	uint64_t val = 0;
	int sign = hi & 0x8000;
	hi &= 0x7FFF;
	for (int i = 0; i < 4; i++) {
		val = val * 100 + bcd100(lo);
		lo >>= 8;
	}
	for (int i = 0; i < 4; i++) {
		val = val * 100 + bcd100(mi);
		mi >>= 8;
	}
	for (int i = 0; i < 2; i++) {
		val = val * 100 + bcd100(hi);
		hi >>= 8;
	}
	*res = copysign(val, sign ? -1.0 : 1.0);
	return true;
}

static bool fpstoref32(FPU *fpu, void *cpu, int seg, uword addr)
{
	union union32 u;
	if (fpu->wide >> fpu->top & 1)
		u.f = round24(fpget(fpu, 0), rounding(fpu));
	else
		u.f = fpu->f[fpu->top];
	return cpu_store32(cpu, seg, addr, u.i);
}

static bool fpstoref64(void *cpu, int seg, uword addr, double val)
{
	union union64 u = { .f = val };
	uint64_t v = u.i;
	if (!cpu_store32(cpu, seg, addr, v))
		return false;
	if (!cpu_store32(cpu, seg, addr + 4, v >> 32))
		return false;
	return true;
}

static bool fpstoref80(void *cpu, int seg, uword addr, F80 f80)
{
	if (!cpu_store32(cpu, seg, addr, f80.mant0))
		return false;
	if (!cpu_store32(cpu, seg, addr + 4, f80.mant1))
		return false;
	if (!cpu_store16(cpu, seg, addr + 8, f80.high))
		return false;
	return true;
}

static double fpround(double x, int rc)
{
	switch (rc) {
	case 0:
		return nearbyint(x);
	case 1:
		return floor(x);
	case 2:
		return ceil(x);
	case 3:
		return trunc(x);
	}
	return x;
}

static bool fpstorei16(void *cpu, int seg, uword addr, double val)
{
	s16 v = val < 32768.0 && val >= -32768.0 ? (s16) val : 0x8000;
	if (!cpu_store16(cpu, seg, addr, v))
		return false;
	return true;
}

static bool fpstorei32(void *cpu, int seg, uword addr, double val)
{
	s32 v = val < 2147483648.0 && val >= -2147483648.0 ? (s32) val : INT32_MIN;
	if (!cpu_store32(cpu, seg, addr, v))
		return false;
	return true;
}

static bool fpstorei64(void *cpu, int seg, uword addr, double val)
{
	int64_t v = val < 9223372036854775808.0 && val >= -9223372036854775808.0 ?
		(int64_t) val : INT64_MIN;
	if (!cpu_store32(cpu, seg, addr, v))
		return false;
	if (!cpu_store32(cpu, seg, addr + 4, v >> 32))
		return false;
	return true;
}

static bool fpstorebcd(void *cpu, int seg, uword addr, double val)
{
	int64_t v = val < 9223372036854775808.0 && val >= -9223372036854775808.0 ?
		(int64_t) val : INT64_MIN;
	int sign = 0;
	if (v < 0) {
		sign = 1;
		v = -v;
	}

	for (int i = 0; i < 9; i++) {
		int res = (v % 10) | ((v / 10) % 10) << 4;
		v /= 100;
		if (!cpu_store8(cpu, seg, addr + i, res))
			return false;
	}

	int res = (v % 10) | ((v / 10) % 10) << 4;
	if (sign)
		res |= 0x80;
	if (!cpu_store8(cpu, seg, addr + 9, res))
		return false;
	return true;
}

enum {
	C0 = 0x100,
	C1 = 0x200,
	C2 = 0x400,
	C3 = 0x4000,
};

static void fparith(FPU *fpu, int group, unsigned int d, double a, double b)
{
	double c;
	float x, y, z;
	if ((group < 2 || group > 3) && as_float(a, &x) && as_float(b, &y) &&
	    host_arith(fpu, group, x, y, &z)) {
		const unsigned int idx = (fpu->top + d) & 7;
		fpu->f[idx] = z;
		fpu->wide &= ~(1u << idx);
		return;
	}
	switch (group) {
	case 0: // FADD
		c = a + b;
		break;
	case 1: // FMUL
		c = a * b;
		break;
	case 2: // FCOM
	case 3: // FCOMP
		if (isunordered(a, b)) {
			fpu->sw |= C0 | C2 | C3;
		} else if (a == b) {
			fpu->sw |= C3;
			fpu->sw &= ~(C0 | C2);
		} else if (a < b) {
			fpu->sw |= C0;
			fpu->sw &= ~(C2 | C3);
		} else {
			fpu->sw &= ~(C0 | C2 | C3);
		}
		break;
	case 4: // FSUB
		c = a - b;
		break;
	case 5: // FSUBR
		c = b - a;
		break;
	case 6: // FDIV
		c = a / b;
		break;
	case 7: // FDIVR
		c = b / a;
		break;
	default:
		assert(false);
	}
	if (group == 3) {
		fppop(fpu);
	} else if (group != 2) {
		fpset(fpu, d, fpu->precise ? c : round24(c, rounding(fpu)));
	}
}

/* fast32_m33.S: group for a and b to register d, where the host's float is not enough */
void fpu_arith_odd(FPU *fpu, int group, unsigned int d, uint32_t a, uint32_t b)
{
	const union union32 x = { .i = a }, y = { .i = b };
	fparith(fpu, group, d - fpu->top, x.f, y.f);
}

bool fpu_exec2(FPU *fpu, void *cpu, bool opsz16, int op, int group, int seg, uint32_t addr)
{
	double a;
	switch (op) {
	case 0: {
		a = fpget(fpu, 0);
		double b;
		if (!fploadf32(cpu, seg, addr, &b)) {
			return false;
		}
		fparith(fpu, group, 0, a, b);
		break;
	}
	case 1: {
		switch (group) {
		case 0: { // FLD float32
			union union32 u;
			if (!cpu_load32(cpu, seg, addr, &u.i)) {
				return false;
			}
			fpu->top = (fpu->top - 1) & 7;
			fpu->f[fpu->top] = u.f;
			fpu->wide &= ~(1u << fpu->top);
			break;
		}
		case 1:
			cpu_setexc(cpu, 6, 0);
			return false;
		case 2: { // FST float32
			if (!fpstoref32(fpu, cpu, seg, addr)) {
				return false;
			}
			break;
		}
		case 3: { // FSTP float32
			if (!fpstoref32(fpu, cpu, seg, addr)) {
				return false;
			}
			fppop(fpu);
			break;
		}
		case 4: // FLDENV
			if (opsz16) {
				u16 cw, sw;
				if(!cpu_load16(cpu, seg, addr, &cw))
					return false;
				if(!cpu_load16(cpu, seg, addr + 2, &sw))
					return false;
				setcw(fpu, cw);
				setsw(fpu, sw);
			} else {
				u16 cw, sw;
				if(!cpu_load16(cpu, seg, addr, &cw))
					return false;
				if(!cpu_load16(cpu, seg, addr + 4, &sw))
					return false;
				setcw(fpu, cw);
				setsw(fpu, sw);
			}
			break;
		case 5: { // FLDCW
			u16 cw;
			if(!cpu_load16(cpu, seg, addr, &cw))
				return false;
			setcw(fpu, cw);
			break;
		}
		case 6: // FNSTENV
			if (opsz16) {
				if(!cpu_store16(cpu, seg, addr, fpu->cw))
					return false;
				u16 sw = getsw(fpu);
				if(!cpu_store16(cpu, seg, addr + 2, sw))
					return false;
				if(!cpu_store16(cpu, seg, addr + 4, 0 /* tw */))
					return false;
			} else {
				if(!cpu_store32(cpu, seg, addr, fpu->cw))
					return false;
				u16 sw = getsw(fpu);
				if(!cpu_store32(cpu, seg, addr + 4, sw))
					return false;
				if(!cpu_store32(cpu, seg, addr + 8, 0 /* tw */))
					return false;
			}
			break;
		case 7: // FNSTCW
			if(!cpu_store16(cpu, seg, addr, fpu->cw))
				return false;
			break;
		}
		break;
	}
	case 2: {
		a = fpget(fpu, 0);
		double b;
		bool r = fploadi32(cpu, seg, addr, &b);
		if (!r)
			return false;
		fparith(fpu, group, 0, a, b);
		break;
	}
	case 3:
		switch (group) {
		case 0: { // FILD int32
			if (!fploadi32(cpu, seg, addr, &a)) {
				return false;
			}
			fppush(fpu, a);
			break;
		}
		case 1: // FISTTP int32
		case 2: // FIST int32
		case 3: // FISTP int32
		{
			a = fpget(fpu, 0);
			if (group != 1) {
				int rc = (fpu->cw >> 10) & 3;
				a = fpround(a, rc);
			}
			if (!fpstorei32(cpu, seg, addr, a)) {
				return false;
			}
			if (group != 2)
				fppop(fpu);
			break;
		}
		case 4:
			cpu_setexc(cpu, 6, 0);
			return false;
		case 5: { // FLD float80
			F80 raw;
			if (!fploadf80(cpu, seg, addr, &raw)) {
				return false;
			}
			fpu->top = (fpu->top - 1) & 7;
			setraw(fpu, fpu->top, raw);
			break;
		}
		case 6:
			cpu_setexc(cpu, 6, 0);
			return false;
		case 7: { // FSTP float80
			F80 raw = getraw(fpu, fpu->top);
			if (!fpstoref80(cpu, seg, addr, raw)) {
				return false;
			}
			fppop(fpu);
			break;
		}
		}
		break;
	case 4: {
		a = fpget(fpu, 0);
		double b;
		bool r = fploadf64(cpu, seg, addr, &b);
		if (!r)
			return false;
		fparith(fpu, group, 0, a, b);
		break;
	}
	case 5:
		switch (group) {
		case 0: { // FLD float64
			if (!fploadf64(cpu, seg, addr, &a)) {
				return false;
			}
			fppush(fpu, a);
			break;
		}
		case 1: { // FISTTP int64
			a = fpget(fpu, 0);
			if (!fpstorei64(cpu, seg, addr, a)) {
				return false;
			}
			fppop(fpu);
			break;
		}
		case 2: { // FST float64
			a = fpget(fpu, 0);
			if (!fpstoref64(cpu, seg, addr, a)) {
				return false;
			}
			break;
		}
		case 3: { // FSTP float64
			a = fpget(fpu, 0);
			if (!fpstoref64(cpu, seg, addr, a)) {
				return false;
			}
			fppop(fpu);
			break;
		}
		case 4: { // FRSTOR
			uword start = addr;
			if (opsz16) {
				u16 cw, sw;
				if (!cpu_load16(cpu, seg, addr, &cw))
					return false;
				if (!cpu_load16(cpu, seg, addr + 2, &sw))
					return false;
				setcw(fpu, cw);
				setsw(fpu, sw);
				start += 14;
			} else {
				u16 cw, sw;
				if (!cpu_load16(cpu, seg, addr, &cw))
					return false;
				if (!cpu_load16(cpu, seg, addr + 4, &sw))
					return false;
				setcw(fpu, cw);
				setsw(fpu, sw);
				start += 28;
			}
			for (int i = 0; i < 8; i++) {
				const unsigned int j = (fpu->top + i) & 7;
				F80 raw;
				if (!fploadf80(cpu, seg, start, &raw))
					return false;
				setraw(fpu, j, raw);
				start += 10;
			}
			break;
		}
		case 5:
			cpu_setexc(cpu, 6, 0);
			return false;
		case 6: { // FNSAVE
			uword start = addr;
			if (opsz16) {
				if(!cpu_store16(cpu, seg, addr, fpu->cw))
					return false;
				u16 sw = getsw(fpu);
				if(!cpu_store16(cpu, seg, addr + 2, sw))
					return false;
				if(!cpu_store16(cpu, seg, addr + 4, 0 /* tw */))
					return false;
				start += 14;
			} else {
				if(!cpu_store32(cpu, seg, addr, fpu->cw))
					return false;
				u16 sw = getsw(fpu);
				if(!cpu_store32(cpu, seg, addr + 4, sw))
					return false;
				if(!cpu_store32(cpu, seg, addr + 8, 0 /* tw */))
					return false;
				start += 28;
			}
			for (int i = 0; i < 8; i++) {
				const unsigned int j = (fpu->top + i) & 7;
				if (!fpstoref80(cpu, seg, start, getraw(fpu, j)))
					return false;
				start += 10;
			}
			fpu->sw = 0;
			fpu->top = 0;
			setcw(fpu, 0x37f);
			break;
		}
		case 7: // FNSTSW
			if (!cpu_store16(cpu, seg, addr, getsw(fpu)))
				return false;
			break;
		}
		break;
	case 6: {
		a = fpget(fpu, 0);
		double b;
		bool r = fploadi16(cpu, seg, addr, &b);
		if (!r)
			return false;
		fparith(fpu, group, 0, a, b);
		break;
	}
	case 7:
		switch (group) {
		case 0: { // FILD int16
			if (!fploadi16(cpu, seg, addr, &a)) {
				return false;
			}
			fppush(fpu, a);
			break;
		}
		case 1: // FISTTP int16
		case 2: // FIST int16
		case 3: // FISTP int16
		{
			a = fpget(fpu, 0);
			if (group != 1) {
				int rc = (fpu->cw >> 10) & 3;
				a = fpround(a, rc);
			}
			if (!fpstorei16(cpu, seg, addr, a)) {
				return false;
			}
			if (group != 2)
				fppop(fpu);
			break;
		}
		case 4: { // FBLD
			if (!fploadbcd(cpu, seg, addr, &a)) {
				return false;
			}
			fppush(fpu, a);
			break;
		}
		case 5: { // FILD int64
			if (!fploadi64(cpu, seg, addr, &a)) {
				return false;
			}
			fppush(fpu, a);
			break;
		}
		case 6: { // FBSTP
			int rc = (fpu->cw >> 10) & 3;
			a = fpget(fpu, 0);
			a = fpround(a, rc);
			if (!fpstorebcd(cpu, seg, addr, a)) {
				return false;
			}
			fppop(fpu);
			break;
		}
		case 7: { // FISTP int64
			int rc = (fpu->cw >> 10) & 3;
			a = fpget(fpu, 0);
			a = fpround(a, rc);
			if (!fpstorei64(cpu, seg, addr, a)) {
				return false;
			}
			fppop(fpu);
			break;
		}
		}
		break;
	}
	return true;
}

#define PI		3.141592653589793238462L
#define L2E		1.4426950408889634073605L
#define L2T		3.3219280948873623478693L
#define LN2		0.69314718055994530941683L
#define LG2		0.30102999566398119521379L

static bool cmov_cond(FPU *fpu, void *cpu, int i)
{
	(void)fpu;
	uword flags = cpu_getflags(cpu);
	switch(i) {
	case 0x0: return flags & CF;
	case 0x1: return flags & ZF;
	case 0x2: return flags & (CF | ZF);
	case 0x3: return flags & PF;
	default: assert(false);
	}
}

static void ucomi(FPU *fpu, void *cpu, int i)
{
	double a = fpget(fpu, 0);
	double b = fpget(fpu, i);
	if (isunordered(a, b)) {
		cpu_setflags(cpu, ZF | PF | CF, 0);
	} else if (a == b) {
		cpu_setflags(cpu, ZF, PF | CF);
	} else if (a < b) {
		cpu_setflags(cpu, CF, ZF | PF);
	} else {
		cpu_setflags(cpu, 0, ZF | PF | CF);
	}
}

bool fpu_exec1(FPU *fpu, void *cpu, int op, int group, unsigned int i)
{
	switch (op) {
	case 0: {
		double a = fpget(fpu, 0);
		double b = fpget(fpu, i);
		fparith(fpu, group, 0, a, b);
		break;
	}
	case 1: {
		double temp, temp2;
		switch (group) {
		case 0: // FLD
			fpu->top = (fpu->top - 1) & 7;
			fpcopy(fpu, 0, i + 1);
			break;
		case 1: // FXCH
			fpxchg(fpu, i);
			break;
		case 2: // FNOP
			break;
		case 3: // FSTP
			fpcopy(fpu, i, 0);
			fppop(fpu);
			break;
		case 4:
			temp = fpget(fpu, 0);
			switch (i) {
			case 0: // FCHS
			case 1: { // FABS
				union union32 u = { .f = fpu->f[fpu->top] };
				u.i = i ? u.i & 0x7fffffffu : u.i ^ 0x80000000u;
				if (fpu->wide >> fpu->top & 1)
					fpset(fpu, 0, i || signbit(temp) ? fabs(temp) : copysign(temp, -1.0));
				else
					fpu->f[fpu->top] = u.f;
				break;
			}
			case 2:
			case 3:
			case 6:
			case 7:
				cpu_setexc(cpu, 6, 0);
				return false;
			case 4: // FTST
				fparith(fpu, 2, 0, temp, 0.0);
				break;
			case 5: // FXAM
				if (signbit(temp)) {
					fpu->sw |= C1;
				} else {
					fpu->sw &= ~C1;
				}
				if(temp == 0.0) {
					fpu->sw |= C3;
					fpu->sw &= ~(C0 | C2);
				} else if (isnan(temp)) {
					fpu->sw |= C0;
					fpu->sw &= ~(C2 | C3);
				} else if (isfinite(temp)) {
					fpu->sw |= C2;
					fpu->sw &= ~(C0 | C3);
				} else {
					fpu->sw |= (C0 | C2);
					fpu->sw &= ~C3;
				}
				break;
			}
			break;
		case 5:
			switch (i) {
			case 0: // FLD1
				fppush(fpu, 1.0);
				break;
			case 1: // FLDL2T
				fppush(fpu, L2T);
				break;
			case 2: // FLDL2E
				fppush(fpu, L2E);
				break;
			case 3: // FLDPI
				fppush(fpu, PI);
				break;
			case 4: // FLDLG2
				fppush(fpu, LG2);
				break;
			case 5: // FLDLN2
				fppush(fpu, LN2);
				break;
			case 6: // FLDZ
				fppush(fpu, 0.0);
				break;
			case 7:
				cpu_setexc(cpu, 6, 0);
				return false;
			}
			break;
		case 6:
			temp = fpget(fpu, 0);
			switch (i) {
			case 0: // F2XM1
				fpset(fpu, 0, pow(2.0, temp) - 1);
				break;
			case 1: // FYL2X
				temp2 = fpget(fpu, 1);
				fpset(fpu, 1, temp2 * log2(temp));
				fppop(fpu);
				break;
			case 2: // FPTAN
				fpset(fpu, 0, tan(temp));
				fppush(fpu, 1.0);
				fpu->sw &= ~C2;
				break;
			case 3: // FPATAN
				temp2 = fpget(fpu, 1);
				fpset(fpu, 1, atan2(temp2, temp));
				fppop(fpu);
				break;
			case 4: { // FXTRACT
				int exp;
				double mant = frexp(temp, &exp);
				mant *= 2;
				exp--;
				fpset(fpu, 0, exp);
				fppush(fpu, mant);
				break;
			}
			case 5: { // FPREM1
				temp2 = fpget(fpu, 1);
				int64_t q = nearbyint(temp / temp2); // TODO: overflow
				fpset(fpu, 0, temp - q * temp2);
				fpu->sw &= ~C2;
				if (q & 1) fpu->sw |= C1; else fpu->sw &= ~C1;
				if (q & 2) fpu->sw |= C3; else fpu->sw &= ~C3;
				if (q & 4) fpu->sw |= C0; else fpu->sw &= ~C0;
				break;
			}
			case 6: // FDECSTP
				fpu->top = (fpu->top - 1) & 7;
				break;
			case 7: // FINCSTP
				fpu->top = (fpu->top + 1) & 7;
				break;
			}
			break;
		case 7:
			temp = fpget(fpu, 0);
			switch (i) {
			case 0: { // FPREM
				temp2 = fpget(fpu, 1);
				int64_t q = temp / temp2; // TODO: overflow
				fpset(fpu, 0, temp - q * temp2);
				fpu->sw &= ~C2;
				if (q & 1) fpu->sw |= C1; else fpu->sw &= ~C1;
				if (q & 2) fpu->sw |= C3; else fpu->sw &= ~C3;
				if (q & 4) fpu->sw |= C0; else fpu->sw &= ~C0;
				break;
			}
			case 1: // FYL2XP1
				temp2 = fpget(fpu, 1);
				fpset(fpu, 1, temp2 * log2(1.0 + temp));
				fppop(fpu);
				break;
			case 2: { // FSQRT
				float x, z;
				if (!fpu->precise && as_float(temp, &x) && host_sqrt(fpu, x, &z)) {
					fpset(fpu, 0, z);
					break;
				}
				temp = sqrt(temp);
				fpset(fpu, 0, fpu->precise ? temp : round24(temp, rounding(fpu)));
				break;
			}
			case 3: { // FSINCOS
				double s, c;
#ifdef _GNU_SOURCE
				sincos(temp, &s, &c);
#else
				s = sin(temp);
				c = cos(temp);
#endif
				fpset(fpu, 0, s);
				fppush(fpu, c);
				fpu->sw &= ~C2;
				break;
			}
			case 4: { // FRNDINT
				int rc = (fpu->cw >> 10) & 3;
				fpset(fpu, 0, fpround(temp, rc));
				break;
			}
			case 5: // FSCALE
				fpset(fpu, 0,
				      temp * pow(2.0, trunc(fpget(fpu, 1))));
				break;
			case 6: // FSIN
				fpset(fpu, 0, sin(temp));
				fpu->sw &= ~C2;
				break;
			case 7: // FCOS
				fpset(fpu, 0, cos(temp));
				fpu->sw &= ~C2;
				break;
			}
			break;
		}
		break;
	}
	case 2:
		switch (group) {
		case 5:
			if (i == 1) { // FUCOMPP
				double a = fpget(fpu, 0);
				double b = fpget(fpu, 1);
				if (isunordered(a, b)) {
					fpu->sw |= C0 | C2 | C3;
				} else if (a == b) {
					fpu->sw |= C3;
					fpu->sw &= ~(C0 | C2);
				} else if (a < b) {
					fpu->sw |= C0;
					fpu->sw &= ~(C2 | C3);
				} else {
					fpu->sw &= ~(C0 | C2 | C3);
				}
				fppop(fpu);
				fppop(fpu);
				break;
			}
			cpu_setexc(cpu, 6, 0);
			return false;
		case 0: case 1: case 2: case 3: // FCMOV
			if (cmov_cond(fpu, cpu, group))
				fpset(fpu, 0, fpget(fpu, i));
			break;
		default:
			cpu_setexc(cpu, 6, 0);
			return false;
		}
		break;
	case 3:
		switch (group) {
		case 4:
			switch (i) {
			case 0:
			case 1: // 8087 only
			case 4: // FNSETPM
			case 5: // FRSTPM
				/* nothing */
				break;
			case 2: // FNCLEX
				fpu->sw &= ~0x80ff;
				break;
			case 3: // FNINIT
				fpu->sw = 0;
				fpu->top = 0;
				setcw(fpu, 0x37f);
				break;
			case 6:
			case 7:
				cpu_setexc(cpu, 6, 0);
				return false;
			}
			break;
		case 0: case 1: case 2: case 3: // FCMOV
			if (!cmov_cond(fpu, cpu, group))
				fpset(fpu, 0, fpget(fpu, i));
			break;
		case 5: // FUCOMI
		case 6: // FCOMI TODO: raise IA
			ucomi(fpu, cpu, i);
			break;
		default:
			cpu_setexc(cpu, 6, 0);
			return false;
		}
		break;
	case 4: {
		double a = fpget(fpu, 0);
		double b = fpget(fpu, i);
		fparith(fpu, group, i, a, b);
		break;
	}
	case 5: {
		switch (group) {
		case 0: // FFREE
			// tw
			break;
		case 1: // FXCH
			fpxchg(fpu, i);
			break;
		case 2: // FST
			fpcopy(fpu, i, 0);
			break;
		case 3: // FSTP
			fpcopy(fpu, i, 0);
			fppop(fpu);
			break;
		case 4: // FUCOM
		case 5: // FUCOMP
		{
			double a = fpget(fpu, 0);
			double b = fpget(fpu, i);
			if (isunordered(a, b)) {
				fpu->sw |= C0 | C2 | C3;
			} else if (a == b) {
				fpu->sw |= C3;
				fpu->sw &= ~(C0 | C2);
			} else if (a < b) {
				fpu->sw |= C0;
				fpu->sw &= ~(C2 | C3);
			} else {
				fpu->sw &= ~(C0 | C2 | C3);
			}
			if (group == 5)
				fppop(fpu);
			break;
		}
		case 6:
		case 7:
			cpu_setexc(cpu, 6, 0);
			return false;
		}
		break;
	}
	case 6: {
		double a = fpget(fpu, 0);
		double b = fpget(fpu, i);
		fparith(fpu, group, i, a, b);
		fppop(fpu);
		break;
	}
	case 7:
		switch (group) {
		case 0: // FFREEP
			// tw
			fppop(fpu);
			break;
		case 1: { // FXCH
			fpxchg(fpu, i);
			break;
		}
		case 2: // FSTP
		case 3: { // FSTP
			fpcopy(fpu, i, 0);
			fppop(fpu);
			break;
		}
		case 4:
			if (i == 0) { // FNSTSW
				u16 sw = getsw(fpu);
				((CPU*)cpu)->gprx[AX_REG_IDX].r16 = sw;
			} else {
				cpu_setexc(cpu, 6, 0);
				return false;
			}
			break;
		case 5: // FUCOMIP
		case 6: // FCOMIP TODO: raise IA
			ucomi(fpu, cpu, i);
			fppop(fpu);
			break;
		case 7:
			cpu_setexc(cpu, 6, 0);
			return false;
		}
		break;
	}
	return true;
}

#ifdef I386_ENABLE_MMX
#define MMX_fpu_c
#include "simd.inc"
#undef MMX_fpu_c
#endif
