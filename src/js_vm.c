// SPDX-License-Identifier: AGPL-3.0-only
#include "js_vm.h"

#include <stdlib.h>
#include <sys/time.h>
#include <mquickjs.h>

// JS runs synchronously on the UI task and is never entered recursively.
static const JsHost *current_host;
static int stopped;

static int interrupt_run(JSContext *ctx, void *opaque)
{
    (void)ctx;
    (void)opaque;
    if (current_host->poll(current_host->state)) stopped = 1;
    return stopped;
}

static JSValue js_print(JSContext *ctx, JSValue *receiver, int argc, JSValue *argv)
{
    (void)receiver;
    for (int i = 0; i < argc; ++i) {
        if (interrupt_run(ctx, NULL)) return JS_ThrowTypeError(ctx, "Stopped");
        if (i) current_host->write(current_host->state, " ", 1);
        if (JS_IsString(ctx, argv[i])) {
            JSCStringBuf buffer;
            size_t length;
            const char *text = JS_ToCStringLen(ctx, &length, argv[i], &buffer);
            if (!text) return JS_EXCEPTION;
            current_host->write(current_host->state, text, length);
        } else {
            JS_PrintValueF(ctx, argv[i], 0);
        }
    }
    current_host->write(current_host->state, "\n", 1);
    return JS_UNDEFINED;
}

static JSValue js_date_now(JSContext *ctx, JSValue *receiver, int argc, JSValue *argv)
{
    struct timeval time;
    gettimeofday(&time, NULL);
    return JS_NewInt64(ctx, (int64_t)time.tv_sec * 1000 + time.tv_usec / 1000);
}

static JSValue js_performance_now(JSContext *ctx, JSValue *receiver, int argc, JSValue *argv)
{
    return JS_NewInt64(ctx, current_host->millis());
}

static JSValue amber_js_delay(JSContext *ctx, JSValue *receiver, int argc, JSValue *argv)
{
    int ms;
    if (JS_ToInt32(ctx, &ms, argv[0])) return JS_EXCEPTION;
    if (ms < 0 || ms > 5000) return JS_ThrowTypeError(ctx, "delay must be 0..5000 ms");
    const uint32_t start = current_host->millis();
    while (current_host->millis() - start < (uint32_t)ms) {
        if (interrupt_run(ctx, NULL)) return JS_ThrowTypeError(ctx, "Stopped");
        current_host->sleep_ms(2);
    }
    return JS_UNDEFINED;
}

#include "amber_js_stdlib.h"

JsRun js_vm_run(const char *source, size_t size, const char *name, const JsHost *host)
{
    const size_t heap_size = 64 * 1024;
    void *heap = malloc(heap_size);
    if (!heap) return JS_RUN_NO_MEMORY;
    JSContext *ctx = JS_NewContext(heap, heap_size, &js_stdlib);
    if (!ctx) {
        free(heap);
        return JS_RUN_NO_MEMORY;
    }
    current_host = host;
    stopped = 0;
    JS_SetContextOpaque(ctx, host->state);
    JS_SetLogFunc(ctx, host->write);
    JS_SetInterruptHandler(ctx, interrupt_run);
    JSValue result = JS_Eval(ctx, source, size, name, 0);
    JsRun status = JS_RUN_OK;
    if (stopped) {
        status = JS_RUN_STOPPED;
    } else if (JS_IsException(result)) {
        JS_PrintValueF(ctx, JS_GetException(ctx), JS_DUMP_LONG);
        host->write(host->state, "\n", 1);
        status = JS_RUN_ERROR;
    }
    JS_FreeContext(ctx);
    free(heap);
    current_host = NULL;
    return status;
}
