#include "canweather_parser.h"

#include <stddef.h>
#include <string.h>

typedef struct Span {
    const char *begin;
    const char *end;
} Span;

static const char *Find(Span span, const char *needle)
{
    size_t length = strlen(needle);
    const char *cursor;
    if (length == 0) return span.begin;
    for (cursor = span.begin; cursor + length <= span.end; cursor++)
        if (memcmp(cursor, needle, length) == 0) return cursor;
    return 0;
}

static const char *SkipSpace(const char *cursor, const char *end)
{
    while (cursor < end && (*cursor == ' ' || *cursor == '\n' ||
           *cursor == '\r' || *cursor == '\t')) cursor++;
    return cursor;
}

static int CompositeAt(const char *cursor, const char *end, char open,
                       char close, Span *valueP)
{
    int depth = 0;
    int inString = 0;
    int escaped = 0;
    cursor = SkipSpace(cursor, end);
    if (cursor == end || *cursor != open) return 0;
    valueP->begin = cursor;
    for (; cursor < end; cursor++) {
        char ch = *cursor;
        if (inString) {
            if (escaped) escaped = 0;
            else if (ch == '\\') escaped = 1;
            else if (ch == '"') inString = 0;
        } else if (ch == '"') inString = 1;
        else if (ch == open) depth++;
        else if (ch == close && --depth == 0) {
            valueP->end = cursor + 1;
            return 1;
        }
    }
    return 0;
}

static int CompositeAfterKey(Span parent, const char *key, char open,
                             char close, Span *valueP)
{
    const char *keyP = Find(parent, key);
    const char *cursor;
    if (keyP == 0) return 0;
    cursor = keyP + strlen(key);
    while (cursor < parent.end && *cursor != ':') cursor++;
    if (cursor == parent.end) return 0;
    cursor = SkipSpace(cursor + 1, parent.end);
    return CompositeAt(cursor, parent.end, open, close, valueP);
}

static int Object(Span parent, const char *key, Span *valueP)
{
    return CompositeAfterKey(parent, key, '{', '}', valueP);
}

static int Array(Span parent, const char *key, Span *valueP)
{
    return CompositeAfterKey(parent, key, '[', ']', valueP);
}

static int ValueAfterKey(Span parent, const char *key, const char **valueP)
{
    const char *keyP = Find(parent, key);
    const char *cursor;
    if (keyP == 0) return 0;
    cursor = keyP + strlen(key);
    while (cursor < parent.end && *cursor != ':') cursor++;
    if (cursor == parent.end) return 0;
    *valueP = SkipSpace(cursor + 1, parent.end);
    return *valueP < parent.end;
}

static int ReadInt(Span parent, const char *key, int scale, short *valueP)
{
    const char *cursor;
    long whole = 0;
    long fraction = 0;
    int negative = 0;
    if (!ValueAfterKey(parent, key, &cursor)) return 0;
    if (*cursor == '-') { negative = 1; cursor++; }
    if (cursor >= parent.end || *cursor < '0' || *cursor > '9') return 0;
    while (cursor < parent.end && *cursor >= '0' && *cursor <= '9')
        whole = whole * 10 + (*cursor++ - '0');
    if (scale == 10 && cursor < parent.end && *cursor == '.') {
        cursor++;
        if (cursor < parent.end && *cursor >= '0' && *cursor <= '9')
            fraction = *cursor - '0';
    }
    whole = whole * scale + fraction;
    *valueP = (short)(negative ? -whole : whole);
    return 1;
}

static int ReadHundredths(const char **cursorP, const char *end,
                          short *valueP)
{
    const char *cursor = SkipSpace(*cursorP, end);
    long value = 0;
    int fractionDigits = 0;
    int negative = 0;
    if (cursor < end && *cursor == '-') { negative = 1; cursor++; }
    if (cursor >= end || *cursor < '0' || *cursor > '9') return 0;
    while (cursor < end && *cursor >= '0' && *cursor <= '9')
        value = value * 10 + (*cursor++ - '0');
    value *= 100;
    if (cursor < end && *cursor == '.') {
        cursor++;
        while (cursor < end && *cursor >= '0' && *cursor <= '9') {
            if (fractionDigits < 2) {
                value += (*cursor - '0') * (fractionDigits == 0 ? 10 : 1);
                fractionDigits++;
            }
            cursor++;
        }
    }
    *valueP = (short)(negative ? -value : value);
    *cursorP = cursor;
    return 1;
}

static int ParseCoordinates(Span root, CanWeatherData *weatherP)
{
    Span geometry, coordinates;
    const char *cursor;
    if (!Object(root, "\"geometry\"", &geometry) ||
        !Array(geometry, "\"coordinates\"", &coordinates)) return 0;
    cursor = coordinates.begin + 1;
    if (!ReadHundredths(&cursor, coordinates.end,
            &weatherP->longitudeHundredths)) return 0;
    cursor = SkipSpace(cursor, coordinates.end);
    if (cursor >= coordinates.end || *cursor++ != ',') return 0;
    return ReadHundredths(&cursor, coordinates.end,
                          &weatherP->latitudeHundredths);
}

