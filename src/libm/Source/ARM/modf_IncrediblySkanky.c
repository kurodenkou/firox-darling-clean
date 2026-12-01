#if defined(__SOFTFP__) || defined(__arm64__)

#include <math.h>
#if defined(__SOFTFP__)
#warning Temporary softfloat implementation of modf, performance is expected to be terrible.
#endif

double modf(double x, double *iptr) {
	*iptr = __builtin_trunc(x);
	double tmp = isinf(x) ? 0.0 : x - *iptr;
	return __builtin_copysign(tmp, x);
}

#endif
