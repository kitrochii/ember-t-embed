// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    void (*write)(void *state, const void *bytes, size_t size);
    int (*poll)(void *state);
    uint32_t (*millis)(void);
    void (*sleep_ms)(uint32_t ms);
    void *state;
} JsHost;

typedef enum { JS_RUN_OK, JS_RUN_ERROR, JS_RUN_STOPPED, JS_RUN_NO_MEMORY } JsRun;

JsRun js_vm_run(const char *source, size_t size, const char *name, const JsHost *host);

#ifdef __cplusplus
}
#endif
