#include <PalmOS.h>

#include "radar_image.h"
#include "third_party/puff/puff.h"

#define RADAR_PALETTE_SIZE 16
#define RADAR_STRIP_HEIGHT 32
#define RADAR_MAX_STRIPS 16
#define RADAR_INFLATE_SEGMENT_SIZE 32760UL
#define RADAR_MAX_INFLATE_SEGMENTS 8
#define RADAR_COLOR_CACHE_SIZE 256
#define RADAR_MAX_PNG_WIDTH 640
#define RADAR_MAX_PNG_HEIGHT 480
#define RADAR_MAX_INFLATED_BYTES \
    (RADAR_MAX_INFLATE_SEGMENTS * RADAR_INFLATE_SEGMENT_SIZE)

struct CanWeatherRadarImage {
    UInt8 *strips[RADAR_MAX_STRIPS];
    UInt16 stripRowBytes[RADAR_MAX_STRIPS];
    UInt8 paletteIndexes[RADAR_PALETTE_SIZE];
    UInt16 stripCount;
    UInt16 width;
    UInt16 height;
    UInt16 drawScale;
    Boolean transparent;
};

typedef struct PngDecodeContext {
    CanWeatherRadarImage *imageP;
    UInt8 *filteredP;
    UInt8 *currentP;
    UInt8 *previousP;
    UInt32 rowSize;
    UInt16 width;
    UInt16 height;
    UInt16 row;
    UInt16 bytesPerPixel;
    UInt32 *colorKeysP;
    UInt8 *colorValuesP;
} PngDecodeContext;

enum {
    radarDecodePrepare = 0,
    radarDecodeInflate,
    radarDecodeRows
};

struct CanWeatherRadarDecodeJob {
    PngDecodeContext context;
    const UInt8 *dataP;
    UInt32 length;
    UInt16 drawScale;
    UInt16 state;
    UInt8 *compressedP;
    UInt8 *inflatedP;
    UInt8 *inflatedSegments[RADAR_MAX_INFLATE_SEGMENTS];
    UInt8 *filteredRowP;
    UInt8 *decodedRows[2];
    UInt32 compressedLength;
    UInt32 expectedInflatedLength;
    UInt16 inflateSegmentCount;
    Boolean ownsCompressed;
    Boolean segmentedInflate;
};

static const UInt8 kRadarColors[RADAR_PALETTE_SIZE][3] = {
    {255, 255, 255}, {220, 235, 255}, {150, 210, 255}, {0, 153, 255},
    {0, 75, 215}, {0, 150, 0}, {0, 215, 0}, {150, 225, 0},
    {255, 255, 0}, {255, 190, 0}, {255, 105, 0}, {225, 0, 0},
    {145, 0, 0}, {205, 0, 205}, {145, 145, 145}, {0, 0, 0}
};

static UInt32 ReadBigEndian32(const UInt8 *dataP)
{
    return ((UInt32)dataP[0] << 24) | ((UInt32)dataP[1] << 16) |
        ((UInt32)dataP[2] << 8) | dataP[3];
}

static UInt8 Paeth(UInt8 left, UInt8 above, UInt8 upperLeft)
{
    Int16 prediction = (Int16)left + above - upperLeft;
    Int16 leftDistance = prediction - left;
    Int16 aboveDistance = prediction - above;
    Int16 diagonalDistance = prediction - upperLeft;
    if (leftDistance < 0) leftDistance = -leftDistance;
    if (aboveDistance < 0) aboveDistance = -aboveDistance;
    if (diagonalDistance < 0) diagonalDistance = -diagonalDistance;
    if (leftDistance <= aboveDistance && leftDistance <= diagonalDistance)
        return left;
    return aboveDistance <= diagonalDistance ? above : upperLeft;
}

