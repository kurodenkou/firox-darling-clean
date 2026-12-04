#pragma once
#include <_boxarm_sdk.h>
__BOXARM_BEGIN
#define M_PI 3.14159265358979323846
#define HUGE_VAL __builtin_huge_val()
#define NAN __builtin_nanf("")
#define isnan(x) __builtin_isnan(x)
double sqrt(double);
double pow(double, double);
double sin(double);
double cos(double);
double atan2(double, double);
double exp(double);
double log(double);
double floor(double);
double fmod(double, double);
double fma(double, double, double);
float floorf(float);
float sqrtf(float);
float powf(float, float);
long lround(double);
double ldexp(double, int);
double frexp(double, int *);
__BOXARM_END
