#include "cpu/native-call.h"

#include <cstring>

#include "cpu/cpu.h"
#include "log.h"

namespace boxarm {

void NativeArgs::add_int(uint64_t v) {
    if (nint == kMaxInt) fatal("native call needs more than %d integer arguments", kMaxInt);
    ints[nint++] = v;
}

void NativeArgs::add_fp(uint64_t bits) {
    if (nfp == kMaxFp) fatal("native call needs more than %d floating-point arguments", kMaxFp);
    fps[nfp++] = bits;
}

namespace {
double as_double(uint64_t bits) {
    double d;
    std::memcpy(&d, &bits, 8);
    return d;
}
}  // namespace

// The callee is called through a variadic prototype: SysV places integer and
// SSE arguments the same way for variadic and fixed calls, and the variadic
// form makes the compiler set %al, which variadic natives such as printf need
// to find their SSE arguments. Integer arguments past the sixth go to the
// stack in order, after the eight SSE registers are filled.
using VarFnI = uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, ...);
using VarFnD = double (*)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, ...);

#define BOXARM_NATIVE_ARGS                                                                                   \
    a.ints[0], a.ints[1], a.ints[2], a.ints[3], a.ints[4], a.ints[5], as_double(a.fps[0]), as_double(a.fps[1]), \
        as_double(a.fps[2]), as_double(a.fps[3]), as_double(a.fps[4]), as_double(a.fps[5]),                   \
        as_double(a.fps[6]), as_double(a.fps[7]), a.ints[6], a.ints[7], a.ints[8], a.ints[9], a.ints[10],     \
        a.ints[11], a.ints[12], a.ints[13], a.ints[14], a.ints[15]

uint64_t call_native_int(void* fn, const NativeArgs& a) {
    return reinterpret_cast<VarFnI>(fn)(BOXARM_NATIVE_ARGS);
}

uint64_t call_native_fp(void* fn, const NativeArgs& a) {
    const double d = reinterpret_cast<VarFnD>(fn)(BOXARM_NATIVE_ARGS);
    uint64_t bits;
    std::memcpy(&bits, &d, 8);
    return bits;
}

#undef BOXARM_NATIVE_ARGS

bool call_native_leaf(Cpu& cpu, void* fn, const char* sig) {
    if (!fn || !sig || !sig[0] || sig[1] != ':' || !std::strchr("viulLpfd", sig[0]))
        return false;

    NativeArgs args;
    int integer = 0;
    int floating = 0;
    for (const char* type = sig + 2; *type; ++type) {
        if (integer + floating == 8) return false;
        switch (*type) {
        case 'i':
            args.add_int(static_cast<int64_t>(static_cast<int32_t>(cpu.reg(integer++))));
            break;
        case 'u':
            args.add_int(static_cast<uint32_t>(cpu.reg(integer++)));
            break;
        case 'l':
        case 'L':
        case 'p':
            args.add_int(cpu.reg(integer++));
            break;
        case 'f':
            args.add_fp(static_cast<uint32_t>(cpu.vec(floating++)[0]));
            break;
        case 'd':
            args.add_fp(cpu.vec(floating++)[0]);
            break;
        default:
            return false;
        }
    }

    if (*sig == 'f' || *sig == 'd') {
        uint64_t result = call_native_fp(fn, args);
        if (*sig == 'f') result = static_cast<uint32_t>(result);
        cpu.set_vec(0, {result, 0});
    } else {
        uint64_t result = call_native_int(fn, args);
        if (*sig == 'i') result = static_cast<int64_t>(static_cast<int32_t>(result));
        if (*sig == 'u') result = static_cast<uint32_t>(result);
        if (*sig != 'v') cpu.set_reg(0, result);
    }
    return true;
}

}  // namespace boxarm