static UInt8 NearestRadarColor(PngDecodeContext *contextP, UInt8 red,
                               UInt8 green, UInt8 blue)
{
    UInt32 key = ((UInt32)red << 16) | ((UInt32)green << 8) | blue;
    UInt16 slot = (UInt16)(red ^ ((UInt16)green << 2) ^ blue) &
        (RADAR_COLOR_CACHE_SIZE - 1);
    UInt16 index;
    UInt8 best = 0;
    UInt32 bestDistance = 0xffffffffUL;
    if (contextP->colorKeysP[slot] == key)
        return contextP->colorValuesP[slot];
    for (index = 0; index < RADAR_PALETTE_SIZE; index++) {
        Int16 redDifference = (Int16)red - kRadarColors[index][0];
        Int16 greenDifference = (Int16)green - kRadarColors[index][1];
        Int16 blueDifference = (Int16)blue - kRadarColors[index][2];
        UInt32 distance = (UInt32)((Int32)redDifference * redDifference) +
            (UInt32)((Int32)greenDifference * greenDifference) +
            (UInt32)((Int32)blueDifference * blueDifference);
        if (distance < bestDistance) {
            bestDistance = distance;
            best = (UInt8)index;
        }
    }
    contextP->colorKeysP[slot] = key;
    contextP->colorValuesP[slot] = best;
    return best;
}

static Boolean UnfilterRow(PngDecodeContext *contextP)
{
    UInt8 filter = contextP->filteredP[0];
    const UInt8 *encodedP = contextP->filteredP + 1;
    const UInt8 *aboveP = contextP->previousP;
    UInt8 *rowP = contextP->currentP;
    UInt16 pixelBytes = contextP->bytesPerPixel;
    UInt16 count = (UInt16)(contextP->rowSize - 1);
    UInt16 index;
    if (filter > 4) return false;
    if (aboveP == 0) {
        if (filter == 2) filter = 0;
        if (filter == 4) filter = 1;
    }
    if (filter == 0) {
        if (rowP != encodedP) MemMove(rowP, encodedP, count);
    } else if (filter == 1) {
        if (rowP != encodedP) MemMove(rowP, encodedP, pixelBytes);
        for (index = pixelBytes; index < count; index++)
            rowP[index] = (UInt8)(encodedP[index] + rowP[index - pixelBytes]);
    } else if (filter == 2) {
        for (index = 0; index < count; index++)
            rowP[index] = (UInt8)(encodedP[index] + aboveP[index]);
    } else if (filter == 3 && aboveP == 0) {
        if (rowP != encodedP) MemMove(rowP, encodedP, pixelBytes);
        for (index = pixelBytes; index < count; index++)
            rowP[index] = (UInt8)(encodedP[index] + rowP[index - pixelBytes] / 2);
    } else if (filter == 3) {
        for (index = 0; index < pixelBytes; index++)
            rowP[index] = (UInt8)(encodedP[index] + aboveP[index] / 2);
        for (; index < count; index++)
            rowP[index] = (UInt8)(encodedP[index] +
                ((UInt16)rowP[index - pixelBytes] + aboveP[index]) / 2);
    } else {
        for (index = 0; index < pixelBytes; index++)
            rowP[index] = (UInt8)(encodedP[index] + aboveP[index]);
        for (; index < count; index++)
            rowP[index] = (UInt8)(encodedP[index] + Paeth(
                rowP[index - pixelBytes], aboveP[index], aboveP[index - pixelBytes]));
    }
    return true;
}

static Boolean FinishRow(PngDecodeContext *contextP)
{
    UInt16 x;
    UInt8 *bitmapRowP;
    const UInt8 *pixelP = contextP->currentP;
    UInt16 stripIndex;
    UInt16 stripRow;
    if (!UnfilterRow(contextP)) return false;
    stripIndex = contextP->row / RADAR_STRIP_HEIGHT;
    stripRow = contextP->row % RADAR_STRIP_HEIGHT;
    bitmapRowP = contextP->imageP->strips[stripIndex] +
        (UInt32)stripRow * contextP->imageP->stripRowBytes[stripIndex];
    for (x = 0; x < contextP->width; x++, pixelP += contextP->bytesPerPixel) {
        UInt8 color = contextP->bytesPerPixel == 4 && pixelP[3] < 128 ? 0 :
            NearestRadarColor(contextP, pixelP[0], pixelP[1], pixelP[2]);
        if ((x & 1) == 0) bitmapRowP[x >> 1] = (UInt8)(color << 4);
        else bitmapRowP[x >> 1] |= color;
    }
    contextP->row++;
    return true;
}

