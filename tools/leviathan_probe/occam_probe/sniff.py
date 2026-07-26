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
from dataclasses import dataclass, field
from typing import Callable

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


@dataclass
class PollStats:
    """How much traffic was seen, as opposed to how much of it was distinct.

    Distinct-frame count alone is actively misleading: a device being rewritten
    with identical content every few seconds looks idle if you only count
    distinct payloads. Writes are counted from transaction-id changes, which
    increment once per command the device accepts from anyone.
    """

    polls: int = 0
    writes: int = 0
    distinct: int = 0
    duration: float = 0.0
    write_times: list[float] = field(default_factory=list)

    # Neither counter is sufficient alone, and each hides a different case:
    #
    #   `writes` counts transaction-id changes, so it misses a writer that
    #   holds the id constant -- our own controller did exactly this and looked
    #   idle while pushing 60fps.
    #
    #   `distinct` counts changed payloads, so it misses a writer re-sending
    #   identical content -- Synapse refreshing a static effect looked idle
    #   this way.
    #
    # Read them together; a device is idle only when both are low.

    @property
    def writes_per_second(self) -> float:
        return self.writes / self.duration if self.duration else 0.0

    def describe(self) -> str:
        lines = [
            f"{self.polls} polls over {self.duration:.1f}s, "
            f"{self.writes} write(s) observed, {self.distinct} distinct payload(s)"
        ]
        if self.writes >= 2:
            gaps = sorted(self.write_times[i] - self.write_times[i - 1]
                          for i in range(1, len(self.write_times)))
            median = gaps[len(gaps) // 2]
            lines.append(f"  write interval: median {median * 1000:.0f}ms, "
                         f"min {min(gaps) * 1000:.0f}ms, max {max(gaps) * 1000:.0f}ms")
            if max(gaps) > 4 * median:
                lines.append("  (bursty -- the small gaps are frames within one "
                             "burst, the large ones between bursts)")
        if self.writes and self.distinct <= 1:
            lines.append("  payload never changed: something is refreshing the "
                         "device with identical content, not sitting idle")
        if self.distinct > 1 and self.writes == 0:
            lines.append("  payload changed but the transaction id never did: "
                         "a writer is active and holding the id constant, so "
                         "the write count above understates it")
        return "\n".join(lines)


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
         ) -> tuple[list[Observation], PollStats]:
    """Poll the feature report for `duration` seconds.

    Returns the distinct frames seen and a PollStats describing how much traffic
    produced them -- the two are very different numbers when something is
    refreshing the device with unchanging content.
    """
    observations: list[Observation] = []
    stats = PollStats()
    seen_last: bytes | None = None
    prev_tid: int | None = None
    start = time.monotonic()
    seq = 0

    with RazerDevice(path, buffer_size) as dev:
        while True:
            now = time.monotonic()
            elapsed = now - start
            if elapsed >= duration:
                break

            body = dev.read_raw()
            stats.polls += 1

            # The transaction id increments once per accepted command, so a
            # change means someone wrote, whether or not the payload differs.
            if prev_tid is not None and body[1] != prev_tid:
                stats.writes += 1
                stats.write_times.append(elapsed)
            prev_tid = body[1]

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

    stats.duration = time.monotonic() - start
    stats.distinct = len(observations)
    return observations, stats


def write_jsonl(observations: list[Observation], path: str) -> None:
    with open(path, "w", encoding="utf-8") as handle:
        for obs in observations:
            handle.write(json.dumps(obs.to_json()) + "\n")


def read_jsonl(path: str) -> list[dict]:
    with open(path, encoding="utf-8") as handle:
        return [json.loads(line) for line in handle if line.strip()]
