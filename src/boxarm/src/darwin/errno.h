#pragma once

#include <cerrno>

namespace boxarm::darwin {

struct ErrnoPair {
    int linux_value, darwin_value;
};

// Linux errno values 1-34 equal Darwin's, except EAGAIN (11 vs 35).
inline constexpr ErrnoPair kErrno[] = {
    {EAGAIN, 35},          {EDEADLK, 11},       {ENAMETOOLONG, 63},  {ENOLCK, 77},        {ENOSYS, 78},
    {ENOTEMPTY, 66},       {ELOOP, 62},         {EOPNOTSUPP, 102},   {EINPROGRESS, 36},   {EALREADY, 37},
    {ENOTSOCK, 38},        {EDESTADDRREQ, 39},  {EMSGSIZE, 40},      {EPROTOTYPE, 41},    {ENOPROTOOPT, 42},
    {EPROTONOSUPPORT, 43}, {EAFNOSUPPORT, 47},  {EADDRINUSE, 48},    {EADDRNOTAVAIL, 49}, {ENETDOWN, 50},
    {ENETUNREACH, 51},     {ECONNABORTED, 53},  {ECONNRESET, 54},    {ENOBUFS, 55},       {EISCONN, 56},
    {ENOTCONN, 57},        {ETIMEDOUT, 60},     {ECONNREFUSED, 61},  {EHOSTUNREACH, 65},  {EOVERFLOW, 84},
    {EILSEQ, 92},          {ECANCELED, 89},     {EDQUOT, 69},        {ESTALE, 70},        {EIDRM, 90},
    {ENOMSG, 91},          {EPFNOSUPPORT, 46},  {ESHUTDOWN, 58},     {ETOOMANYREFS, 59},  {EHOSTDOWN, 64},
    {EUSERS, 68},          {EREMOTE, 71},       {ENOLINK, 97},       {EPROTO, 100},       {EBADMSG, 94},
    {ENODATA, 96},         {ENOSR, 98},         {ENOSTR, 99},        {ETIME, 101},        {EMULTIHOP, 95},
    {ENOTRECOVERABLE, 104}, {EOWNERDEAD, 105},
};

// Darwin ENOTSUP (45) has no separate Linux value; it maps to EOPNOTSUPP.
inline constexpr int kDarwinENOTSUP = 45;

inline int errno_from_linux(int e) {
    if (e == 0) return 0;
    if (e >= 1 && e <= 34 && e != EAGAIN) return e;
    for (auto [l, d] : kErrno)
        if (l == e) return d;
    return 5;  // EIO
}

inline int errno_to_linux(int e) {
    if (e == 0) return 0;
    if (e == kDarwinENOTSUP) return EOPNOTSUPP;
    for (auto [l, d] : kErrno)
        if (d == e) return l;
    if (e >= 1 && e <= 34) return e == 11 ? EDEADLK : e;
    return EIO;
}


}  // namespace boxarm::darwin
