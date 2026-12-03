// Compiles pocketpy (fetched by cmake/S2ADependencies.cmake) with three changes, made from here
// without touching pocketpy's code:
//
// - its clock() goes through s2a_pocketpy_clock() (core/src/script_python.cpp). pocketpy can stop a
//   script with its watchdog only, which compares clock() with a deadline at every step; a clock
//   that jumps to the end of time when the Stop button is pressed (or the program uses too much
//   memory) stops any script, even "while True: pass". <time.h> is included first so that the
//   macro does not touch it.
// - its memory goes through a counting allocator (audit #178). pocketpy's garbage collector counts
//   objects, not bytes, and runs only at a function call: a loop making big lists grew to gigabytes
//   before a collection, and pocketpy ends the whole application when malloc fails. Every
//   kGcHintBytes more, a collection is asked for at the next call; above kMemoryCap the program is
//   stopped (s2a_pocketpy_memory_exceeded()).
// - every call to a C function (list printing, comparison, hash...) checks the C stack (audit
//   #178): str() or == on a list nested 200 000 times recursed in C until the application crashed.
//   Past kStackBudget bytes below the base marked by s2a_pocketpy_mark_stack_base(), the call raises
//   RecursionError instead. In release builds pocketpy calls them through the py_callcfunc macro of
//   pocketpy.h, replaced below (pocketpy.c includes the header again, guarded, keeping ours).
//   A few natives are checked there too: a list or text repeated or padded past the memory limit
//   ([0] * 10**9, 'a'.ljust(10**10), list(range(10**9))) would be made in one go, and a failed
//   malloc ends the application. Others (str.format with a huge width) are not checked.
// - its stop cannot be caught (TimeoutError, used only by the watchdog, is replaced below): a loop
//   with "try: ... except: pass" caught it and ran on past the memory limit. While the program must
//   stop, the error skips every "except" and "finally" of the running frames.
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <time.h>

clock_t s2a_pocketpy_clock(void);
#define clock() s2a_pocketpy_clock()

void* s2a_pocketpy_malloc(size_t size);
void* s2a_pocketpy_realloc(void* pointer, size_t size);
void s2a_pocketpy_free(void* pointer);
#define PK_MALLOC(size) s2a_pocketpy_malloc(size)
#define PK_REALLOC(pointer, size) s2a_pocketpy_realloc((pointer), (size))
#define PK_FREE(pointer) s2a_pocketpy_free(pointer)

#define PK_IS_AMALGAMATED_C // as pocketpy.c does before including its header
#include "pocketpy.h"

bool s2a_pocketpy_callcfunc(py_CFunction function, int argc, py_Ref argv);
#ifdef py_callcfunc
#undef py_callcfunc
#define py_callcfunc(function, argc, argv) s2a_pocketpy_callcfunc((function), (argc), (argv))
#endif

/// True when the program must stop: Stop pressed or memory limit (core/src/script_python.cpp).
bool s2a_pocketpy_stopping(void);
bool s2a_pocketpy_timeout(void);
#undef TimeoutError
#define TimeoutError(...) s2a_pocketpy_timeout()

#include "pocketpy.c"

// --- memory --------------------------------------------------------------------------------------
// Only one Python program runs at a time, under the interpreter's mutex (script_python.cpp): the
// counters need no lock.

static const size_t kGcHintBytes = (size_t)32 * 1024 * 1024;
static const size_t kMemoryCap = (size_t)512 * 1024 * 1024;

/// Before each block: its size, padded to the widest scalar (long double, long long, pointer):
/// 8 bytes with MSVC and on Apple arm64, 16 on Linux x86_64. pocketpy needs 8.
typedef union {
    size_t size;
    long double alignLongDouble; // max_align_t is missing from MSVC's C headers
    long long alignLongLong;
    void* alignPointer;
} S2aBlockHeader;

static size_t s2aUsed = 0; // bytes held by pocketpy
static size_t s2aNextHint = (size_t)32 * 1024 * 1024;
static bool s2aExceeded = false;

static void s2a_grew(void) {
    if (s2aUsed > s2aNextHint) {
        s2aNextHint = s2aUsed + kGcHintBytes;
        if (pk_current_vm != NULL) {
            // Collected at the next function call (ManagedHeap__collect_hint).
            pk_current_vm->heap.gc_counter = pk_current_vm->heap.gc_threshold;
        }
    }
    if (s2aUsed > kMemoryCap) {
        s2aExceeded = true;
    }
}

static void s2a_shrank(void) {
    if (s2aUsed + kGcHintBytes < s2aNextHint) {
        s2aNextHint = s2aUsed + kGcHintBytes;
    }
}

void* s2a_pocketpy_malloc(size_t size) {
    if (size > SIZE_MAX - sizeof(S2aBlockHeader)) {
        return NULL;
    }
    S2aBlockHeader* block = (S2aBlockHeader*)malloc(sizeof(S2aBlockHeader) + size);
    if (block == NULL) {
        return NULL;
    }
    block->size = size;
    s2aUsed += size;
    s2a_grew();
    return block + 1;
}

void* s2a_pocketpy_realloc(void* pointer, size_t size) {
    if (pointer == NULL) {
        return s2a_pocketpy_malloc(size);
    }
    if (size > SIZE_MAX - sizeof(S2aBlockHeader)) {
        return NULL;
    }
    S2aBlockHeader* block = (S2aBlockHeader*)pointer - 1;
    const size_t previous = block->size;
    S2aBlockHeader* moved = (S2aBlockHeader*)realloc(block, sizeof(S2aBlockHeader) + size);
    if (moved == NULL) {
        return NULL; // the old block is still valid and counted
    }
    moved->size = size;
    s2aUsed = s2aUsed - previous + size;
    if (size > previous) {
        s2a_grew();
    } else {
        s2a_shrank();
    }
    return moved + 1;
}

