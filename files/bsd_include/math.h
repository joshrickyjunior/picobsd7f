/* math.h -- math functions for the BSD-ABI libc layer */
#ifndef _BSD_MATH_H
#define _BSD_MATH_H

#define M_PI 3.14159265358979323846
#define HUGE_VAL (1e308 * 10.0)

double fabs(double x);
double floor(double x);
double ceil(double x);
double round(double x);
double sqrt(double x);
double sin(double x);
double cos(double x);
double tan(double x);

static inline float fabsf(float x) { return (float)fabs((double)x); }
static inline float floorf(float x) { return (float)floor((double)x); }
static inline float ceilf(float x) { return (float)ceil((double)x); }
static inline float roundf(float x) { return (float)round((double)x); }
static inline float sqrtf(float x) { return (float)sqrt((double)x); }
static inline float sinf(float x) { return (float)sin((double)x); }
static inline float cosf(float x) { return (float)cos((double)x); }
static inline float tanf(float x) { return (float)tan((double)x); }

#endif
