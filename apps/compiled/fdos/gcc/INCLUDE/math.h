/* frank-dev: <math.h>. float functions use the FPU; double ones run in
 * software (the Pico SDK's fast routines). */
#ifndef _MATH_H
#define _MATH_H
#ifdef __cplusplus
extern "C" {
#endif
#define M_PI 3.14159265358979323846
#define M_PI_2 1.57079632679489661923
#define M_E 2.7182818284590452354
#define M_SQRT2 1.41421356237309504880
#if defined(__GCC295__)
#define INFINITY (1.0f / 0.0f)
#define NAN (0.0f / 0.0f)
#define HUGE_VAL (1.0 / 0.0)
#elif defined(__GNUC__) && !defined(__TINYC__)
#define INFINITY __builtin_inff()
#define NAN __builtin_nanf("")
#define HUGE_VAL __builtin_inf()
#else
#define INFINITY __inf__
#define NAN __nan__
#define HUGE_VAL __inf__
#endif
#define HUGE_VALF INFINITY
#define M_LN2 0.69314718055994530942
#define M_LN10 2.30258509299404568402
#define M_LOG2E 1.4426950408889634074
#define M_LOG10E 0.43429448190325182765
#define M_PI_4 0.78539816339744830962
#define M_1_PI 0.31830988618379067154
#define M_2_PI 0.63661977236758134308
#define M_SQRT1_2 0.70710678118654752440
/* classification: by comparisons, which every compiler here has */
#if defined(__GNUC__) && !defined(__TINYC__) && !defined(__GCC295__)
#define isnan(x) __builtin_isnan(x)
#define isinf(x) __builtin_isinf_sign(x)
#define isfinite(x) __builtin_isfinite(x)
#define signbit(x) __builtin_signbit(x)
#define isnormal(x) __builtin_isnormal(x)
#define fpclassify(x) __builtin_fpclassify(FP_NAN, FP_INFINITE, FP_NORMAL, FP_SUBNORMAL, FP_ZERO, x)
#else
#define isnan(x) ((x) != (x))
#define isinf(x) ((x) == INFINITY ? 1 : (x) == -INFINITY ? -1 : 0)
#define isfinite(x) (!isnan(x) && !isinf(x))
#define signbit(x) ((x) < 0 || (1.0 / (double)(x)) < 0)
#define isnormal(x) (isfinite(x) && (x) != 0)
#define fpclassify(x) (isnan(x) ? FP_NAN : isinf(x) ? FP_INFINITE : (x) == 0 ? FP_ZERO : FP_NORMAL)
#endif
#define FP_NAN 0
#define FP_INFINITE 1
#define FP_ZERO 2
#define FP_SUBNORMAL 3
#define FP_NORMAL 4
#define isgreater(x, y) ((x) > (y))
#define isgreaterequal(x, y) ((x) >= (y))
#define isless(x, y) ((x) < (y))
#define islessequal(x, y) ((x) <= (y))
#define isunordered(x, y) (isnan(x) || isnan(y))
#define nan(tag) ((double)NAN)
#define nanf(tag) NAN
/* long double is double on ARM */
#define sinl sin
#define cosl cos
#define tanl tan
#define asinl asin
#define acosl acos
#define atanl atan
#define atan2l atan2
#define expl exp
#define logl log
#define log10l log10
#define powl pow
#define sqrtl sqrt
#define fabsl fabs
#define floorl floor
#define ceill ceil
#define roundl round
#define truncl trunc
#define fmodl fmod
#define ldexpl ldexp
#define frexpl frexp
#define modfl modf
double sin(double x);
double cos(double x);
double tan(double x);
double asin(double x);
double acos(double x);
double atan(double x);
double atan2(double y, double x);
double sinh(double x);
double cosh(double x);
double tanh(double x);
double exp(double x);
double exp2(double x);
double log(double x);
double log2(double x);
double log10(double x);
double pow(double x, double y);
double sqrt(double x);
double cbrt(double x);
double hypot(double x, double y);
double fabs(double x);
double floor(double x);
double ceil(double x);
double round(double x);
double trunc(double x);
double fmod(double x, double y);
double ldexp(double x, int e);
double frexp(double x, int *e);
double modf(double x, double *ip);
double fmin(double x, double y);
double fmax(double x, double y);
double expm1(double x);
double log1p(double x);
double asinh(double x);
double acosh(double x);
double atanh(double x);
double copysign(double x, double y);
double nextafter(double x, double y);
double rint(double x);
double nearbyint(double x);
long lround(double x);
long lrint(double x);
long long llround(double x);
long long llrint(double x);
double remainder(double x, double y);
double scalbn(double x, int n);
double fdim(double x, double y);
double fma(double x, double y, double z);
int ilogb(double x);
double logb(double x);
double log1p(double x);
float sinf(float x);
float cosf(float x);
float tanf(float x);
float asinf(float x);
float acosf(float x);
float atanf(float x);
float atan2f(float y, float x);
float expf(float x);
float logf(float x);
float log10f(float x);
float powf(float x, float y);
float sqrtf(float x);
float fabsf(float x);
float floorf(float x);
float ceilf(float x);
float roundf(float x);
float truncf(float x);
float fmodf(float x, float y);
float hypotf(float x, float y);
float exp2f(float x);
float log2f(float x);
float sinhf(float x);
float coshf(float x);
float tanhf(float x);
float cbrtf(float x);
float copysignf(float x, float y);
float ldexpf(float x, int e);
float frexpf(float x, int *e);
float modff(float x, float *ip);
float fminf(float x, float y);
float fmaxf(float x, float y);
float rintf(float x);
long lroundf(float x);
float nextafterf(float x, float y);
#ifdef __cplusplus
}
#endif
#endif