static int HexValue(char value)
{
    if (value >= '0' && value <= '9') return value - '0';
    if (value >= 'a' && value <= 'f') return value - 'a' + 10;
    if (value >= 'A' && value <= 'F') return value - 'A' + 10;
    return -1;
}

static char UnicodeAscii(unsigned int value)
{
    if ((value >= 0x00c0 && value <= 0x00c5) || value == 0x00c6) return 'A';
    if (value == 0x00c7) return 'C';
    if (value >= 0x00c8 && value <= 0x00cb) return 'E';
    if (value >= 0x00cc && value <= 0x00cf) return 'I';
    if (value == 0x00d1) return 'N';
    if (value >= 0x00d2 && value <= 0x00d6) return 'O';
    if (value >= 0x00d9 && value <= 0x00dc) return 'U';
    if (value == 0x00dd) return 'Y';
    if ((value >= 0x00e0 && value <= 0x00e5) || value == 0x00e6) return 'a';
    if (value == 0x00e7) return 'c';
    if (value >= 0x00e8 && value <= 0x00eb) return 'e';
    if (value >= 0x00ec && value <= 0x00ef) return 'i';
    if (value == 0x00f1) return 'n';
    if (value >= 0x00f2 && value <= 0x00f6) return 'o';
    if (value >= 0x00f9 && value <= 0x00fc) return 'u';
    if (value == 0x00fd || value == 0x00ff) return 'y';
    if (value == 0x2018 || value == 0x2019) return '\'';
    if (value == 0x2013 || value == 0x2014) return '-';
    return '?';
}

static int ReadString(Span parent, const char *key, char *targetP,
                      unsigned short capacity)
{
    const char *cursor;
    unsigned short used = 0;
    if (!ValueAfterKey(parent, key, &cursor) || *cursor++ != '"') return 0;
    while (cursor < parent.end && *cursor != '"') {
        char ch = *cursor++;
        if (ch == '\\' && cursor < parent.end) {
            ch = *cursor++;
            if (ch == 'n' || ch == 'r' || ch == 't') ch = ' ';
            else if (ch == 'u') {
                unsigned short index;
                unsigned int value = 0;
                int valid = 1;
                for (index = 0; index < 4 && cursor < parent.end; index++) {
                    int digit = HexValue(*cursor++);
                    if (digit < 0) valid = 0;
                    else value = (value << 4) | (unsigned int)digit;
                }
                ch = valid && index == 4 ? UnicodeAscii(value) : '?';
            }
        }
        if (used + 1 < capacity) targetP[used++] = ch;
    }
    if (capacity != 0) targetP[used] = '\0';
    return cursor < parent.end;
}

static int LocalizedString(Span parent, const char *key, char *targetP,
                           unsigned short capacity)
{
    Span object;
    return Object(parent, key, &object) &&
        ReadString(object, "\"en\"", targetP, capacity);
}

static int LocalizedInt(Span parent, const char *key, int scale,
                        short *valueP)
{
    Span object;
    return Object(parent, key, &object) &&
        ReadInt(object, "\"en\"", scale, valueP);
}

static int ParseCurrent(Span properties, CanWeatherData *weatherP)
{
    Span current, temperature, humidity, wind, speed, direction, icon;
    Span detail;
    char speedText[8];
    short iconCode;
    if (!Object(properties, "\"currentConditions\"", &current) ||
        !Object(current, "\"temperature\"", &temperature) ||
        !Object(current, "\"relativeHumidity\"", &humidity) ||
        !Object(current, "\"wind\"", &wind) ||
        !Object(wind, "\"speed\"", &speed) ||
        !Object(wind, "\"direction\"", &direction)) return 0;
    if (!LocalizedString(current, "\"condition\"", weatherP->condition,
            sizeof(weatherP->condition)))
        strcpy(weatherP->condition, "Conditions unavailable");
    if (!LocalizedInt(temperature, "\"value\"", 10,
            &weatherP->temperatureTenths) ||
        !LocalizedInt(humidity, "\"value\"", 1, &weatherP->humidity) ||
        !LocalizedString(direction, "\"value\"", weatherP->windDirection,
            sizeof(weatherP->windDirection))) return 0;
    if (!LocalizedInt(speed, "\"value\"", 1, &weatherP->windSpeed)) {
        if (!LocalizedString(speed, "\"value\"", speedText,
                sizeof(speedText)) || strcmp(speedText, "calm") != 0)
            return 0;
        weatherP->windSpeed = 0;
    }
    if (Object(current, "\"iconCode\"", &icon) &&
        ReadInt(icon, "\"value\"", 1, &iconCode))
        weatherP->iconCode = (unsigned short)iconCode;
    if (Object(current, "\"dewpoint\"", &detail) &&
        LocalizedInt(detail, "\"value\"", 10,
                     &weatherP->dewPointTenths))
        weatherP->hasDewPoint = 1;
    if (Object(current, "\"pressure\"", &detail)) {
        if (LocalizedInt(detail, "\"value\"", 10,
                         &weatherP->pressureTenths))
            weatherP->hasPressure = 1;
        LocalizedString(detail, "\"tendency\"",
                        weatherP->pressureTendency,
                        sizeof(weatherP->pressureTendency));
    }
    if (Object(wind, "\"gust\"", &detail) &&
        LocalizedInt(detail, "\"value\"", 1, &weatherP->windGust))
        weatherP->hasWindGust = 1;
    if (Object(wind, "\"bearing\"", &detail) &&
        LocalizedInt(detail, "\"value\"", 1, &weatherP->windBearing))
        weatherP->hasWindBearing = 1;
    if (Object(current, "\"station\"", &detail))
        LocalizedString(detail, "\"value\"", weatherP->station,
                        sizeof(weatherP->station));
    return 1;
}

