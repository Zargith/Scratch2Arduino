// Compiles pocketpy (fetched by cmake/EmboiteDependencies.cmake) with three changes, made from here
// without touching pocketpy's code:
//
// - its clock() goes through emb_pocketpy_clock() (core/src/script_python.cpp). pocketpy can stop a
//   script with its watchdog only, which compares clock() with a deadline at every step; a clock
//   that jumps to the end of time when the Stop button is pressed (or the program uses too much
//   memory) stops any script, even "while True: pass". <time.h> is included first so that the
//   macro does not touch it.
// - its memory goes through a counting allocator (audit #178). pocketpy's garbage collector counts
//   objects, not bytes, and runs only at a function call: a loop making big lists grew to gigabytes
//   before a collection, and pocketpy ends the whole application when malloc fails. Every
//   kGcHintBytes more, a collection is asked for at the next call; above kMemoryCap the program is
//   stopped (emb_pocketpy_memory_exceeded()).
// - every call to a C function (list printing, comparison, hash...) checks the C stack (audit
//   #178): str() or == on a list nested 200 000 times recursed in C until the application crashed.
//   Past kStackBudget bytes below the base marked by emb_pocketpy_mark_stack_base(), the call raises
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

clock_t emb_pocketpy_clock(void);
#define clock() emb_pocketpy_clock()

void* emb_pocketpy_malloc(size_t size);
void* emb_pocketpy_realloc(void* pointer, size_t size);
void emb_pocketpy_free(void* pointer);
#define PK_MALLOC(size) emb_pocketpy_malloc(size)
#define PK_REALLOC(pointer, size) emb_pocketpy_realloc((pointer), (size))
#define PK_FREE(pointer) emb_pocketpy_free(pointer)

#define PK_IS_AMALGAMATED_C // as pocketpy.c does before including its header
#include "pocketpy.h"

bool emb_pocketpy_callcfunc(py_CFunction function, int argc, py_Ref argv);
#ifdef py_callcfunc
#undef py_callcfunc
#define py_callcfunc(function, argc, argv) emb_pocketpy_callcfunc((function), (argc), (argv))
#endif

/// True when the program must stop: Stop pressed or memory limit (core/src/script_python.cpp).
bool emb_pocketpy_stopping(void);
bool emb_pocketpy_timeout(void);
#undef TimeoutError
#define TimeoutError(...) emb_pocketpy_timeout()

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
} EmbBlockHeader;

static size_t embUsed = 0; // bytes held by pocketpy
static size_t embNextHint = (size_t)32 * 1024 * 1024;
static bool embExceeded = false;

static void emb_grew(void) {
    if (embUsed > embNextHint) {
        embNextHint = embUsed + kGcHintBytes;
        if (pk_current_vm != NULL) {
            // Collected at the next function call (ManagedHeap__collect_hint).
            pk_current_vm->heap.gc_counter = pk_current_vm->heap.gc_threshold;
        }
    }
    if (embUsed > kMemoryCap) {
        embExceeded = true;
    }
}

static void emb_shrank(void) {
    if (embUsed + kGcHintBytes < embNextHint) {
        embNextHint = embUsed + kGcHintBytes;
    }
}

void* emb_pocketpy_malloc(size_t size) {
    if (size > SIZE_MAX - sizeof(EmbBlockHeader)) {
        return NULL;
    }
    EmbBlockHeader* block = (EmbBlockHeader*)malloc(sizeof(EmbBlockHeader) + size);
    if (block == NULL) {
        return NULL;
    }
    block->size = size;
    embUsed += size;
    emb_grew();
    return block + 1;
}

void* emb_pocketpy_realloc(void* pointer, size_t size) {
    if (pointer == NULL) {
        return emb_pocketpy_malloc(size);
    }
    if (size > SIZE_MAX - sizeof(EmbBlockHeader)) {
        return NULL;
    }
    EmbBlockHeader* block = (EmbBlockHeader*)pointer - 1;
    const size_t previous = block->size;
    EmbBlockHeader* moved = (EmbBlockHeader*)realloc(block, sizeof(EmbBlockHeader) + size);
    if (moved == NULL) {
        return NULL; // the old block is still valid and counted
    }
    moved->size = size;
    embUsed = embUsed - previous + size;
    if (size > previous) {
        emb_grew();
    } else {
        emb_shrank();
    }
    return moved + 1;
}