void s2a_pocketpy_free(void* pointer) {
    if (pointer == NULL) {
        return;
    }
    S2aBlockHeader* block = (S2aBlockHeader*)pointer - 1;
    s2aUsed -= block->size;
    s2a_shrank();
    free(block);
}

bool s2a_pocketpy_memory_exceeded(void) { return s2aExceeded; }

void s2a_pocketpy_reset_memory_limit(void) { s2aExceeded = false; }

// --- C stack -------------------------------------------------------------------------------------

/// Room for C calls below the base: the program's thread has at least 512 KB (macOS), and the
/// compiler of a statement admitted by script_python.cpp needs much less.
static const size_t kStackBudget = (size_t)256 * 1024;

static uintptr_t s2aStackBase = 0; // 0: no check
static bool s2aRaising = false;    // making the RecursionError calls C functions too

// Where the C stack is now. The frame address, not the address of a local variable: with
// AddressSanitizer, locals can live on a "fake stack" in the heap, far from the real one.
#if defined(__GNUC__) || defined(__clang__)
#define S2A_STACK_HERE() ((uintptr_t)__builtin_frame_address(0))
#elif defined(_MSC_VER)
#include <intrin.h>
#define S2A_STACK_HERE() ((uintptr_t)_AddressOfReturnAddress())
#else
#define S2A_STACK_HERE() ((uintptr_t)&(char){0})
#endif

uintptr_t s2a_pocketpy_mark_stack_base(void) {
    const uintptr_t previous = s2aStackBase;
    s2aStackBase = S2A_STACK_HERE();
    return previous;
}

void s2a_pocketpy_restore_stack_base(uintptr_t previous) { s2aStackBase = previous; }

bool s2a_pocketpy_timeout(void) {
    if (s2a_pocketpy_stopping() && pk_current_vm != NULL) {
        for (py_Frame* frame = pk_current_vm->top_frame; frame != NULL; frame = frame->f_back) {
            frame->exc_stack.length = 0; // no handler left: the error ends the program
        }
        pk_current_vm->watchdog_info.max_reset_time = 1; // and fires again if a C function catches it
    }
    return py_exception(tp_TimeoutError, "watchdog timeout");
}

/// Most repetitions of an empty list or text: pocketpy still loops once per repetition, with
/// no step where Stop is seen ('' * 2**40 never ended).
static const py_i64 kMaxEmptyRepeats = (py_i64)1 << 20;

static size_t s2a_room(void) { return s2aUsed < kMemoryCap ? kMemoryCap - s2aUsed : 0; }

/// True when `count` items of `unit` bytes do not fit in the memory left.
static bool s2a_too_many(py_i64 count, size_t unit) {
    if (count <= 0) {
        return false;
    }
    if (unit == 0) {
        return count > kMaxEmptyRepeats;
    }
    return (uint64_t)count > s2a_room() / unit;
}

/// A C function that would make, in one go and without a step where the limit is seen, a result
/// past the memory limit: [0] * 10**9, 'a'.ljust(10**10), list(range(10**9)).
static bool s2a_makes_too_much(py_CFunction function, int argc, py_Ref argv) {
    // 3 arguments: ljust(width, pad).
    if (argc < 2 || argc > 3 || !py_istype(py_arg(1), function == list__new__ ? tp_range : tp_int)) {
        return false;
    }
    if (function == list__new__) {
        const Range* range = (const Range*)py_touserdata(py_arg(1));
        if (range->step == 0) {
            return false;
        }
        const py_i64 span = range->step > 0 ? range->stop - range->start : range->start - range->stop;
        const py_i64 step = range->step > 0 ? range->step : -range->step;
        return span > 0 && s2a_too_many(span / step + 1, sizeof(py_TValue));
    }
    const py_i64 times = py_toint(py_arg(1));
    if ((function == list__mul__ || function == list__rmul__) && py_istype(py_arg(0), tp_list)) {
        return s2a_too_many(times, (size_t)((List*)py_touserdata(py_arg(0)))->length * sizeof(py_TValue));
    }
    if (!py_istype(py_arg(0), tp_str)) {
        return false;
    }
    if (function == str__mul__ || function == str__rmul__) {
        return s2a_too_many(times, (size_t)py_tosv(py_arg(0)).size);
    }
    if (function == str_ljust || function == str_rjust || function == str_zfill) {
        return s2a_too_many(times, 1); // the width, in characters
    }
    return false;
}

bool s2a_pocketpy_callcfunc(py_CFunction function, int argc, py_Ref argv) {
    if (s2a_makes_too_much(function, argc, argv)) {
        s2aExceeded = true;
        return s2a_pocketpy_timeout();
    }
    const uintptr_t at = S2A_STACK_HERE();
    if (s2aStackBase != 0 && !s2aRaising) {
        const uintptr_t used = s2aStackBase > at ? s2aStackBase - at : at - s2aStackBase;
        if (used > kStackBudget) {
            s2aRaising = true;
            const bool raised = py_exception(tp_RecursionError, "maximum recursion depth exceeded");
            s2aRaising = false;
            return raised;
        }
    }
    return function(argc, argv);
}
