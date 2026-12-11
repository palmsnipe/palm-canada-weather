#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

#include "http_body.h"

/* Move the data on each resize and reject freeing or moving a locked chunk. */
struct TestHandle {
    UInt8 *bytes;
    UInt32 size;
    Boolean locked;
};

static UInt32 budget = 61440;
static unsigned handles;
static Boolean failLock;
static Boolean failResize;

MemHandle MemHandleNew(UInt32 size)
{
    MemHandle h;
    if (size > budget) return NULL;
    h = calloc(1, sizeof(*h));
    assert(h);
    h->bytes = malloc(size);
    assert(h->bytes);
    h->size = size;
    handles++;
    return h;
}

UInt32 MemHandleSize(MemHandle h)
{
    return h->size;
}

Err MemHandleResize(MemHandle h, UInt32 size)
{
    UInt8 *bytes;
    assert(!h->locked);
    if (failResize || size > budget) return 1;
    bytes = malloc(size);
    assert(bytes);
    memcpy(bytes, h->bytes, size < h->size ? size : h->size);
    free(h->bytes);
    h->bytes = bytes;
    h->size = size;
    return errNone;
}

void *MemHandleLock(MemHandle h)
{
    assert(!h->locked);
    if (failLock) return NULL;
    h->locked = true;
    return h->bytes;
}

Err MemHandleUnlock(MemHandle h)
{
    assert(h->locked);
    h->locked = false;
    return errNone;
}

Err MemHandleFree(MemHandle h)
{
    assert(!h->locked && handles);
    free(h->bytes);
    free(h);
    handles--;
    return errNone;
}

static void TestKnownLength(void)
{
    static const UInt8 png[] = {137, 80, 78, 71, 0, 1};
    CanWeatherHttpResult result = {0};
    budget = sizeof(png) + 1;
    assert(CanWeatherAppendBody(&result, 61440, sizeof(png), png, 2) == 0);
    assert(MemHandleSize(result.bodyH) == budget && !result.bodyH->locked);
    assert(CanWeatherAppendBody(&result, 61440, sizeof(png), png + 2, 4) == 0);
    assert(CanWeatherLockBody(&result) == 0);
    assert(result.bodyLength == sizeof(png));
    assert(memcmp(result.bodyP, png, sizeof(png)) == 0);
    assert(result.bodyP[result.bodyLength] == '\0');
    CanWeatherHttpFree(&result);
    assert(!handles && !result.bodyH && !result.bodyP && !result.bodyLength);
    assert(CanWeatherLockBody(&result) == 0 && result.bodyP[0] == '\0');
    CanWeatherHttpFree(&result);
}

static void TestUnknownLength(void)
{
    CanWeatherHttpResult result = {0};
    UInt8 bytes[61440];
    UInt32 offset;
    budget = sizeof(bytes);
    for (offset = 0; offset < budget; offset++) bytes[offset] = (UInt8)offset;
    for (offset = 0; offset < budget - 1; ) {
        UInt16 n = budget - 1 - offset > 737 ? 737 : (UInt16)(budget - 1 - offset);
        assert(CanWeatherAppendBody(&result, budget, 0, bytes + offset, n) == 0);
        if (offset == 0) assert(MemHandleSize(result.bodyH) == 1024);
        assert(!result.bodyH->locked && !result.bodyP);
        offset += n;
    }
    assert(CanWeatherAppendBody(&result, budget, 0, bytes, 1) ==
           canWeatherHttpTooLarge);
    assert(CanWeatherLockBody(&result) == 0);
    assert(result.bodyLength == budget - 1 && result.bodyP[budget - 1] == 0);
    assert(!memcmp(result.bodyP, bytes, budget - 1));
    CanWeatherHttpFree(&result);
    assert(!handles);
}

static void TestFailureAndRetry(void)
{
    CanWeatherHttpResult result = {0};
    UInt8 data[1024] = {42};
    budget = 1024;
    assert(CanWeatherAppendBody(&result, 61440, 0xffffffffUL, data, 1) ==
           canWeatherHttpTooLarge);
    assert(CanWeatherAppendBody(&result, 61440, 1024, data, 1) ==
           canWeatherHttpNoMemory);
    assert(!handles);
    assert(CanWeatherAppendBody(&result, 61440, 0, data, 245) == 0);
    assert(CanWeatherAppendBody(&result, 61440, 0, data, sizeof(data)) ==
           canWeatherHttpNoMemory);
    assert(result.bodyLength == 245);
    budget = 1270;
    assert(CanWeatherAppendBody(&result, 61440, 0, data, sizeof(data)) == 0);
    assert(result.bodyLength == 1269 && MemHandleSize(result.bodyH) == 1270);
    CanWeatherDiscardBody(&result);
    assert(!handles && !result.bodyLength);
    assert(CanWeatherAppendBody(&result, 61440, 0, data, 245) == 0);
    assert(CanWeatherLockBody(&result) == 0);
    assert(MemHandleSize(result.bodyH) == 246 && result.bodyP[0] == 42);
    CanWeatherHttpFree(&result);
    assert(CanWeatherAppendBody(&result, 61440, 0, data, 2) == 0);
    failResize = true;
    assert(CanWeatherLockBody(&result) == 0 && result.bodyP[2] == 0);
    failResize = false;
    CanWeatherHttpFree(&result);
    failLock = true;
    assert(CanWeatherAppendBody(&result, 61440, 0, data, 2) ==
           canWeatherHttpNoMemory);
    CanWeatherHttpFree(&result);
    assert(CanWeatherLockBody(&result) == canWeatherHttpNoMemory);
    CanWeatherHttpFree(&result);
    assert(!handles);
}

int main(void)
{
    TestKnownLength();
    TestUnknownLength();
    TestFailureAndRetry();
    puts("HTTP body allocation and cleanup tests passed");
    return 0;
}
