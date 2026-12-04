#include <math.h>

long double ldexpl(long double x, int exponent)
{
    return ldexp(x, exponent);
}

double fabs(double x)
{
    return __builtin_fabs(x);
}
