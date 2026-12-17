#pragma once
// Heap diagnostics for the C6 Trip Buddy (no PSRAM): free/largest internal
// heap at named boot stages, and every task's stack size + high-water mark.
// Serial `mem` prints both.
#if TRIP_BUDDY
void trip_mem_mark(const char* tag);   // tag must be a string literal
void trip_mem_print(void);
#else
static inline void trip_mem_mark(const char*) {}
static inline void trip_mem_print(void) {}
#endif