static void InitializePalette(CanWeatherRadarImage *imageP)
{
    UInt16 index;
    for (index = 0; index < RADAR_PALETTE_SIZE; index++) {
        RGBColorType color;
        color.index = 0;
        color.r = kRadarColors[index][0];
        color.g = kRadarColors[index][1];
        color.b = kRadarColors[index][2];
        imageP->paletteIndexes[index] = WinRGBToIndex(&color);
    }
}

void CanWeatherDeleteRadarImage(CanWeatherRadarImage *imageP)
{
    UInt16 index;
    if (imageP == 0) return;
    for (index = 0; index < imageP->stripCount; index++)
        if (imageP->strips[index] != 0) MemPtrFree(imageP->strips[index]);
    MemPtrFree(imageP);
}

void CanWeatherConstrainRadarDimensions(Coord *widthP, Coord *heightP)
{
    UInt16 scalePercent = 100;
    Coord width;
    Coord height;
    if (widthP == 0 || heightP == 0 || *widthP <= 0 || *heightP <= 0)
        return;
    width = *widthP;
    height = *heightP;
    while (((1UL + (UInt32)width * 4UL) * height >
                RADAR_MAX_INFLATED_BYTES ||
            width > RADAR_MAX_PNG_WIDTH ||
            height > RADAR_MAX_PNG_HEIGHT) &&
           scalePercent > 1) {
        scalePercent--;
        width = (Coord)(((UInt32)*widthP * scalePercent) / 100);
        height = (Coord)(((UInt32)*heightP * scalePercent) / 100);
    }
    if (width == 0) width = 1;
    if (height == 0) height = 1;
    *widthP = width;
    *heightP = height;
}

void CanWeatherRadarImageExtent(const CanWeatherRadarImage *imageP,
                                Coord *widthP, Coord *heightP)
{
    if (widthP != 0)
        *widthP = imageP == 0 ? 0 :
            (Coord)(imageP->width * imageP->drawScale);
    if (heightP != 0)
        *heightP = imageP == 0 ? 0 :
            (Coord)(imageP->height * imageP->drawScale);
}

static const UInt8 *ImageRow(const CanWeatherRadarImage *imageP, UInt16 y)
{
    UInt16 strip = y / RADAR_STRIP_HEIGHT;
    return imageP->strips[strip] +
        (UInt16)(y % RADAR_STRIP_HEIGHT) * imageP->stripRowBytes[strip];
}

static inline UInt8 PackedPixel(const UInt8 *rowP, UInt16 x)
{
    return (x & 1) ? rowP[x >> 1] & 0x0f : rowP[x >> 1] >> 4;
}

typedef struct RadarCanvas {
    Coord x;
    Coord y;
    IndexedColorType color;
} RadarCanvas;

static void DrawRun(RadarCanvas *canvasP, const CanWeatherRadarImage *imageP,
                    UInt16 row, UInt16 start, UInt16 end, UInt8 color)
{
    Coord x = canvasP->x;
    Coord y = canvasP->y;
    if (canvasP->color != imageP->paletteIndexes[color]) {
        canvasP->color = imageP->paletteIndexes[color];
        WinSetForeColor(canvasP->color);
    }
    if (imageP->drawScale == 2) {
        WinDrawLine(x + start * 2, y + row * 2,
            x + end * 2 - 1, y + row * 2);
        WinDrawLine(x + start * 2, y + row * 2 + 1,
            x + end * 2 - 1, y + row * 2 + 1);
    } else if (end == start + 1)
        WinDrawPixel(x + start, y + row);
    else
        WinDrawLine(x + start, y + row, x + end - 1, y + row);
}

