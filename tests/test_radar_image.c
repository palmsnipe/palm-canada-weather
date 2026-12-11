#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

#include "radar_image.h"

/* Model the space left for images alongside TLS, its HTTP buffer and the app
   on a small Palm dynamic heap. Exercise the actual decoder and compositor. */
#define IMAGE_HEAP_BUDGET 65536UL
static size_t heapBudget = IMAGE_HEAP_BUDGET;
static size_t liveBytes;
static size_t pixelWrites;
static UInt8 canvas[94][154];
static IndexedColorType foreground;

void *MemPtrNew(UInt32 size)
{
    size_t *allocation;
    if (size > heapBudget - liveBytes) return NULL;
    allocation = malloc(sizeof(*allocation) + size);
    assert(allocation != NULL);
    *allocation = size;
    liveBytes += size;
    return allocation + 1;
}

void MemPtrFree(void *p)
{
    size_t *allocation = (size_t *)p - 1;
    liveBytes -= *allocation;
    free(allocation);
}

IndexedColorType WinRGBToIndex(const RGBColorType *colorP)
{
    return colorP->r;
}

IndexedColorType WinSetForeColor(IndexedColorType color)
{
    IndexedColorType previous = foreground;
    foreground = color;
    return previous;
}

void WinDrawPixel(Coord x, Coord y)
{
    assert(x >= 0 && x < 154 && y >= 0 && y < 94);
    pixelWrites++;
    canvas[y][x] = foreground;
}

void WinDrawLine(Coord x0, Coord y0, Coord x1, Coord y1)
{
    Coord x;
    assert(y0 == y1);
    for (x = x0; x <= x1; x++) WinDrawPixel(x, y0);
}

static UInt32 ReadFixture(const char *path, UInt8 *png, size_t capacity)
{
    FILE *file = fopen(path, "rb");
    size_t length;
    assert(file != NULL);
    length = fread(png, 1, capacity, file);
    assert(!ferror(file) && feof(file));
    fclose(file);
    return (UInt32)length;
}

static CanWeatherRadarImage *Decode(const char *path, UInt16 scale)
{
    UInt8 png[1024];
    UInt32 length = ReadFixture(path, png, sizeof(png));
    return CanWeatherDecodeRadarPng(png, length, scale);
}

static void TestLegacyCache(void)
{
    CanWeatherRadarImage *baseP = Decode("tests/fixtures/basemap.png", 1);
    CanWeatherRadarImage *frames[11];
    unsigned frame;
    assert(baseP != NULL);
    for (frame = 0; frame < 11; frame++) {
        CanWeatherRadarImage *overlayP = Decode(
            "tests/fixtures/radar-half.png", 2);
        CanWeatherRadarImage *compositeP;
        Coord width, height;
        unsigned x, y;
        assert(overlayP != NULL);
        compositeP = CanWeatherCompositeRadarImage(overlayP, baseP);
        if (compositeP != overlayP) CanWeatherDeleteRadarImage(overlayP);
        frames[frame] = compositeP;
        CanWeatherRadarImageExtent(compositeP, &width, &height);
        assert(width == 154 && height == 94);
        CanWeatherDrawRadarImage(baseP, 0, 0);
        CanWeatherDrawRadarImage(compositeP, 0, 0);
        if (frame != 0) {
            pixelWrites = 0;
            assert(CanWeatherDrawRadarDifference(baseP, frames[frame - 1],
                compositeP, 0, 0));
            assert(pixelWrites == 0);
        }
        for (y = 0; y < 94; y++)
            for (x = 0; x < 154; x++)
                assert(canvas[y][x] ==
                    (x >= 20 && x < 22 && y >= 20 && y < 22 ? 225 : 145));
    }
    /* One shared map and eleven half-resolution overlays leave room for TLS. */
    assert(liveBytes < 32768);
    for (frame = 0; frame < 11; frame++)
        CanWeatherDeleteRadarImage(frames[frame]);
    CanWeatherDeleteRadarImage(baseP);
    assert(liveBytes == 0);
}

