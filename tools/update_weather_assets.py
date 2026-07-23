#!/usr/bin/env python3
"""Download the public Weather Canada condition GIF set."""

from pathlib import Path
from urllib.error import HTTPError
from urllib.request import Request, urlopen


OUTPUT = Path(__file__).resolve().parents[1] / "resources" / "weather-canada"
BASE_URL = "https://weather.gc.ca/weathericons/{code:02d}.gif"


def main() -> None:
    OUTPUT.mkdir(parents=True, exist_ok=True)
    downloaded = 0
    for code in range(49):
        request = Request(BASE_URL.format(code=code),
                          headers={"User-Agent": "CanWeather Palm asset tool"})
        try:
            with urlopen(request, timeout=20) as response:
                data = response.read()
        except HTTPError as error:
            if error.code == 404:
                continue
            raise
        (OUTPUT / f"{code:02d}.gif").write_bytes(data)
        downloaded += 1
    print(f"downloaded {downloaded} Weather Canada icons to {OUTPUT}")


if __name__ == "__main__":
    main()