static void DrawRowRange(RadarCanvas *canvasP,
                         const CanWeatherRadarImage *imageP,
                         UInt16 row, UInt16 column, UInt16 end)
{
    const UInt8 *rowP = ImageRow(imageP, row);
    while (column < end) {
        UInt8 color = PackedPixel(rowP, column);
        UInt16 runEnd = column + 1;
        while (runEnd < end && PackedPixel(rowP, runEnd) == color)
            runEnd++;
        if (!imageP->transparent || color != 0)
            DrawRun(canvasP, imageP, row, column, runEnd, color);
        column = runEnd;
    }
}

void CanWeatherDrawRadarImage(const CanWeatherRadarImage *imageP,
                              Coord x, Coord y)
{
    UInt16 row;
    IndexedColorType oldColor = WinSetForeColor(0);
    RadarCanvas canvas = { x, y, 0 };
    for (row = 0; row < imageP->height; row++)
        DrawRowRange(&canvas, imageP, row, 0, imageP->width);
    WinSetForeColor(oldColor);
}

CanWeatherRadarImage *CanWeatherCompositeRadarImage(
    CanWeatherRadarImage *imageP, const CanWeatherRadarImage *baseMapP)
{
    UInt16 row;
    if (imageP == 0 || baseMapP == 0) return imageP;
    if (imageP->width == baseMapP->width &&
        imageP->height == baseMapP->height &&
        imageP->drawScale == baseMapP->drawScale) {
        for (row = 0; row < imageP->height; row++) {
            UInt16 stripIndex = row / RADAR_STRIP_HEIGHT;
            UInt16 stripRow = row % RADAR_STRIP_HEIGHT;
            UInt16 byteIndex;
            UInt16 rowBytes = imageP->stripRowBytes[stripIndex];
            UInt8 *targetP = imageP->strips[stripIndex] +
                (UInt32)stripRow * rowBytes;
            const UInt8 *baseP = baseMapP->strips[stripIndex] +
                (UInt32)stripRow * baseMapP->stripRowBytes[stripIndex];
            for (byteIndex = 0; byteIndex < rowBytes; byteIndex++) {
                UInt8 target = targetP[byteIndex];
                UInt8 base = baseP[byteIndex];
                if ((target & 0xf0) == 0) target |= base & 0xf0;
                if ((target & 0x0f) == 0) target |= base & 0x0f;
                targetP[byteIndex] = target;
            }
        }
        imageP->transparent = false;
        return imageP;
    }
    /* Legacy devices retain half-resolution precipitation overlays. Share the
       full-resolution basemap instead of cloning it into every cached frame:
       eleven expanded frames consume about 60 KiB more heap on an m515,
       leaving too little workspace for subsequent TLS handshakes. The radar
       view already draws the shared map behind transparent overlays. */
    return imageP;
}

Boolean CanWeatherRadarImageIsTransparent(
    const CanWeatherRadarImage *imageP)
{
    return imageP != 0 && imageP->transparent;
}

