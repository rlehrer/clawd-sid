#if TRIP_BUDDY
#include "trip_mem.h"
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace {
struct Mark { const char* tag; uint32_t free, largest; };
Mark marks[40];
int  mark_n = 0;
}

void trip_mem_mark(const char* tag) {
    if (mark_n >= (int)(sizeof(marks) / sizeof(marks[0]))) return;
    marks[mark_n++] = {tag, (uint32_t)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                       (uint32_t)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)};
}

void trip_mem_print(void) {
    uint32_t prev = 0;
    for (int i = 0; i < mark_n; i++) {
        Serial.printf("MEM %-14s free=%6u largest=%6u delta=%6d\n", marks[i].tag, (unsigned)marks[i].free,
                      (unsigned)marks[i].largest, i ? (int)prev - (int)marks[i].free : 0);
        prev = marks[i].free;
    }
    Serial.printf("MEM now           free=%6u largest=%6u min_ever=%u\n",
                  (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                  (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
                  (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL));
#if configUSE_TRACE_FACILITY
    const UBaseType_t n = uxTaskGetNumberOfTasks();
    TaskStatus_t* st = (TaskStatus_t*)malloc(sizeof(TaskStatus_t) * (n + 2));
    if (!st) { Serial.println("MEM tasks: no memory"); return; }
    const UBaseType_t got = uxTaskGetSystemState(st, n + 2, nullptr);
    uint32_t sum = 0;
    for (UBaseType_t i = 0; i < got; i++) {
        // pxStackBase is the low end; the TCB sits right after the stack on
        // this port, so the stack size is not in TaskStatus_t. Print the
        // free high-water mark; the configured size is in the source.
        Serial.printf("MEM task %-16s prio=%2u stack_free_min=%5u B\n", st[i].pcTaskName,
                      (unsigned)st[i].uxCurrentPriority, (unsigned)(st[i].usStackHighWaterMark * sizeof(StackType_t)));
        sum += st[i].usStackHighWaterMark * sizeof(StackType_t);
    }
    Serial.printf("MEM tasks=%u total unused stack=%u B\n", (unsigned)got, (unsigned)sum);
    free(st);
#endif
}
#endif