void emb_pocketpy_free(void* pointer) {
    if (pointer == NULL) {
        return;
    }
    EmbBlockHeader* block = (EmbBlockHeader*)pointer - 1;
    embUsed -= block->size;
    emb_shrank();
    free(block);
}

bool emb_pocketpy_memory_exceeded(void) { return embExceeded; }

void emb_pocketpy_reset_memory_limit(void) { embExceeded = false; }

// --- C stack -------------------------------------------------------------------------------------

/// Room for C calls below the base: the program's thread has at least 512 KB (macOS), and the
/// compiler of a statement admitted by script_python.cpp needs much less.
static const size_t kStackBudget = (size_t)256 * 1024;

static uintptr_t embStackBase = 0; // 0: no check
static bool embRaising = false;    // making the RecursionError calls C functions too

// Where the C stack is now. The frame address, not the address of a local variable: with
// AddressSanitizer, locals can live on a "fake stack" in the heap, far from the real one.
#if defined(__GNUC__) || defined(__clang__)
#define EMBOITE_STACK_HERE() ((uintptr_t)__builtin_frame_address(0))
#elif defined(_MSC_VER)
#include <intrin.h>
#define EMBOITE_STACK_HERE() ((uintptr_t)_AddressOfReturnAddress())
#else
#define EMBOITE_STACK_HERE() ((uintptr_t)&(char){0})
#endif

uintptr_t emb_pocketpy_mark_stack_base(void) {
    const uintptr_t previous = embStackBase;
    embStackBase = EMBOITE_STACK_HERE();
    return previous;
}

void emb_pocketpy_restore_stack_base(uintptr_t previous) { embStackBase = previous; }

bool emb_pocketpy_timeout(void) {
    if (emb_pocketpy_stopping() && pk_current_vm != NULL) {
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

static size_t emb_room(void) { return embUsed < kMemoryCap ? kMemoryCap - embUsed : 0; }

/// True when `count` items of `unit` bytes do not fit in the memory left.
static bool emb_too_many(py_i64 count, size_t unit) {
    if (count <= 0) {
        return false;
    }
    if (unit == 0) {
        return count > kMaxEmptyRepeats;
    }
    return (uint64_t)count > emb_room() / unit;
}

/// A C function that would make, in one go and without a step where the limit is seen, a result
/// past the memory limit: [0] * 10**9, 'a'.ljust(10**10), list(range(10**9)).
static bool emb_makes_too_much(py_CFunction function, int argc, py_Ref argv) {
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
        return span > 0 && emb_too_many(span / step + 1, sizeof(py_TValue));
    }
    const py_i64 times = py_toint(py_arg(1));
    if ((function == list__mul__ || function == list__rmul__) && py_istype(py_arg(0), tp_list)) {
        return emb_too_many(times, (size_t)((List*)py_touserdata(py_arg(0)))->length * sizeof(py_TValue));
    }
    if (!py_istype(py_arg(0), tp_str)) {
        return false;
    }
    if (function == str__mul__ || function == str__rmul__) {
        return emb_too_many(times, (size_t)py_tosv(py_arg(0)).size);
    }
    if (function == str_ljust || function == str_rjust || function == str_zfill) {
        return emb_too_many(times, 1); // the width, in characters
    }
    return false;
}

bool emb_pocketpy_callcfunc(py_CFunction function, int argc, py_Ref argv) {
    if (emb_makes_too_much(function, argc, argv)) {
        embExceeded = true;
        return emb_pocketpy_timeout();
    }
    const uintptr_t at = EMBOITE_STACK_HERE();
    if (embStackBase != 0 && !embRaising) {
        const uintptr_t used = embStackBase > at ? embStackBase - at : at - embStackBase;
        if (used > kStackBudget) {
            embRaising = true;
            const bool raised = py_exception(tp_RecursionError, "maximum recursion depth exceeded");
            embRaising = false;
            return raised;
        }
    }
    return function(argc, argv);
}