static int ParseForecast(Span forecast, CanWeatherPeriod *periodP)
{
    Span period, temperatures, values, temperature, abbreviated, icon;
    short iconCode;
    char className[8];
    if (!Object(forecast, "\"period\"", &period) ||
        !Object(forecast, "\"temperatures\"", &temperatures) ||
        !Array(temperatures, "\"temperature\"", &values) ||
        !CompositeAt(values.begin + 1, values.end, '{', '}', &temperature) ||
        !Object(forecast, "\"abbreviatedForecast\"", &abbreviated) ||
        !Object(abbreviated, "\"icon\"", &icon)) return 0;
    if (!LocalizedString(period, "\"textForecastName\"", periodP->name,
            sizeof(periodP->name)) ||
        !LocalizedString(abbreviated, "\"textSummary\"", periodP->summary,
            sizeof(periodP->summary)) ||
        !LocalizedInt(temperature, "\"value\"", 1,
            &periodP->temperature) ||
        !LocalizedString(temperature, "\"class\"", className,
            sizeof(className)) ||
        !ReadInt(icon, "\"value\"", 1, &iconCode)) return 0;
    periodP->isHigh = strcmp(className, "high") == 0;
    periodP->iconCode = (unsigned short)iconCode;
    return 1;
}

static void ParseWarnings(Span properties, CanWeatherData *weatherP)
{
    Span warnings;
    const char *cursor;
    if (!Array(properties, "\"warnings\"", &warnings)) return;
    cursor = warnings.begin + 1;
    while (cursor < warnings.end) {
        Span warning, description;
        cursor = SkipSpace(cursor, warnings.end);
        if (cursor >= warnings.end || *cursor == ']') break;
        if (!CompositeAt(cursor, warnings.end, '{', '}', &warning)) break;
        if (weatherP->alertCount == 0 &&
            Object(warning, "\"description\"", &description))
            ReadString(description, "\"en\"", weatherP->alert,
                       sizeof(weatherP->alert));
        weatherP->alertCount++;
        cursor = warning.end;
        while (cursor < warnings.end && *cursor != '{' && *cursor != ']')
            cursor++;
    }
}

int CanWeatherParse(const char *json, unsigned long length,
                    CanWeatherData *weatherP)
{
    Span root, properties, name, group, forecasts;
    const char *cursor;
    if (json == 0 || weatherP == 0 || length == 0) return 0;
    memset(weatherP, 0, sizeof(*weatherP));
    root.begin = json;
    root.end = json + length;
    if (!Object(root, "\"properties\"", &properties) ||
        !ParseCoordinates(root, weatherP) ||
        !Object(properties, "\"name\"", &name) ||
        !ReadString(name, "\"en\"", weatherP->city,
            sizeof(weatherP->city)) || !ParseCurrent(properties, weatherP) ||
        !Object(properties, "\"forecastGroup\"", &group) ||
        !Array(group, "\"forecasts\"", &forecasts)) return 0;
    ParseWarnings(properties, weatherP);
    cursor = forecasts.begin + 1;
    while (cursor < forecasts.end &&
           weatherP->forecastCount < CANWEATHER_MAX_FORECASTS) {
        Span remaining, forecast;
        cursor = SkipSpace(cursor, forecasts.end);
        if (cursor >= forecasts.end || *cursor == ']') break;
        remaining.begin = cursor;
        remaining.end = forecasts.end;
        if (!CompositeAt(remaining.begin, remaining.end, '{', '}', &forecast) ||
            !ParseForecast(forecast,
                &weatherP->forecasts[weatherP->forecastCount])) return 0;
        weatherP->forecastCount++;
        cursor = forecast.end;
        while (cursor < forecasts.end && *cursor != '{' && *cursor != ']')
            cursor++;
    }
    return weatherP->forecastCount != 0;
}

int CanWeatherParseUpdate(const char *json, unsigned long length,
                          CanWeatherData *weatherP)
{
    CanWeatherData parsed;
    if (weatherP == 0 || !CanWeatherParse(json, length, &parsed)) return 0;
    memcpy(weatherP, &parsed, sizeof(parsed));
    return 1;
}
