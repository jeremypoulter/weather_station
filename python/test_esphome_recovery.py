"""Compile the real FT0203Hub against host-side USB/scheduler substitutes.

These tests cover deterministic callback ordering and state transitions. They
do not replace an ESPHome firmware build, concurrent stress tests or OTA testing.
"""

import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
STUB_HEADERS = (
    "components/binary_sensor/binary_sensor.h",
    "components/sensor/sensor.h",
    "components/usb_host/usb_host.h",
    "core/component.h",
    "core/alloc_helpers.h",
    "core/application.h",
    "core/hal.h",
    "core/helpers.h",
    "core/log.h",
)


@unittest.skipUnless(shutil.which("g++"), "g++ is required to build the recovery tests")
class ESPHomeRecoveryTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.tmp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(cls.tmp.cleanup)
        directory = Path(cls.tmp.name)
        for name in STUB_HEADERS:
            header = directory / "esphome" / name
            header.parent.mkdir(parents=True, exist_ok=True)
            header.write_text('#include "tests/ft0203_test_stubs.h"\n')
        cls.cli = directory / "ft0203_recovery"
        subprocess.run(
            ["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-O1",
             "-DUSE_ESP32_VARIANT_ESP32S3", "-I", str(directory), "-I", str(ROOT),
             str(ROOT / "tests" / "ft0203_recovery.cpp"),
             str(ROOT / "components" / "ft0203" / "ft0203.cpp"),
             "-o", str(cls.cli)],
            check=True,
        )

    def run_case(self, name: str) -> None:
        result = subprocess.run(
            [str(self.cli), name, str(ROOT / "tests" / "fixtures" / "current_packets.hex")],
            capture_output=True, text=True,
        )
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_echo_recovery(self) -> None:
        self.run_case("echo_recovery")

    def test_cooldown_and_reidentify(self) -> None:
        self.run_case("cooldown_and_reidentify")

    def test_bounded_drain(self) -> None:
        self.run_case("bounded_drain")

    def test_stale_exchange_callback(self) -> None:
        self.run_case("stale_exchange_callback")

    def test_disconnect_during_recovery(self) -> None:
        self.run_case("disconnect_during_recovery")

    def test_normal_two_report_reading(self) -> None:
        self.run_case("normal_two_report_reading")

    def test_transfer_diagnostics(self) -> None:
        self.run_case("transfer_diagnostics")

    def test_framing_diagnostics(self) -> None:
        self.run_case("framing_diagnostics")

    def test_late_drain_callback(self) -> None:
        self.run_case("late_drain_callback")


if __name__ == "__main__":
    unittest.main()