Boolean CanWeatherDrawRadarDifference(
    const CanWeatherRadarImage *baseMapP,
    const CanWeatherRadarImage *previousP,
    const CanWeatherRadarImage *imageP, Coord x, Coord y)
{
    UInt16 row;
    UInt16 rowBytes;
    IndexedColorType oldColor;
    RadarCanvas canvas = { x, y, 0 };
    if (previousP == 0 || imageP == 0 || previousP == imageP ||
        previousP->width != imageP->width ||
        previousP->height != imageP->height ||
        previousP->drawScale != imageP->drawScale ||
        previousP->transparent != imageP->transparent)
        return false;
    if (imageP->transparent) {
        /* Legacy frames share an opaque map. The last row of an odd-height
           map is outside the overlay and never changes. */
        if (imageP->drawScale != 2 || baseMapP == 0 ||
            baseMapP->transparent || baseMapP->drawScale != 1 ||
            baseMapP->width != imageP->width * 2 ||
            baseMapP->height / 2 != imageP->height) return false;
    } else if (imageP->drawScale != 1) return false;
    oldColor = WinSetForeColor(0);
    rowBytes = (imageP->width + 1) / 2;
    for (row = 0; row < imageP->height; row++) {
        const UInt8 *rowP = ImageRow(imageP, row);
        const UInt8 *previousRowP = ImageRow(previousP, row);
        UInt16 column = 0;
        if (MemCmp(rowP, previousRowP, rowBytes) == 0) continue;
        while (column < imageP->width) {
            UInt8 color = PackedPixel(rowP, column);
            if (color == PackedPixel(previousRowP, column)) {
                column++;
                continue;
            }
            {
                UInt16 runEnd = column + 1;
                while (runEnd < imageP->width &&
                    PackedPixel(rowP, runEnd) == color &&
                    PackedPixel(previousRowP, runEnd) != color)
                    runEnd++;
                if (imageP->transparent && color == 0) {
                    /* Rain cleared here. Restore the underlying pixels at
                       full resolution without expanding the cached frame. */
                    DrawRowRange(&canvas, baseMapP, row * 2,
                        column * 2, runEnd * 2);
                    DrawRowRange(&canvas, baseMapP, row * 2 + 1,
                        column * 2, runEnd * 2);
                } else
                    DrawRun(&canvas, imageP, row, column, runEnd, color);
                column = runEnd;
            }
        }
    }
    WinSetForeColor(oldColor);
    return true;
}

static void DeleteDecodeJob(CanWeatherRadarDecodeJob *jobP)
{
    UInt16 index;
    if (jobP == 0) return;
    CanWeatherDeleteRadarImage(jobP->context.imageP);
    if (jobP->context.colorKeysP != 0)
        MemPtrFree(jobP->context.colorKeysP);
    if (jobP->context.colorValuesP != 0)
        MemPtrFree(jobP->context.colorValuesP);
    if (jobP->inflatedP != 0) MemPtrFree(jobP->inflatedP);
    if (jobP->filteredRowP != 0) MemPtrFree(jobP->filteredRowP);
    if (jobP->decodedRows[0] != 0) MemPtrFree(jobP->decodedRows[0]);
    if (jobP->decodedRows[1] != 0) MemPtrFree(jobP->decodedRows[1]);
    for (index = 0; index < jobP->inflateSegmentCount; index++)
        if (jobP->inflatedSegments[index] != 0)
            MemPtrFree(jobP->inflatedSegments[index]);
    if (jobP->ownsCompressed && jobP->compressedP != 0)
        MemPtrFree(jobP->compressedP);
    MemPtrFree(jobP);
}

