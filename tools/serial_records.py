"""Parser for the default RehabPulse CSV console; reusable by a future logger/GUI."""
import math


def _integer(text, lower=0, upper=0xFFFFFFFF):
    value = int(text)
    if not lower <= value <= upper:
        raise ValueError("Integer outside protocol range")
    return value


def _number(text):
    value = float(text)
    if not math.isfinite(value):
        raise ValueError("Nonfinite value")
    return value


def parse_record(line):
    """Return a typed record, or None for unrecognized diagnostic/command text.

    Known record types with malformed payloads raise ValueError.
    Input may include the serial CRLF terminator.
    """
    if len(line) > 384:
        raise ValueError("Oversized console record")
    parts = line.strip("\r\n").split(",")
    kind = parts[0]
    if kind == "LOAD":
        if len(parts) != 7:
            raise ValueError("LOAD needs 7 columns")
        grams = None if parts[5] == "NA" else _number(parts[5])
        if (parts[6] == "OK") != (grams is not None):
            raise ValueError("Inconsistent load validity")
        return dict(kind=kind, node="LC01", rx_ms=_integer(parts[1]),
                    id=_integer(parts[2]), seq=_integer(parts[3]),
                    raw=_integer(parts[4], -8388608, 8388607),
                    grams=grams, status=parts[6], valid=parts[6] == "OK")
    if kind == "KNEE":
        if len(parts) != 8:
            raise ValueError("KNEE needs 8 columns")
        angle = None if parts[6] == "NA" else _number(parts[6])
        if (parts[7] == "OK") != (angle is not None):
            raise ValueError("Inconsistent knee validity")
        thigh, shin = _number(parts[4]), _number(parts[5])
        if abs(thigh) > 180 or abs(shin) > 180 or (angle is not None and not 0 <= angle <= 180):
            raise ValueError("Angle outside degrees range")
        return dict(kind=kind, node="KN01", rx_ms=_integer(parts[1]),
                    id=_integer(parts[2]), seq=_integer(parts[3]),
                    thigh_deg=thigh, shin_deg=shin, knee_deg=angle,
                    status=parts[7], valid=parts[7] == "OK")
    if kind == "PONG":
        if len(parts) == 2 and parts[1] == "STM32":
            return dict(kind=kind, node="STM32")
        if len(parts) != 4 or parts[1] not in ("BR01", "LC01", "KN01"):
            raise ValueError("Malformed PONG")
        return dict(kind=kind, node=parts[1], id=_integer(parts[2]), rx_ms=_integer(parts[3]))
    if kind == "ERROR":
        if len(parts) != 5:
            raise ValueError("ERROR needs 5 columns")
        return dict(kind=kind, node=parts[1], id=_integer(parts[2]),
                    operation=parts[3], code=parts[4])
    if kind in ("ZERO", "CAL"):
        if len(parts) != 7 or parts[1] not in ("LC01", "KN01"):
            raise ValueError("Malformed calibration/zero reply")
        return dict(kind=kind, node=parts[1], id=_integer(parts[2]),
                    offset=_number(parts[3]), factor=_number(parts[4]),
                    noise=_number(parts[5]), persisted=_integer(parts[6], 0, 1))
    if kind == "OK":
        if len(parts) != 3:
            raise ValueError("Malformed OK")
        return dict(kind=kind, command=parts[1], state=parts[2])
    return None
