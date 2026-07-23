#!/usr/bin/env python3
"""Build the compact Palm city catalog from ECCC's GeoMet collection."""

from __future__ import annotations

import json
import unicodedata
import urllib.parse
import urllib.request
from pathlib import Path


COLLECTION_URL = (
    "https://api.weather.gc.ca/collections/"
    "citypageweather-realtime/items"
)
OUTPUT = Path(__file__).resolve().parents[1] / "resources" / "cities.bin"


def palm_ascii(value: str) -> str:
    value = value.replace("’", "'").replace("–", "-")
    return unicodedata.normalize("NFKD", value).encode(
        "ascii", "ignore").decode("ascii")


def main() -> None:
    cities: dict[str, str] = {}
    offset = 0
    limit = 100
    while True:
        query = urllib.parse.urlencode({
            "f": "json", "limit": limit, "offset": offset,
        })
        request = urllib.request.Request(
            f"{COLLECTION_URL}?{query}",
            headers={"User-Agent": "CanWeather city catalog builder"},
        )
        with urllib.request.urlopen(request, timeout=90) as response:
            page = json.load(response)
        features = page.get("features", [])
        for feature in features:
            properties = feature.get("properties", {})
            identifier = properties.get("identifier") or feature.get("id")
            name = properties.get("name", {}).get("en")
            if not identifier or not name:
                continue
            province = identifier.split("-", 1)[0].upper()
            cities[identifier] = f"{palm_ascii(name)}, {province}"
        returned = int(page.get("numberReturned", len(features)))
        offset += returned
        if returned == 0 or offset >= int(page.get("numberMatched", offset)):
            break

    records = sorted(cities.items(), key=lambda item: (item[1].lower(), item[0]))
    if not records or len(records) > 65535:
        raise SystemExit(f"unexpected city count: {len(records)}")
    payload = bytearray(((len(records) >> 8) & 0xFF, len(records) & 0xFF))
    for identifier, name in records:
        encoded_id = identifier.encode("ascii")
        encoded_name = name.encode("ascii")
        if len(encoded_id) > 255 or len(encoded_name) > 255:
            raise SystemExit(f"city record is too long: {identifier} / {name}")
        payload.extend((len(encoded_id), len(encoded_name)))
        payload.extend(encoded_id)
        payload.extend(encoded_name)
    OUTPUT.write_bytes(payload)
    print(f"Wrote {len(records)} cities to {OUTPUT} ({len(payload)} bytes)")


if __name__ == "__main__":
    main()