static Boolean PrepareDecodeJob(CanWeatherRadarDecodeJob *jobP)
{
    static const UInt8 signature[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    const UInt8 *singleIdatP = 0;
    UInt32 offset = 8;
    UInt32 copied = 0;
    UInt32 width = 0;
    UInt32 height = 0;
    UInt16 bytesPerPixel = 0;
    UInt16 idatCount = 0;
    UInt16 stripIndex;
    UInt16 cacheIndex;
    Boolean validHeader = false;
    PngDecodeContext *contextP = &jobP->context;
    if (jobP->length < 33 ||
        MemCmp(jobP->dataP, signature, sizeof(signature)) != 0)
        return false;
    while (offset + 12 <= jobP->length) {
        UInt32 chunkLength = ReadBigEndian32(jobP->dataP + offset);
        const UInt8 *typeP = jobP->dataP + offset + 4;
        if (chunkLength > jobP->length - offset - 12) return false;
        if (MemCmp(typeP, "IHDR", 4) == 0) {
            const UInt8 *headerP = jobP->dataP + offset + 8;
            if (chunkLength != 13) return false;
            width = ReadBigEndian32(headerP);
            height = ReadBigEndian32(headerP + 4);
            if (width == 0 || height == 0 ||
                width > RADAR_MAX_PNG_WIDTH ||
                height > RADAR_MAX_PNG_HEIGHT ||
                headerP[8] != 8 ||
                (headerP[9] != 2 && headerP[9] != 6) ||
                headerP[10] != 0 || headerP[11] != 0 ||
                headerP[12] != 0) return false;
            bytesPerPixel = headerP[9] == 6 ? 4 : 3;
            validHeader = true;
        } else if (MemCmp(typeP, "IDAT", 4) == 0) {
            if (jobP->compressedLength >
                0xffffffffUL - chunkLength) return false;
            jobP->compressedLength += chunkLength;
            singleIdatP = jobP->dataP + offset + 8;
            idatCount++;
        }
        offset += chunkLength + 12;
    }
    if (!validHeader || jobP->compressedLength <= 6 || idatCount == 0)
        return false;
    contextP->rowSize = 1UL + width * bytesPerPixel;
    jobP->expectedInflatedLength = contextP->rowSize * height;
    /* Never publish a segment count larger than the cleanup array. */
    if (jobP->expectedInflatedLength > RADAR_MAX_INFLATED_BYTES)
        return false;
    if (idatCount == 1)
        jobP->compressedP = (UInt8 *)singleIdatP;
    else {
        jobP->compressedP = (UInt8 *)MemPtrNew(jobP->compressedLength);
        if (jobP->compressedP == 0) return false;
        jobP->ownsCompressed = true;
        offset = 8;
        while (offset + 12 <= jobP->length) {
            UInt32 chunkLength = ReadBigEndian32(jobP->dataP + offset);
            if (MemCmp(jobP->dataP + offset + 4, "IDAT", 4) == 0) {
                MemMove(jobP->compressedP + copied,
                    jobP->dataP + offset + 8, chunkLength);
                copied += chunkLength;
            }
            offset += chunkLength + 12;
        }
    }
    contextP->width = (UInt16)width;
    contextP->height = (UInt16)height;
    contextP->bytesPerPixel = bytesPerPixel;
    contextP->colorKeysP = (UInt32 *)MemPtrNew(
        RADAR_COLOR_CACHE_SIZE * sizeof(UInt32));
    contextP->colorValuesP = (UInt8 *)MemPtrNew(RADAR_COLOR_CACHE_SIZE);
    if (contextP->colorKeysP == 0 || contextP->colorValuesP == 0)
        return false;
    for (cacheIndex = 0; cacheIndex < RADAR_COLOR_CACHE_SIZE; cacheIndex++)
        contextP->colorKeysP[cacheIndex] = 0xffffffffUL;
    contextP->imageP = (CanWeatherRadarImage *)MemPtrNew(
        sizeof(*contextP->imageP));
    if (contextP->imageP == 0) return false;
    MemSet(contextP->imageP, sizeof(*contextP->imageP), 0);
    contextP->imageP->width = (UInt16)width;
    contextP->imageP->height = (UInt16)height;
    contextP->imageP->drawScale = jobP->drawScale;
    contextP->imageP->transparent = bytesPerPixel == 4;
    InitializePalette(contextP->imageP);
    contextP->imageP->stripCount = (UInt16)((height +
        RADAR_STRIP_HEIGHT - 1) / RADAR_STRIP_HEIGHT);
    if (contextP->imageP->stripCount > RADAR_MAX_STRIPS) return false;
    for (stripIndex = 0;
         stripIndex < contextP->imageP->stripCount; stripIndex++) {
        UInt16 stripHeight = RADAR_STRIP_HEIGHT;
        if ((UInt32)(stripIndex + 1) * RADAR_STRIP_HEIGHT > height)
            stripHeight = (UInt16)(height -
                (UInt32)stripIndex * RADAR_STRIP_HEIGHT);
        contextP->imageP->stripRowBytes[stripIndex] =
            (UInt16)((width + 1) / 2);
        contextP->imageP->strips[stripIndex] = (UInt8 *)MemPtrNew(
            (UInt32)contextP->imageP->stripRowBytes[stripIndex] *
            stripHeight);
        if (contextP->imageP->strips[stripIndex] == 0) return false;
    }
    if (jobP->expectedInflatedLength <= 61440UL)
        jobP->inflatedP = (UInt8 *)MemPtrNew(
            jobP->expectedInflatedLength);
    else {
        UInt16 segmentIndex;
        jobP->segmentedInflate = true;
        jobP->inflateSegmentCount = (UInt16)(
            (jobP->expectedInflatedLength + RADAR_INFLATE_SEGMENT_SIZE - 1) /
            RADAR_INFLATE_SEGMENT_SIZE);
        for (segmentIndex = 0;
             segmentIndex < jobP->inflateSegmentCount; segmentIndex++) {
            UInt32 segmentLength = RADAR_INFLATE_SEGMENT_SIZE;
            UInt32 segmentOffset =
                (UInt32)segmentIndex * RADAR_INFLATE_SEGMENT_SIZE;
            if (segmentLength > jobP->expectedInflatedLength - segmentOffset)
                segmentLength =
                    jobP->expectedInflatedLength - segmentOffset;
            jobP->inflatedSegments[segmentIndex] =
                (UInt8 *)MemPtrNew(segmentLength);
            if (jobP->inflatedSegments[segmentIndex] == 0) return false;
        }
        jobP->filteredRowP = (UInt8 *)MemPtrNew(contextP->rowSize);
        jobP->decodedRows[0] = (UInt8 *)MemPtrNew(contextP->rowSize - 1);
        jobP->decodedRows[1] = (UInt8 *)MemPtrNew(contextP->rowSize - 1);
    }
    return (jobP->segmentedInflate && jobP->filteredRowP != 0 &&
            jobP->decodedRows[0] != 0 && jobP->decodedRows[1] != 0) ||
        (!jobP->segmentedInflate && jobP->inflatedP != 0);
}

static Boolean InflateDecodeJob(CanWeatherRadarDecodeJob *jobP)
{
    unsigned long inputLength = jobP->compressedLength - 6;
    unsigned long inflatedLength = jobP->expectedInflatedLength;
    int status;
    if (jobP->segmentedInflate)
        status = puff_segments(jobP->inflatedSegments,
            RADAR_INFLATE_SEGMENT_SIZE, &inflatedLength,
            jobP->compressedP + 2, &inputLength);
    else
        status = puff(jobP->inflatedP, &inflatedLength,
            jobP->compressedP + 2, &inputLength);
    return status == 0 &&
        inflatedLength == jobP->expectedInflatedLength;
}

static Boolean DecodeRows(CanWeatherRadarDecodeJob *jobP,
                          UInt16 rowBudget)
{
    PngDecodeContext *contextP = &jobP->context;
    while (rowBudget-- != 0 && contextP->row < contextP->height) {
        if (!jobP->segmentedInflate) {
            contextP->filteredP = jobP->inflatedP +
                (UInt32)contextP->row * contextP->rowSize;
            contextP->currentP = contextP->filteredP + 1;
            contextP->previousP = contextP->row == 0 ? 0 :
                contextP->filteredP - contextP->rowSize + 1;
        } else {
            UInt32 rowOffset = (UInt32)contextP->row * contextP->rowSize;
            UInt16 segment = (UInt16)(rowOffset / RADAR_INFLATE_SEGMENT_SIZE);
            UInt16 offset = (UInt16)(rowOffset % RADAR_INFLATE_SEGMENT_SIZE);
            UInt16 firstLength = (UInt16)(RADAR_INFLATE_SEGMENT_SIZE - offset);
            UInt16 rowBuffer = contextP->row & 1;
            if (firstLength > contextP->rowSize)
                firstLength = (UInt16)contextP->rowSize;
            MemMove(jobP->filteredRowP, jobP->inflatedSegments[segment] + offset,
                    firstLength);
            if (firstLength < contextP->rowSize)
                MemMove(jobP->filteredRowP + firstLength,
                    jobP->inflatedSegments[segment + 1],
                    contextP->rowSize - firstLength);
            contextP->filteredP = jobP->filteredRowP;
            contextP->currentP = jobP->decodedRows[rowBuffer];
            contextP->previousP = contextP->row == 0 ? 0 :
                jobP->decodedRows[rowBuffer ^ 1];
        }
        if (!FinishRow(contextP)) return false;
    }
    return true;
}

Boolean CanWeatherBeginRadarPngDecode(const UInt8 *dataP, UInt32 length,
    UInt16 drawScale, CanWeatherRadarDecodeJob **jobPP)
{
    CanWeatherRadarDecodeJob *jobP;
    if (jobPP == 0 || dataP == 0 || length == 0) return false;
    *jobPP = 0;
    jobP = (CanWeatherRadarDecodeJob *)MemPtrNew(sizeof(*jobP));
    if (jobP == 0) return false;
    MemSet(jobP, sizeof(*jobP), 0);
    jobP->dataP = dataP;
    jobP->length = length;
    jobP->drawScale = drawScale;
    jobP->state = radarDecodePrepare;
    *jobPP = jobP;
    return true;
}

UInt16 CanWeatherStepRadarPngDecode(CanWeatherRadarDecodeJob **jobPP,
    UInt16 rowBudget, CanWeatherRadarImage **imagePP)
{
    CanWeatherRadarDecodeJob *jobP;
    if (imagePP != 0) *imagePP = 0;
    if (jobPP == 0 || *jobPP == 0 || imagePP == 0)
        return canWeatherRadarDecodeFailed;
    jobP = *jobPP;
    if (jobP->state == radarDecodePrepare) {
        if (!PrepareDecodeJob(jobP)) goto failed;
        jobP->state = radarDecodeInflate;
        return canWeatherRadarDecodeRunning;
    }
    if (jobP->state == radarDecodeInflate) {
        if (!InflateDecodeJob(jobP)) goto failed;
        jobP->state = radarDecodeRows;
        return canWeatherRadarDecodeRunning;
    }
    if (rowBudget == 0) rowBudget = 1;
    if (!DecodeRows(jobP, rowBudget)) goto failed;
    if (jobP->context.row < jobP->context.height)
        return canWeatherRadarDecodeRunning;
    *imagePP = jobP->context.imageP;
    jobP->context.imageP = 0;
    DeleteDecodeJob(jobP);
    *jobPP = 0;
    return canWeatherRadarDecodeFinished;

failed:
    DeleteDecodeJob(jobP);
    *jobPP = 0;
    return canWeatherRadarDecodeFailed;
}

void CanWeatherCancelRadarPngDecode(CanWeatherRadarDecodeJob **jobPP)
{
    if (jobPP == 0 || *jobPP == 0) return;
    DeleteDecodeJob(*jobPP);
    *jobPP = 0;
}

CanWeatherRadarImage *CanWeatherDecodeRadarPng(const UInt8 *dataP,
    UInt32 length, UInt16 drawScale)
{
    CanWeatherRadarDecodeJob *jobP = 0;
    CanWeatherRadarImage *imageP = 0;
    UInt16 status;
    if (!CanWeatherBeginRadarPngDecode(dataP, length, drawScale, &jobP))
        return 0;
    do {
        status = CanWeatherStepRadarPngDecode(&jobP, 0xffff, &imageP);
    } while (status == canWeatherRadarDecodeRunning);
    return status == canWeatherRadarDecodeFinished ? imageP : 0;
}
