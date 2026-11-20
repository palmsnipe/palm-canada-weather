#ifndef CANWEATHER_PARSER_H
#define CANWEATHER_PARSER_H

#define CANWEATHER_MAX_FORECASTS 14

typedef struct CanWeatherPeriod {
    char name[32];
    char summary[96];
    short temperature;
    unsigned short iconCode;
    unsigned char isHigh;
} CanWeatherPeriod;

typedef struct CanWeatherData {
    char city[48];
    char condition[64];
    char alert[160];
    char windDirection[8];
    short temperatureTenths;
    short latitudeHundredths;
    short longitudeHundredths;
    short humidity;
    short windSpeed;
    short dewPointTenths;
    short pressureTenths;
    short windGust;
    short windBearing;
    char pressureTendency[12];
    char station[48];
    unsigned char hasDewPoint;
    unsigned char hasPressure;
    unsigned char hasWindGust;
    unsigned char hasWindBearing;
    unsigned short iconCode;
    unsigned short alertCount;
    unsigned short forecastCount;
    CanWeatherPeriod forecasts[CANWEATHER_MAX_FORECASTS];
} CanWeatherData;

int CanWeatherParse(const char *json, unsigned long length,
                    CanWeatherData *weatherP);
int CanWeatherParseUpdate(const char *json, unsigned long length,
                          CanWeatherData *weatherP);

#endif
