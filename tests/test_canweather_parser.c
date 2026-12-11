#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "canweather_parser.h"

static void TestForecast(void)
{
    const char json[] =
        "{\"type\":\"Feature\",\"geometry\":{\"type\":\"Point\","
        "\"coordinates\":[-75.69,45.4]},\"properties\":{"
        "\"label\":\"name\",\"region\":{\"en\":\"Other\"},"
        "\"name\" \t: {\"en\":\"Ottawa (Kanata - Orl\\u00e9ans)\"},"
        "\"currentConditions\":{"
        "\"iconCode\":{\"value\":44},"
        "\"relativeHumidity\":{\"value\":{\"en\":76}},"
        "\"wind\":{\"speed\":{\"value\":{\"en\":13}},"
        "\"direction\":{\"value\":{\"en\":\"SSE\"}},"
        "\"gust\":{\"value\":{\"en\":28}},"
        "\"bearing\":{\"value\":{\"en\":165}}},"
        "\"temperature\":{\"value\":{\"en\":23.1}},"
        "\"dewpoint\":{\"value\":{\"en\":18.4}},"
        "\"pressure\":{\"value\":{\"en\":100.7},"
        "\"tendency\":{\"en\":\"rising\"}},"
        "\"station\":{\"value\":{\"en\":\"Ottawa Airport\"}},"
        "\"condition\":{\"en\":\"Smoke\"}},"
        "\"warnings\":[{\"description\":{\"en\":"
        "\"ORANGE WARNING - AIR QUALITY\"}}],"
        "\"forecastGroup\":{\"forecasts\":[{"
        "\"period\":{\"textForecastName\":{\"en\":\"Tonight\"}},"
        "\"temperatures\":{\"temperature\":[{\"class\":{\"en\":\"low\"},"
        "\"value\":{\"en\":22}}]},"
        "\"abbreviatedForecast\":{\"icon\":{\"value\":39},"
        "\"textSummary\":{\"en\":\"Rain \\\"}]\\\" or snow \\\\\"}}},{"
        "\"period\":{\"textForecastName\":{\"en\":\"Saturday\"}},"
        "\"temperatures\":{\"temperature\":[{\"class\":{\"en\":\"high\"},"
        "\"value\":{\"en\":26}}]},"
        "\"abbreviatedForecast\":{\"icon\":{\"value\":19},"
        "\"textSummary\":{\"en\":\"Showers or thunderstorms\"}}}]}}}";
    CanWeatherData weather;
    assert(CanWeatherParse(json, strlen(json), &weather));
    assert(strcmp(weather.city, "Ottawa (Kanata - Orleans)") == 0);
    assert(strcmp(weather.condition, "Smoke") == 0);
    assert(weather.temperatureTenths == 231);
    assert(weather.longitudeHundredths == -7569);
    assert(weather.latitudeHundredths == 4540);
    assert(weather.humidity == 76 && weather.windSpeed == 13);
    assert(weather.hasDewPoint && weather.dewPointTenths == 184);
    assert(weather.hasPressure && weather.pressureTenths == 1007);
    assert(strcmp(weather.pressureTendency, "rising") == 0);
    assert(weather.hasWindGust && weather.windGust == 28);
    assert(weather.hasWindBearing && weather.windBearing == 165);
    assert(strcmp(weather.station, "Ottawa Airport") == 0);
    assert(weather.iconCode == 44 && weather.forecastCount == 2);
    assert(weather.alertCount == 1);
    assert(strcmp(weather.alert, "ORANGE WARNING - AIR QUALITY") == 0);
    assert(strcmp(weather.forecasts[0].name, "Tonight") == 0);
    assert(strcmp(weather.forecasts[0].summary, "Rain \"}]\" or snow \\") == 0);
    assert(weather.forecasts[0].temperature == 22 &&
           !weather.forecasts[0].isHigh);
    assert(weather.forecasts[1].temperature == 26 &&
           weather.forecasts[1].isHigh);
}

static void TestFile(const char *path)
{
    FILE *file = fopen(path, "rb");
    CanWeatherData weather;
    char *json;
    long length;
    assert(file != NULL);
    assert(fseek(file, 0, SEEK_END) == 0);
    length = ftell(file);
    assert(length > 0 && fseek(file, 0, SEEK_SET) == 0);
    json = malloc((size_t)length);
    assert(json != NULL && fread(json, 1, (size_t)length, file) ==
           (size_t)length);
    fclose(file);
    assert(CanWeatherParse(json, (unsigned long)length, &weather));
    assert(weather.city[0] != '\0' && weather.forecastCount >= 5);
    free(json);
}

static void TestFailedUpdatePreservesWeather(void)
{
    const char truncated[] = "{\"properties\":{\"name\":\"unfinished\\";
    CanWeatherData weather;
    memset(&weather, 0, sizeof(weather));
    strcpy(weather.city, "Existing city");
    weather.temperatureTenths = 215;
    weather.forecastCount = 3;
    assert(!CanWeatherParseUpdate("{\"invalid\":true}", 16, &weather));
    assert(!CanWeatherParseUpdate(truncated, sizeof(truncated) - 1, &weather));
    assert(strcmp(weather.city, "Existing city") == 0);
    assert(weather.temperatureTenths == 215);
    assert(weather.forecastCount == 3);
}

static void TestIncompleteCurrentConditions(void)
{
    const char json[] =
        "{\"geometry\":{\"coordinates\":[-64.9,45.6]},\"properties\":{"
        "\"name\":{\"en\":\"Fundy\"},\"currentConditions\":{"
        "\"temperature\":{\"value\":{\"en\":18.3}},"
        "\"relativeHumidity\":{\"value\":{\"en\":66}},"
        "\"wind\":{\"speed\":{\"value\":{\"en\":\"calm\"}},"
        "\"direction\":{\"value\":{\"en\":\"N\"}}},"
        "\"iconCode\":{\"format\":\"gif\"}},\"forecastGroup\":{"
        "\"forecasts\":[{\"period\":{\"textForecastName\":{"
        "\"en\":\"Tonight\"}},\"temperatures\":{\"temperature\":[{"
        "\"class\":{\"en\":\"low\"},\"value\":{\"en\":12}}]},"
        "\"abbreviatedForecast\":{\"icon\":{\"value\":1},"
        "\"textSummary\":{\"en\":\"Clear\"}}}]}}}";
    CanWeatherData weather;
    assert(CanWeatherParse(json, strlen(json), &weather));
    assert(strcmp(weather.condition, "Conditions unavailable") == 0);
    assert(weather.iconCode == 0);
    assert(weather.windSpeed == 0);
}

int main(int argc, char **argv)
{
    TestForecast();
    TestIncompleteCurrentConditions();
    TestFailedUpdatePreservesWeather();
    if (argc > 1) TestFile(argv[1]);
    puts("canweather parser tests passed");
    return 0;
}
