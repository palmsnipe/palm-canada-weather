# Third-party notices

## Government of Canada information

The generated city catalogue and weather data come from Environment and
Climate Change Canada GeoMet services. The application also retrieves Canada
Base Map – Transportation imagery from Natural Resources Canada.

Contains information licensed under the
[Open Government Licence – Canada](https://open.canada.ca/en/open-government-licence-canada).
Use of this information does not imply endorsement by the Government of
Canada.

The condition artwork under `resources/weather-canada/` and
`resources/weather-canada-hd/` originates from Environment and Climate Change
Canada. It is not covered by this repository's GPL license. Consult the
[Canada.ca terms and conditions](https://www.canada.ca/en/transparency/terms.html)
before redistributing that artwork, particularly for commercial purposes.

## puff

`src/third_party/puff/` contains puff 2.3 by Mark Adler, with a CanWeather
segmented-output extension. Puff permits use, modification, and redistribution
provided its notice is retained and altered versions are identified. The full
notice is preserved in `src/third_party/puff/puff.h` and `puff.c`.

## PalmTLS and wolfSSL

CanWeather uses the separately distributed PalmTLS system library and compiles
PalmTLS's HTTP component into the application. PalmTLS incorporates wolfSSL.
Their source code and complete licensing notices are maintained in the
`palm-tls` repository and are not copied into this repository.