static void TestFullResolutionComposite(void)
{
    CanWeatherRadarImage *baseP;
    CanWeatherRadarImage *overlayP;
    CanWeatherRadarImage *compositeP;
    heapBudget = 131072;
    baseP = Decode("tests/fixtures/basemap.png", 1);
    overlayP = Decode("tests/fixtures/radar-full.png", 1);
    assert(baseP != NULL && overlayP != NULL);
    compositeP = CanWeatherCompositeRadarImage(overlayP, baseP);
    assert(compositeP == overlayP);
    assert(!CanWeatherRadarImageIsTransparent(compositeP));
    CanWeatherDrawRadarImage(baseP, 0, 0);
    assert(CanWeatherDrawRadarDifference(NULL, baseP, compositeP, 0, 0));
    for (unsigned y = 0; y < 94; y++)
        for (unsigned x = 0; x < 154; x++)
            assert(canvas[y][x] == (x == 10 && y == 10 ? 225 : 145));
    assert(CanWeatherDrawRadarDifference(NULL, compositeP, baseP, 0, 0));
    assert(canvas[10][10] == 145);
    CanWeatherDrawRadarImage(compositeP, 0, 0);
    assert(canvas[0][0] == 145 && canvas[10][10] == 225);
    CanWeatherDeleteRadarImage(compositeP);
    CanWeatherDeleteRadarImage(baseP);
    assert(liveBytes == 0);
}

static void TestLegacyTransition(void)
{
    heapBudget = 131072;
    CanWeatherRadarImage *baseP = Decode("tests/fixtures/basemap.png", 1);
    CanWeatherRadarImage *mapP = Decode("tests/fixtures/radar-full.png", 1);
    CanWeatherRadarImage *beforeP = Decode("tests/fixtures/radar-half.png", 2);
    CanWeatherRadarImage *afterP = Decode("tests/fixtures/radar-half-next.png", 2);
    UInt8 before[sizeof(canvas)], after[sizeof(canvas)];
    assert(baseP && mapP && beforeP && afterP);
    /* The red detail at (10,10) covers only one quarter of a 2x2 block. */
    assert(CanWeatherCompositeRadarImage(mapP, baseP) == mapP);
    foreground = 41;
    CanWeatherDrawRadarImage(mapP, 0, 0);
    CanWeatherDrawRadarImage(beforeP, 0, 0);
    memcpy(before, canvas, sizeof(canvas));
    CanWeatherDrawRadarImage(mapP, 0, 0);
    CanWeatherDrawRadarImage(afterP, 0, 0);
    memcpy(after, canvas, sizeof(canvas));
    assert(canvas[10][10] == 150 && canvas[93][153] == 150);

    pixelWrites = 0;
    assert(!CanWeatherDrawRadarDifference(NULL, afterP, beforeP, 0, 0));
    assert(!CanWeatherDrawRadarDifference(afterP, afterP, beforeP, 0, 0));
    assert(!CanWeatherDrawRadarDifference(mapP, mapP, beforeP, 0, 0));
    assert(pixelWrites == 0);
    assert(CanWeatherDrawRadarDifference(mapP, afterP, beforeP, 0, 0));
    assert(pixelWrites == 5 * 4 && foreground == 41);
    assert(memcmp(canvas, before, sizeof(canvas)) == 0);
    assert(canvas[10][10] == 225 && canvas[10][11] == 145);
    pixelWrites = 0;
    assert(CanWeatherDrawRadarDifference(mapP, beforeP, afterP, 0, 0));
    assert(pixelWrites == 5 * 4 && foreground == 41);
    assert(memcmp(canvas, after, sizeof(canvas)) == 0);
    CanWeatherDeleteRadarImage(afterP);
    CanWeatherDeleteRadarImage(beforeP);
    CanWeatherDeleteRadarImage(mapP);
    CanWeatherDeleteRadarImage(baseP);
    assert(liveBytes == 0);
}

static void TestOversizeImage(void)
{
    UInt8 png[1024];
    UInt32 length = ReadFixture("tests/fixtures/radar-half.png", png, sizeof(png));
    CanWeatherRadarDecodeJob *jobP = NULL;
    CanWeatherRadarImage *imageP = NULL;
    /* 640x480 RGBA passes the per-axis limits but exceeds all eight inflate
       segments. Reject it before allocating strips or walking past the array. */
    png[18] = 2;
    png[19] = 128;
    png[22] = 1;
    png[23] = 224;
    heapBudget = 256 * 1024;
    assert(CanWeatherBeginRadarPngDecode(png, length, 1, &jobP));
    assert(CanWeatherStepRadarPngDecode(&jobP, 1, &imageP) ==
        canWeatherRadarDecodeFailed);
    assert(jobP == NULL && imageP == NULL && liveBytes == 0);
}

int main(void)
{
    TestLegacyCache();
    TestFullResolutionComposite();
    TestLegacyTransition();
    TestOversizeImage();
    puts("radar image tests passed (11 frames within 64 KiB image budget)");
    return 0;
}
