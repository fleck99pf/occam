"""Observe the control frames Synapse sends, by polling the device.

A Razer control interface holds the most recent transaction in its feature
report, and HidD_GetFeature reads it back. While Synapse is driving a device,
polling that report therefore recovers the frames Synapse is writing -- which is
the same information a USBPcap capture would give, without a kernel capture
driver, a reboot, or Wireshark.

This is read-only: it issues no SetFeature, so it cannot disturb the device or
race Synapse for control.

Caveats worth remembering when reading the output:
  - Frames are sampled, not intercepted. Anything Synapse sends and overwrites
    between two polls is missed, so a fast animation will show gaps.
  - The buffer holds one transaction, so ordering between two frames seen in the
    same poll interval is not recoverable.
"""

from __future__ import annotations

import json
import time
from dataclasses import dataclass
from typing import Callable, Iterator

from .device import RazerDevice
from .razer import RazerReport


@dataclass
class Observation:
    """One distinct frame seen on the wire."""

    seq: int
    monotonic: float
    raw: bytes
    report: RazerReport
    repeats: int = 1

    def to_json(self) -> dict:
        return {
            "seq": self.seq,
            "t": round(self.monotonic, 4),
            "repeats": self.repeats,
            "report_size": len(self.raw),
            "command_class": self.report.command_class,
            "command_id": self.report.command_id,
            "transaction_id": self.report.transaction_id,
            "status": self.report.status,
            "data_size": self.report.data_size,
            "crc_ok": self.report.crc_ok,
            "args": bytes(self.report.arguments).hex(),
            "raw": self.raw.hex(),
        }

    def describe(self) -> str:
        return f"[{self.monotonic:7.3f}s] {self.report.describe()}"


def _identity_key(raw: bytes) -> bytes:
    """Frame identity ignoring the transaction id, which increments per command.

    Without this every frame looks unique and the interesting question -- which
    payloads change when the lighting state changes -- is buried in noise.
    """
    return raw[:1] + raw[2:]


def poll(path: str,
         buffer_size: int,
         duration: float,
         interval: float = 0.01,
         ignore_transaction_id: bool = True,
         on_observation: Callable[[Observation], None] | None = None
         ) -> list[Observation]:
    """Poll the feature report for `duration` seconds, returning distinct frames."""
    observations: list[Observation] = []
    seen_last: bytes | None = None
    start = time.monotonic()
    seq = 0

    with RazerDevice(path, buffer_size) as dev:
        while True:
            now = time.monotonic()
            elapsed = now - start
            if elapsed >= duration:
                break

            body = dev.read_raw()
            key = _identity_key(body) if ignore_transaction_id else body

            if key == seen_last:
                if observations:
                    observations[-1].repeats += 1
            else:
                seen_last = key
                obs = Observation(seq=seq, monotonic=elapsed, raw=body,
                                  report=RazerReport.from_bytes(body))
                seq += 1
                observations.append(obs)
                if on_observation:
                    on_observation(obs)

            time.sleep(interval)

    return observations


def write_jsonl(observations: list[Observation], path: str) -> None:
    with open(path, "w", encoding="utf-8") as handle:
        for obs in observations:
            handle.write(json.dumps(obs.to_json()) + "\n")


def read_jsonl(path: str) -> list[dict]:
    with open(path, encoding="utf-8") as handle:
        return [json.loads(line) for line in handle if line.strip()]
