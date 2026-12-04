"""Physical RehabPulse UART -> bridge -> wireless grams bench. Requires pyserial.
Uses the imported reference factor. No known-mass CAL command is sent.
"""
import argparse
import math
import statistics
import time
from datetime import datetime, timezone

from serial_records import parse_record


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", required=True)
    parser.add_argument("--grams", type=float, default=5000.0,
                        help="Actual verification mass; source calibration used 5000 g.")
    parser.add_argument("--tolerance", type=float, required=True)
    parser.add_argument("--log", default="bench-log.txt")
    parser.add_argument("--tare", action="store_true", help="Set/persist empty zero, without changing the factor.")
    parser.add_argument("--knee", action="store_true", help="Also check the updated knee node.")
    args = parser.parse_args()
    if not (math.isfinite(args.grams) and 0 < args.grams <= 1e6 and
            math.isfinite(args.tolerance) and 0 < args.tolerance < args.grams):
        parser.error("Use positive grams and a positive tolerance below the test mass.")
    try:
        import serial
    except ImportError:
        parser.error("Install pyserial first.")

    with open(args.log, "w", encoding="utf-8") as log, serial.Serial(
            args.port, 115200, timeout=0.05, write_timeout=1) as port:
        buffer = bytearray()

        def record(text):
            message = f"{datetime.now(timezone.utc).isoformat()} {text}"
            print(message)
            log.write(message + "\n")
            log.flush()

        def receive(seconds, predicate=None):
            deadline = time.monotonic() + seconds
            rows = []
            while time.monotonic() < deadline:
                while b"\n" in buffer:
                    raw, _, rest = buffer.partition(b"\n")
                    buffer[:] = rest
                    text = raw.decode("ascii", errors="replace").strip()
                    if not text:
                        continue
                    record(text)
                    row = parse_record(text)
                    if row is None:
                        continue
                    rows.append(row)
                    if predicate and predicate(row):
                        return rows
                buffer.extend(port.read(512))
                if len(buffer) > 16384:
                    raise RuntimeError("Console stream has no valid line boundary.")
            if predicate:
                raise RuntimeError("Expected serial response did not arrive.")
            return rows

        def send(command):
            receive(0.15)
            record("> " + command)
            port.write((command + "\n").encode("ascii"))
            port.flush()

        def request(command, kind, node=None):
            send(command)
            rows = receive(12, lambda row: row["kind"] == "ERROR" or
                           (row["kind"] == kind and (node is None or row.get("node") == node)))
            row = rows[-1]
            if row["kind"] == "ERROR":
                raise RuntimeError("Request failed: " + str(row))
            return row

        def check_mass(expected):
            values = []
            for _ in range(3):
                row = request("READ LOAD", "LOAD", "LC01")
                if not row["valid"]:
                    raise RuntimeError("Grams unavailable: " + str(row) + ". Use --tare with an empty pad.")
                values.append(row["grams"])
            median = statistics.median(values)
            record(f"MEASURED median_g={median:.3f} min_g={min(values):.3f} max_g={max(values):.3f}")
            if abs(median - expected) > args.tolerance:
                raise RuntimeError(f"Median is outside {expected} +/- {args.tolerance} g.")

        receive(2)
        send("STREAM OFF")
        receive(9)  # Finish any previously requested acquisition.
        send("DEBUG OFF")
        receive(0.3)
        request("PING", "PONG", "STM32")
        request("PING BRIDGE", "PONG", "BR01")
        request("PING LOAD", "PONG", "LC01")
        input("Leave the final assembled pad EMPTY. Press Enter.")
        if args.tare:
            zero = request("TARE", "ZERO", "LC01")
            if zero["persisted"] != 1:
                raise RuntimeError("Empty zero was not persisted.")
        check_mass(0)
        input(f"Place your actual {args.grams:g} g test mass at the CENTER. Press Enter.")
        check_mass(args.grams)
        if any(row["kind"] in ("LOAD", "KNEE") for row in receive(2)):
            raise RuntimeError("Unexpected unsolicited data while idle.")
        if args.knee:
            request("PING KNEE", "PONG", "KN01")
            input("Hold the thigh/shin IMUs in the reference alignment. Press Enter.")
            request("ZERO KNEE", "ZERO", "KN01")
            knee = request("READ KNEE", "KNEE", "KN01")
            if not knee["valid"]:
                raise RuntimeError("Knee zero/read failed.")
        input("Unplug ONLY the load-cell ESP32; leave STM32 and bridge powered. Press Enter.")
        request("PING BRIDGE", "PONG", "BR01")
        send("READ LOAD")
        failure = receive(12, lambda row: row["kind"] in ("ERROR", "LOAD"))[-1]
        if failure["kind"] != "ERROR" or failure["node"] != "STM32" or failure["code"] != "TIMEOUT":
            raise RuntimeError("Disconnected node did not produce the expected timeout.")
        input("Reconnect/reboot load-cell ESP32 with test mass STILL on the pad. Press Enter.")
        receive(8)
        request("PING LOAD", "PONG", "LC01")
        check_mass(args.grams)
        record("PASS: physical UART/wireless/grams bench met the selected acceptance tolerance.")


if __name__ == "__main__":
    try:
        main()
    except (RuntimeError, OSError, ValueError) as exc:
        raise SystemExit(f"BENCH FAILED: {exc}") from exc
