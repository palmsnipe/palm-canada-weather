#!/usr/bin/env python3
"""Validate the compact city resource consumed by the Palm application."""

from pathlib import Path


data = (Path(__file__).resolve().parents[1] / "resources" / "cities.bin").read_bytes()
assert len(data) >= 2
count = int.from_bytes(data[:2], "big")
offset = 2
cities: dict[str, str] = {}
for _ in range(count):
    assert offset + 2 <= len(data)
    id_length, name_length = data[offset:offset + 2]
    offset += 2
    end = offset + id_length + name_length
    assert end <= len(data)
    identifier = data[offset:offset + id_length].decode("ascii")
    offset += id_length
    name = data[offset:offset + name_length].decode("ascii")
    offset += name_length
    cities[identifier] = name
assert offset == len(data)
assert count >= 800
assert cities["on-118"] == "Ottawa (Kanata - Orleans), ON"
assert cities["on-143"] == "Toronto, ON"
print(f"city catalog tests passed ({count} cities)")
