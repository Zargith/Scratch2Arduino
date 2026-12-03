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
//   Past kStackBudget bytes below the base given by s2a_pocketpy_set_stack_base(), the call raises
//   RecursionError instead. In release builds pocketpy calls them through the py_callcfunc macro of
//   pocketpy.h, replaced below (pocketpy.c includes the header again, guarded, keeping ours).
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

#include "pocketpy.c"

// --- memory --------------------------------------------------------------------------------------
// Only one Python program runs at a time, under the interpreter's mutex (script_python.cpp): the
// counters need no lock.

static const size_t kGcHintBytes = (size_t)32 * 1024 * 1024;
static const size_t kMemoryCap = (size_t)512 * 1024 * 1024;

/// Before each block: its size, keeping the block aligned for any type.
typedef union {
    size_t size;
    max_align_t align;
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

const void* s2a_pocketpy_set_stack_base(const void* base) {
    const void* previous = (const void*)s2aStackBase;
    s2aStackBase = (uintptr_t)base;
    return previous;
}

bool s2a_pocketpy_callcfunc(py_CFunction function, int argc, py_Ref argv) {
    char here = 0;
    const uintptr_t at = (uintptr_t)&here;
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
