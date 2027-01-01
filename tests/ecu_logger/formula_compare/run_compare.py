#!/usr/bin/env python3
"""Independent comparison of FastECU and RomRaider logger conversions.

The two engines are kept independent on purpose:

* FastECU side: fastecu_eval.cpp, compiled against the production
  ecu_logger_core.h (storage/decode/Expression). Nothing is re-implemented.
* RomRaider side: RomRaiderEval.java mirrors EcuParameterConvertorImpl.convert()
  and evaluates every expression through the real JEPUtil/BitWise classes
  compiled from the RomRaider tree (--romraider) with its own lib/common/jep.jar.
  --verify-oracle differentially tests the mirror against the real converter
  class (compiled with minimal a Settings stub).

Both sides receive identical RAW bytes per (record, vector). Vectors are
generated per resolved storage class with a fixed seed (20261231): all 256
values for one byte, boundary plus random sets for 2/3/4 bytes and floats,
including non-finite float patterns.

Scope: the SSM and OBD protocols plus the SUBUDS family (SH725XX, RH850,
MPC574XR, SUBUDS). DS2/NCS and other protocols
are counted as out of scope. Switches are compared through the expression
FastECU synthesizes in production, "(x>>bit)&1", against the real
EcuSwitchConvertorImpl semantics. Calculated (depends) channels are compared
after the same expansion FastECU performs in calculateRows().

Usage:
  python3 run_compare.py --v370 logger_METRIC_EN_v370.xml \
      --jengacat logger --romraider /path/to/romraider --out REPORT.md
  python3 run_compare.py --selftest          # FastECU side only, CI-safe
  python3 run_compare.py --verify-oracle --romraider /path/to/romraider

Exit code: 0 when no unexpected mismatch remains, 1 otherwise. Known and
documented divergence categories are reported but do not fail the run.
"""
import argparse
import base64
import hashlib
import json
import math
import random
import re
import struct
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
SEED = 20261231
SUBUDS_PROTOCOLS = {"SH725XX", "RH850", "MPC574XR", "SUBUDS"}
IN_SCOPE = {"SSM", "OBD"} | SUBUDS_PROTOCOLS
DERIVED_TOKEN = re.compile(r"\[(P[0-9]+):([^\]]+)\]|\b(P[0-9]+)\b")

# ---------------------------------------------------------------------------
# Production mirrors used only to choose RAW vector width (documented in the
# report; the authoritative evaluation stays inside the two engines).


def resolve_storage(type_present, type_attr, fallback):
    """Mirror of ecu_logger::storage() for vector sizing only."""
    s = type_attr if type_present else ""
    if not s:
        return fallback, False, False
    if s in ("float", "float32"):
        return 4, False, True
    signed = False
    if s.startswith("uint"):
        bits = s[4:]
    elif s.startswith("int"):
        bits = s[3:]
        signed = True
    else:
        return 0, False, False
    return {"8": 1, "16": 2, "24": 3, "32": 4}.get(bits, 0), signed, False


def obd_wire_width(pid, value_width):
    """Mirror of ecu_logger::obdWireWidth()."""
    if 0x14 <= pid <= 0x1B or pid == 0x44:
        return 2
    if (0x24 <= pid <= 0x2B) or (0x34 <= pid <= 0x3B):
        return 4
    return value_width


def close(a, b):
    return math.isclose(a, b, rel_tol=1e-9, abs_tol=1e-12)


def sig_key(rec):
    """Deduplication key: everything that can change a converted value."""
    return (rec["kind"], rec["obd"], rec["subuds"], rec["type_present"], rec["type_attr"],
            rec["endian_attr"], rec["bit"], rec["fallback"], rec["expr"])


# ---------------------------------------------------------------------------
# Independent reference values for the unique conversion
# contracts behind the ROMRAIDER_PARSE_FAIL comparisons. JEP cannot parse
# these C-style expressions, so those comparisons have no oracle on the
# RomRaider side; the Python functions below evaluate the identical RAW
# bytes independently (unsigned big-endian decode + the documented
# contract) instead of reusing FastECU's Expression parser. All four
# contracts are unsigned, so the reference semantics coincide with the
# FastECU language exactly.


def reference_contracts():
    return {
        "(x>>8)/200": (2, lambda x: (x >> 8) / 200.0),
        "(x>>16)/32768": (4, lambda x: (x >> 16) / 32768.0),
        "(x>>16)/32768*14.7": (4, lambda x: (x >> 16) / 32768.0 * 14.7),
        "(x&65535)/256-128": (4, lambda x: (x & 65535) / 256.0 - 128.0),
    }


# Storage types the oracle (EcuParameterConvertorImpl.convert) decodes
# faithfully: the Java switch reads capacities 1/2/4 with an unsigned mask for
# "uint"-prefixed types and getFloat() for "float" only. Anything else
# (uint24 -> capacity 3 reads 0, "float32" -> integer decode, unknown types
# -> signed decode, empty storagetype -> signed decode) is not representable.
ORACLE_TYPES = ("uint8", "uint16", "uint32", "int8", "int16", "int32", "float")


def oracle_applicability(rec):
    """Can the RomRaider oracle represent this record?

    Returns (applicable, reason). A comparison only means something when both
    engines decode the identical RAW bytes with identical semantics. Records
    the oracle cannot represent faithfully - storage types it misreads, 24-bit
    widths (it decodes them as 0), or non-SUBUDS rows carrying endian="little"
    (FastECU applies the endian attribute only to SUBUDS, the oracle would
    decode a different byte order) - have no oracle: they are reported as
    ORACLE_NOT_APPLICABLE instead of compared, so a vacuous "match" can never
    prop up the verdict and a documented engine difference is not flagged as a
    MISMATCH.
    """
    if rec.get("kind") != "param":
        return True, ""
    # The 24-bit rule applies with or without a storagetype
    # attribute - a fallback width of 3 is decoded as 0 by the oracle too.
    if rec.get("width") == 3:
        return False, "the oracle decodes 24-bit storage as 0"
    if not rec.get("subuds") and rec.get("endian_attr") == "little":
        return False, ("FastECU applies the endian attribute only to SUBUDS; "
                       "the oracle would decode a different byte order")
    if not rec.get("type_present"):
        # No storagetype attribute: FastECU uses the unsigned fallback width
        # and the oracle uses "uint8" with capacity-based masking - the same
        # unsigned decode for fallback widths 1/2/4.
        return True, ""
    type_attr = rec.get("type_attr", "")
    if type_attr not in ORACLE_TYPES:
        return False, "the oracle cannot represent storage type '%s' faithfully" % type_attr
    return True, ""


def reference_value(rec, raw):
    """Independent expected value for a known parse-fail contract.

    Returns None when the record does not match a known contract exactly
    (expression text, storage width, big-endian, no <address bit>), so such
    comparisons stay explicitly unverified instead of silently passing.
    """
    contract = reference_contracts().get(rec["expr"].strip())
    if contract is None:
        return None
    width, compute = contract
    if rec.get("width") != width or rec.get("endian_attr") != "big":
        return None
    # The reference contracts are unsigned - a signed or
    # differently-typed storage would make the reference value meaningless,
    # so such comparisons stay explicitly unverified.
    if rec.get("type_present"):
        if rec.get("type_attr") != ("uint16" if width == 2 else "uint32"):
            return None
    elif rec.get("fallback") != width:
        return None
    if rec.get("subuds") or rec.get("bit", -1) != -1:
        return None
    return compute(int(raw, 16))


# ---------------------------------------------------------------------------
# RAW vectors


def build_vectors():
    rnd = random.Random(SEED)
    vectors = {}
    vectors["w1"] = [f"{i:02x}" for i in range(256)]
    bnd2 = [0, 1, 2, 3, 127, 128, 255, 256, 257, 511, 512, 1000, 32766, 32767,
            32768, 32769, 65024, 65279, 65280, 65407, 65408, 65534, 65535]
    vectors["w2"] = [f"{v:04x}" for v in bnd2] + [f"{rnd.randrange(0, 0x10000):04x}" for _ in range(96)]
    bnd3 = [0, 1, 2, 255, 256, 32767, 32768, 65535, 65536, 8388607, 8388608, 16711680]
    vectors["w3"] = [f"{v:06x}" for v in bnd3] + [f"{rnd.randrange(0, 1 << 24):06x}" for _ in range(48)]
    bnd4 = [0, 1, 2, 3, 127, 128, 255, 256, 257, 32767, 32768, 65535, 65536,
            65537, 16777215, 16777216, 16777217, 2147483646, 2147483647,
            2147483648, 4294967288, 4294967294, 4294967295, 3221225472]
    vectors["w4"] = [f"{v:08x}" for v in bnd4] + [f"{rnd.randrange(0, 1 << 32):08x}" for _ in range(96)]
    curated = [0.0, -0.0, 1.0, -1.0, 0.5, -0.5, 2.0, -2.0, 3.141592653589793,
               100.0, -100.0, 1000.0, 0.001, 1e-30, 1e30,
               3.4028234663852886e38, -3.4028234663852886e38,
               1.1754943508222875e-38, 5.8774717541114375e-39,
               16777216.0, -16777216.0, 0.1, 1.0 / 3.0, 123.456, -98765.4321]
    fl = [struct.pack(">f", v).hex() for v in curated]
    extra, tries = [], 0
    while len(extra) < 48 and tries < 10000:
        tries += 1
        raw = struct.pack(">I", rnd.randrange(0, 1 << 32))
        value = struct.unpack(">f", raw)[0]
        if math.isfinite(value):
            extra.append(raw.hex())
    fl += extra
    fl += ["7f800000", "ff800000", "7fc00000"]  # +inf, -inf, NaN
    vectors["float"] = fl
    return vectors


# ---------------------------------------------------------------------------
# Definition extraction


def _int_attr(element, name):
    raw = element.get(name)
    if raw is None:
        return None, True
    try:
        return int(raw, 10), True
    except ValueError:
        return None, False


def parse_addresses(element, owner, subuds):
    """Mirror of the production address/length resolution.

    Returns (total_bytes, bit, ok). bit mirrors the RomRaider handler: the
    last <address> element decides. Production parseParameter now reads the same
    attribute (Parameter::bit) and applies the single-bit test.
    """
    addrs = (owner if owner is not None else element).findall("address")
    if not addrs:
        return 0, -1, False
    multiple = len(addrs) > 1
    first_type_raw = ""
    conv = element.find("conversions")
    if conv is not None:
        c0 = conv.find("conversion")
        if c0 is not None:
            first_type_raw = c0.get("storagetype") or ""
    implicit_float = (not subuds) and (not multiple) and (owner is not None) and first_type_raw == "float"
    length_attr, length_ok = _int_attr(element, "length")
    if not length_ok:
        return 0, -1, False
    total, bit = 0, -1
    for a in addrs:
        n, n_ok = _int_attr(a, "length")
        if not n_ok:
            return 0, -1, False
        if n is None:
            n = 1 if multiple else (length_attr if length_attr is not None else (4 if implicit_float else 1))
        if n < 1 or n > 4:
            return 0, -1, False
        text = (a.text or "").strip()
        if subuds:
            if text[:2].lower() == "0x":
                text = text[2:]
            if not text or len(text) > 8 or text[0] in "+-":
                return 0, -1, False
            addr = int(text, 16)
            if len(text) <= 6 and (addr & 0x800000):
                addr |= 0xFF000000
        else:
            if not text[:2].lower() == "0x":
                return 0, -1, False
            addr = int(text, 16)
            if addr > 0xFFFFFF:
                return 0, -1, False
        total += n
        if total > 4:
            return 0, -1, False
    # The RomRaider handler keeps the bit of the LAST <address> element
    # (addressBit is reassigned at every address start tag, null resets to -1).
    last = addrs[-1]
    if last.get("bit") is not None:
        bit, bit_ok = _int_attr(last, "bit")
        if not bit_ok:
            return 0, -1, False
    return total, bit, True


def extract_records(path):
    """Yield conversion records (and scope statistics) from one logger XML."""
    stats = {"file": str(path), "protocols": {}, "out_of_scope": {}, "params_rejected": 0,
             "conversions": 0, "switches": 0, "derived": 0}
    tree = ET.parse(path)
    root = tree.getroot()
    if root.tag != "logger":
        raise SystemExit(f"{path}: expected <logger> root")
    protocols = root.find("protocols")
    if protocols is None:
        raise SystemExit(f"{path}: no <protocols>")
    records = []
    derived_params = []
    for pr in protocols.findall("protocol"):
        pid = (pr.get("id") or "").upper()
        if pid in IN_SCOPE:
            stats["protocols"][pid] = stats["protocols"].get(pid, 0)
        else:
            stats["out_of_scope"][pid] = stats["out_of_scope"].get(pid, 0) + 1
            continue
        if pid not in stats["protocols"]:
            continue
        subuds = pid in SUBUDS_PROTOCOLS
        if subuds:
            baud, ok = _int_attr(pr, "baud")
            if not ok or (baud if baud is not None else 500000) != 500000:
                continue
        obd = pid == "OBD"

        def add_param(element, owner, target, is_switch=False):
            if not (element.get("id") or "").strip() or not (element.get("name") or "").strip():
                stats["params_rejected"] += 1
                return
            conversions = element.find("conversions")
            if is_switch:
                bit, bit_ok = _int_attr(element, "bit")
                byte = element.get("byte")
                byte_text = (byte or "").strip()
                if byte_text[:2].lower() == "0x":
                    byte_text = byte_text[2:]
                byte_ok = bool(byte_text) and all(c in "0123456789abcdefABCDEF" for c in byte_text)
                if not bit_ok or bit is None or bit < 0 or bit > 7 or not byte_ok or int(byte_text, 16) > 0xFFFFFF:
                    stats["params_rejected"] += 1
                    return
                stats["switches"] += 1
                stats["conversions"] += 1
                records.append({
                    "file": str(path), "protocol": pid, "target": target, "param": element.get("id") or "",
                    "name": element.get("name") or "", "units": "state", "kind": "switch",
                    "obd": False, "subuds": False, "type_present": True, "type_attr": "uint8",
                    "fallback": 1, "endian_attr": "big", "bit": bit, "addr_bit": -1,
                    "expr": f"(x>>{bit})&1",
                })
                return
            total, bit, ok = parse_addresses(element, owner, subuds)
            if not ok:
                stats["params_rejected"] += 1
                return
            if obd:
                addrs = element.findall("address")
                if len(addrs) != 1:
                    stats["params_rejected"] += 1
                    return
                text = (addrs[0].text or "").strip()
                if not text[:2].lower() == "0x":
                    stats["params_rejected"] += 1
                    return
                pid_num = int(text, 16)
                if pid_num < 1 or pid_num > 0xFF or pid_num % 32 == 0:
                    stats["params_rejected"] += 1
                    return
                length_attr, length_ok = _int_attr(element, "length")
                if not length_ok:
                    stats["params_rejected"] += 1
                    return
                addr_len, addr_ok = _int_attr(addrs[0], "length")
                if not addr_ok:
                    stats["params_rejected"] += 1
                    return
                fallback = addr_len if addr_len is not None else (length_attr if length_attr is not None else 1)
                fallback = max(1, min(4, fallback))
                pid_value = pid_num
            else:
                fallback = total
                pid_value = -1
            if conversions is None:
                conv_list = []
            else:
                conv_list = conversions.findall("conversion")
            if not conv_list:
                stats["params_rejected"] += 1
                return
            for c in conv_list:
                stats["conversions"] += 1
                # Keep the raw endian attribute: the Java oracle applies it like
                # the real RomRaider handler (any protocol), the FastECU tool
                # applies it only for SUBUDS exactly like production parseParameter.
                endian_attr = (c.get("endian") or "big").strip().lower()
                records.append({
                    "file": str(path), "protocol": pid, "target": target, "param": element.get("id") or "",
                    "name": element.get("name") or "", "units": c.get("units") or "",
                    "kind": "param", "obd": obd, "subuds": subuds,
                    "type_present": c.get("storagetype") is not None,
                    "type_attr": (c.get("storagetype") or "").strip().lower(),
                    "fallback": fallback, "endian_attr": endian_attr, "bit": bit,
                    "addr_bit": bit,
                    "expr": c.get("expr") if c.get("expr") is not None else "x",
                    "pid": pid_value,
                })

        for group in ("parameters", "switches", "ecuparams"):
            g = pr.find(group)
            if g is None:
                continue
            if subuds and group != "ecuparams":
                continue
            for e in g:
                raw_target = e.get("target", "1").strip()
                if not re.fullmatch(r"[+]?0*[123]", raw_target):
                    stats["params_rejected"] += 1
                    continue
                target = int(raw_target[-1]) & (1 if subuds else 3)
                if not target:
                    stats["params_rejected"] += 1
                    continue
                if group == "parameters" and e.find("depends") is not None:
                    stats["derived"] += 1
                    for module in (1, 2):
                        if target & module:
                            derived_params.append({
                                "file": str(path), "protocol": pid, "element": e,
                                "module": module, "name": e.get("name") or "", "id": e.get("id") or ""})
                    continue
                if group == "switches":
                    add_param(e, None, target, is_switch=True)
                elif group == "ecuparams":
                    for ecu in e.findall("ecu"):
                        add_param(e, ecu, target)
                else:
                    add_param(e, None, target)
    stats["records_by_target"] = {
        label: sum(r["target"] == mask for r in records)
        for mask, label in ((1, "ECU"), (2, "TCU"), (3, "shared"))}
    return records, derived_params, stats


def dependency_keys(rec):
    for module in (1, 2):
        if rec["target"] & module:
            yield rec["file"], rec["protocol"], module, rec["param"]


# ---------------------------------------------------------------------------
# Engine drivers


def build_tools(build, romraider):
    build.mkdir(parents=True, exist_ok=True)
    cpp = build / "fastecu_eval"
    subprocess.run(["g++", "-std=c++11", "-O2", "-Wall", "-Wextra", "-Werror",
                    f"-I{ROOT}", str(HERE / "fastecu_eval.cpp"), "-o", str(cpp)], check=True)
    jep = romraider / "lib" / "common" / "jep.jar"
    if not jep.exists():
        raise SystemExit(f"missing {jep}")
    utils = [romraider / f"src/main/java/com/romraider/util/{n}.java"
             for n in ("JEPUtil", "BitWise", "ByteUtil", "ParamChecker")]
    for u in utils:
        if not u.exists():
            raise SystemExit(f"missing RomRaider source {u}")
    classes = build / "classes"
    classes.mkdir(parents=True, exist_ok=True)
    subprocess.run(["javac", "-nowarn", "-cp", str(jep), "-d", str(classes),
                    *map(str, utils), str(HERE / "RomRaiderEval.java")], check=True)
    return cpp, jep, classes


def run_fastecu(cpp, lines):
    proc = subprocess.run([str(cpp)], input="\n".join(lines).encode(), capture_output=True, check=True)
    out = {}
    for row in proc.stdout.decode().splitlines():
        f = row.split("\t")
        if len(f) >= 5:
            out[(f[0], f[1])] = (f[2], float(f[3]))
    return out


def run_romraider(jep, classes, lines):
    proc = subprocess.run(["java", "-cp", f"{classes}:{jep}", "RomRaiderEval"],
                          input="\n".join(lines).encode(), capture_output=True, check=True)
    out = {}
    for row in proc.stdout.decode().splitlines():
        f = row.split("\t")
        if len(f) >= 4:
            out[(f[0], f[1])] = (f[2], float(f[3]))
    return out


def encode_line(rec, vec_id, raw_hex, expr=None):
    expr = rec["expr"] if expr is None else expr
    return "\t".join([
        rec["recid"], vec_id, rec["kind"],
        "1" if rec.get("type_present") else "0", rec.get("type_attr", ""),
        str(rec.get("fallback", 1)),
        "1" if rec.get("subuds") else "0", "1" if rec.get("obd") else "0",
        rec.get("endian_attr", "big"), str(rec.get("bit", -1)),
        base64.b64encode(expr.encode()).decode(), raw_hex,
    ])


# ---------------------------------------------------------------------------
# Self-test (FastECU side only; CI-safe, no RomRaider tree needed)

SELFTEST = [
    # expr, type_present, type_attr, fallback, subuds, obd, endian, bit, raw, status, value
    ("x/4", True, "uint16", 2, 0, 0, "big", -1, "03e8", "OK", 250.0),
    ("x", False, "", 1, 0, 0, "big", -1, "ff", "OK", 255.0),
    ("x", True, "int8", 1, 0, 0, "big", -1, "ff", "OK", -1.0),
    ("x", True, "int16", 2, 0, 0, "big", -1, "ffff", "OK", -1.0),
    ("x", True, "uint32", 4, 0, 0, "big", -1, "ffffffff", "OK", 4294967295.0),
    ("x", True, "int32", 4, 0, 0, "big", -1, "80000000", "OK", -2147483648.0),
    ("x", True, "float", 4, 0, 0, "big", -1, "3f800000", "OK", 1.0),
    ("x", True, "float", 4, 0, 0, "big", -1, "7f800000", "DECODE_FAIL", None),
    ("(x>>8)&255", True, "uint16", 2, 0, 0, "big", -1, "1234", "OK", 18.0),
    ("x&65535", True, "uint32", 4, 0, 0, "big", -1, "0001869f", "OK", 34463.0),
    ("(x&65535)/256-128", True, "uint32", 4, 0, 0, "big", -1, "00010000", "OK", -128.0),
    ("(x>>16)/32768", True, "uint32", 4, 0, 0, "big", -1, "80000000", "OK", 1.0),
    ("if(x>5,1,0)", True, "uint8", 1, 0, 0, "big", -1, "0a", "OK", 1.0),
    ("x%7", True, "uint8", 1, 0, 0, "big", -1, "0a", "OK", 3.0),
    ("(-x)%3", True, "uint8", 1, 0, 0, "big", -1, "0a", "OK", -1.0),
    ("0x10+x", True, "uint8", 1, 0, 0, "big", -1, "01", "OK", 17.0),
    ("x^4", True, "uint8", 1, 0, 0, "big", -1, "0a", "OK", 14.0),  # FastECU: XOR, JEP: power
    ("BitWise(1,x,1)", True, "uint8", 1, 0, 0, "big", -1, "01", "EXPR_REJECTED", None),
    ("unsupported(x)", True, "uint8", 1, 0, 0, "big", -1, "01", "EXPR_REJECTED", None),
    ("x/0", True, "uint8", 1, 0, 0, "big", -1, "01", "EXPR_REJECTED", None),
    ("x/(x-100)", True, "uint8", 1, 0, 0, "big", -1, "64", "EXPR_FAIL", None),
    ("x", True, "uint16", 4, 0, 0, "big", -1, "0001", "CONVERT_SKIPPED", None),
    ("x", True, "uint24", 3, 0, 0, "big", -1, "010203", "OK", 66051.0),
    ("x", True, "float", 4, 1, 0, "little", -1, "0000803f", "OK", 1.0),
    ("x", True, "uint16", 2, 1, 0, "little", -1, "e803", "OK", 1000.0),
    ("x", True, "uint8", 1, 0, 0, "big", 3, "08", "OK", 1.0),  # <address bit=3>: 0x08&8 -> 1 (RomRaider)
    ("x", True, "uint8", 1, 0, 0, "big", 3, "07", "OK", 0.0),  # bit 3 clear in 0x07 -> 0
    ("(x>>6)&1", True, "uint8", 1, 0, 0, "big", -1, "c0", "OK", 1.0),
]


def selftest():
    import tempfile
    with tempfile.TemporaryDirectory() as td:
        build = Path(td)
        fixture = build / "targets.xml"
        fixture.write_text("""<logger><protocols>
          <protocol id="SSM"><parameters>
            <parameter id="P" name="Engine"><address>0x01</address>
              <conversions><conversion expr="x"/></conversions></parameter>
            <parameter id="P" name="Gear" target="2"><address>0x02</address>
              <conversions><conversion expr="x+1"/></conversions></parameter>
            <parameter id="D" name="Both" target="3"><depends/></parameter>
          </parameters><switches>
            <switch id="S" name="Shared" target="3" byte="01" bit="0"/>
            <switch id="T" name="Transmission" target="2" byte="02" bit="1"/>
            <switch id="Bad" name="Invalid" target="5" byte="03" bit="2"/>
          </switches></protocol>
          <protocol id="OBD"><parameters>
            <parameter id="O" name="Gear" target="2"><address>0x0C</address>
              <conversions><conversion expr="x"/></conversions></parameter>
          </parameters></protocol>
          <protocol id="SUBUDS"><ecuparams><ecuparam id="U" name="Invalid" target="2">
            <ecu id="1234567890"><address>0x123456</address></ecu>
          </ecuparam></ecuparams></protocol>
        </protocols></logger>""", encoding="utf-8")
        rows, derived, stats = extract_records(fixture)
        assert stats["records_by_target"] == {"ECU": 1, "TCU": 3, "shared": 1}, stats
        assert stats["params_rejected"] == 2
        assert [d["module"] for d in derived] == [1, 2]
        assert set(dependency_keys(rows[0])).isdisjoint(dependency_keys(rows[1]))
        assert len(list(dependency_keys(rows[2]))) == 2
        print("Module targets and dependency isolation: PASS")
        subprocess.run(["g++", "-std=c++11", "-O2", "-Wall", "-Wextra", "-Werror",
                        f"-I{ROOT}", str(HERE / "fastecu_eval.cpp"), "-o", str(build / "fastecu_eval")],
                       check=True)
        lines = []
        for i, (expr, tp, ta, fb, sub, obd, endian, bit, raw, _, _) in enumerate(SELFTEST):
            rec = {"recid": f"s{i}", "kind": "param", "type_present": bool(tp), "type_attr": ta,
                   "fallback": fb, "subuds": bool(sub), "obd": bool(obd), "endian_attr": endian, "bit": bit,
                   "expr": expr}
            lines.append(encode_line(rec, "v0", raw))
        # The unique contracts behind the ROMRAIDER_PARSE_FAIL
        # comparisons, cross-checked against the independent Python reference
        # on deterministic harness vectors (boundary set + seeded sample).
        vectors = build_vectors()
        ref_expect = []
        for j, (expr, (width, compute)) in enumerate(sorted(reference_contracts().items())):
            raws = vectors[f"w{width}"]
            for raw in raws[:24] + raws[24::10]:
                rec = {"recid": f"ref{j}", "kind": "param", "type_present": True,
                       "type_attr": "uint16" if width == 2 else "uint32",
                       "fallback": width, "subuds": False, "obd": False,
                       "endian_attr": "big", "bit": -1, "expr": expr}
                lines.append(encode_line(rec, raw, raw))
                ref_expect.append((f"ref{j}", raw, compute(int(raw, 16))))
        proc = subprocess.run([str(build / "fastecu_eval")], input="\n".join(lines).encode(),
                              capture_output=True, check=True)
        results = {}
        for row in proc.stdout.decode().splitlines():
            f = row.split("\t")
            results[(f[0], f[1])] = (f[2], float(f[3]))
        failures = 0
        for i, (expr, *_rest, status, value) in enumerate(SELFTEST):
            got_status, got_value = results.get((f"s{i}", "v0"), ("MISSING", 0.0))
            ok = got_status == status and (value is None or math.isclose(got_value, value, rel_tol=1e-12, abs_tol=1e-12))
            if not ok:
                failures += 1
                print(f"FAIL s{i} {expr!r}: expected {status} {value}, got {got_status} {got_value}")
        for recid, raw, expected in ref_expect:
            got_status, got_value = results.get((recid, raw), ("MISSING", 0.0))
            if not (got_status == "OK" and math.isclose(got_value, expected, rel_tol=1e-12, abs_tol=1e-12)):
                failures += 1
                print(f"FAIL {recid} raw={raw}: expected reference {expected}, got {got_status} {got_value}")
        # Oracle applicability is pure Python classification;
        # check it without the Java or FastECU engines.
        applicability_cases = [
            ({"kind": "switch"}, True),
            ({"kind": "param", "type_present": False}, True),
            ({"kind": "param", "type_present": False, "width": 2, "endian_attr": "little"}, False),
            ({"kind": "param", "type_present": False, "width": 2, "endian_attr": "little", "subuds": True}, True),
            ({"kind": "param", "type_present": False, "fallback": 3, "width": 3}, False),
            ({"kind": "param", "type_present": True, "type_attr": "uint16", "width": 2}, True),
            ({"kind": "param", "type_present": True, "type_attr": "int8", "width": 1}, True),
            ({"kind": "param", "type_present": True, "type_attr": "float", "width": 4}, True),
            ({"kind": "param", "type_present": True, "type_attr": "uint16", "width": 2, "endian_attr": "little", "subuds": True}, True),
            ({"kind": "param", "type_present": True, "type_attr": "uint24", "width": 3}, False),
            ({"kind": "param", "type_present": True, "type_attr": "uint16", "width": 3}, False),
            ({"kind": "param", "type_present": True, "type_attr": "float32", "width": 4}, False),
            ({"kind": "param", "type_present": True, "type_attr": "bogus", "width": 0}, False),
            ({"kind": "param", "type_present": True, "type_attr": "", "width": 2}, False),
            ({"kind": "param", "type_present": True, "type_attr": "uint16", "width": 2, "endian_attr": "little"}, False),
        ]
        for rec, expected in applicability_cases:
            got, reason = oracle_applicability(rec)
            if got != expected:
                failures += 1
                print(f"FAIL applicability {rec}: expected {expected}, got {got} ({reason})")
        if failures:
            raise SystemExit(f"SELFTEST FAILURES: {failures}")
        print(f"PASS: formula_compare selftest ({len(SELFTEST)} fixtures + "
              f"{len(ref_expect)} independent reference vectors + "
              f"{len(applicability_cases)} oracle-applicability cases, FastECU side)")


# ---------------------------------------------------------------------------
# Oracle verification (mirror vs the real EcuParameterConvertorImpl)

VERIFY_STUBS = {
    # The real Settings class drags in the whole application; the converter
    # only needs its nested Endian enum. GaugeMinMax and the convertor classes
    # themselves are compiled from the real RomRaider sources.
    "com/romraider/Settings.java": """package com.romraider;
public class Settings { public enum Endian { BIG, LITTLE } }
""",
}

VERIFY_DRIVER = r"""
import com.romraider.logger.ecu.definition.EcuParameterConvertorImpl;
import com.romraider.logger.ecu.definition.EcuSwitchConvertorImpl;
import com.romraider.Settings;
import com.romraider.logger.ecu.ui.handler.dash.GaugeMinMax;
import java.util.HashMap;

public class VerifyOracle {
    public static void main(String[] args) {
        String[] types = {null, "uint8", "int8", "uint16", "int16", "uint32", "int32", "float", "uint24", "bogus", ""};
        String[] exprs = {"x", "x/4", "if(x>5,1,0)", "x%7", "(-x)%3", "x*1.5+0.25"};
        int[] bits = {-1, 0, 7, 31};
        byte[][] samples = {
            {0}, {(byte)0xff}, {0x7f}, {(byte)0x80},
            {0, 1}, {(byte)0x7f, (byte)0xff}, {(byte)0x80, 0}, {(byte)0xff, (byte)0xff}, {0x12, 0x34},
            {0, 0, 1}, {(byte)0x80, 0, 0}, {(byte)0xff, (byte)0xff, (byte)0xff},
            {0, 0, 0, 1}, {(byte)0x80, 0, 0, 0}, {(byte)0xff, (byte)0xff, (byte)0xff, (byte)0xff},
            {(byte)0x3f, (byte)0x80, 0, 0}, {(byte)0x7f, (byte)0x80, 0, 0},
        };
        int checked = 0, passed = 0, deviations = 0;
        for (String type : types) for (String expr : exprs) for (int bit : bits)
            for (Settings.Endian endian : Settings.Endian.values()) for (byte[] bytes : samples) {
                checked++;
                EcuParameterConvertorImpl real = new EcuParameterConvertorImpl(
                        "u", expr, "0.00", bit, type, endian, new HashMap<>(), new GaugeMinMax(0, 1, 1));
                double realValue;
                String realError = null;
                try {
                    realValue = real.convert(bytes);
                } catch (RuntimeException e) {
                    realValue = 0;
                    realError = e.getClass().getSimpleName();
                }
                double mirror = RomRaiderEval.convertMirror(bytes, bit,
                        type == null ? "uint8" : type, endian == Settings.Endian.LITTLE, expr);
                String mirrorStatus = RomRaiderEval.lastStatus;
                boolean ok;
                if (realError != null) {
                    // Documented deviation: the harness classifies escaping exceptions.
                    ok = mirrorStatus.startsWith("ROMRAIDER_ERROR");
                    deviations++;
                } else {
                    ok = realValue == mirror ? true : (Double.isNaN(realValue) && Double.isNaN(mirror));
                }
                if (ok) passed++;
                else System.out.println("DIFF type=" + type + " expr=" + expr + " bit=" + bit
                        + " endian=" + endian + " bytes=" + java.util.Arrays.toString(bytes)
                        + " real=" + realValue + (realError != null ? " err=" + realError : "")
                        + " mirror=" + mirror + " status=" + mirrorStatus);
            }
        for (int bit = 0; bit <= 7; bit++) for (int b = 0; b < 256; b++) {
            checked++;
            EcuSwitchConvertorImpl real = new EcuSwitchConvertorImpl(bit, null, "u");
            double realValue = real.convert(new byte[]{(byte) b});
            double mirror = RomRaiderEval.switchMirror(new byte[]{(byte) b}, bit);
            if (realValue == mirror) passed++;
            else System.out.println("SWITCH DIFF bit=" + bit + " byte=" + b + " real=" + realValue + " mirror=" + mirror);
        }
        System.out.println("VERIFY checked=" + checked + " passed=" + passed
                + " documentedDeviationCases=" + deviations);
        if (passed != checked) System.exit(1);
    }
}
"""


def verify_oracle(romraider, build):
    import tempfile
    build = build or Path(tempfile.gettempdir()) / "fasteucu-formula-compare-build"
    build.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as td:
        stub_dir = Path(td) / "stubs"
        for rel, text in VERIFY_STUBS.items():
            p = stub_dir / rel
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_text(text)
        driver = stub_dir / "VerifyOracle.java"
        driver.write_text(VERIFY_DRIVER)
        jep = romraider / "lib" / "common" / "jep.jar"
        classes = build / "verify-classes"
        classes.mkdir(parents=True, exist_ok=True)
        sources = [str(romraider / "src/main/java/com/romraider/logger/ecu/definition/EcuParameterConvertorImpl.java"),
                   str(romraider / "src/main/java/com/romraider/logger/ecu/definition/EcuSwitchConvertorImpl.java"),
                   str(romraider / "src/main/java/com/romraider/logger/ecu/definition/EcuDataConvertor.java"),
                   str(romraider / "src/main/java/com/romraider/logger/ecu/definition/xml/ConverterMaxMinDefaults.java"),
                   str(romraider / "src/main/java/com/romraider/logger/ecu/ui/handler/dash/GaugeMinMax.java"),
                   *[str(romraider / f"src/main/java/com/romraider/util/{n}.java")
                     for n in ("JEPUtil", "BitWise", "ByteUtil", "ParamChecker")],
                   str(HERE / "RomRaiderEval.java"), str(driver),
                   str(stub_dir / "com/romraider/Settings.java")]
        subprocess.run(["javac", "-nowarn", "-cp", str(jep), "-d", str(classes), *sources], check=True)
        proc = subprocess.run(["java", "-cp", f"{classes}:{jep}", "VerifyOracle"], capture_output=True)
        out = proc.stdout.decode()
        print(out.strip())
        if proc.returncode != 0:
            print(proc.stderr.decode()[-2000:])
            raise SystemExit("ORACLE VERIFICATION FAILED")
        print("PASS: RomRaiderEval mirror matches the real EcuParameterConvertorImpl/EcuSwitchConvertorImpl")


# ---------------------------------------------------------------------------
# Main comparison


def git_head(path):
    try:
        return subprocess.run(["git", "-C", str(path), "rev-parse", "HEAD"],
                              capture_output=True, text=True, check=True).stdout.strip()
    except Exception:
        return "unknown"


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--v370", type=Path, help="logger_METRIC_EN_v370.xml path")
    ap.add_argument("--jengacat", type=Path, action="append", default=[],
                    help="Jengacat definition file or directory (repeatable)")
    ap.add_argument("--romraider", type=Path, default=Path("/home/user/work/romraider"),
                    help="RomRaider source tree (default: /home/user/work/romraider)")
    ap.add_argument("--out", type=Path, default=Path("REPORT-formula-compare.md"))
    ap.add_argument("--json", type=Path, default=None)
    ap.add_argument("--build", type=Path, default=None,
                    help="build directory (default: <system temp>/fasteucu-formula-compare-build)")
    ap.add_argument("--selftest", action="store_true")
    ap.add_argument("--verify-oracle", action="store_true")
    args = ap.parse_args()

    if args.selftest:
        selftest()
        return 0
    if args.verify_oracle:
        verify_oracle(args.romraider, args.build)
        return 0
    if not args.v370:
        ap.error("--v370 is required (or use --selftest)")

    files = [args.v370]
    for j in args.jengacat:
        if j.is_dir():
            files += sorted(j.glob("*.xml"))
        else:
            files.append(j)
    files = [f for f in files if f.exists()]
    if not files:
        raise SystemExit("no definition files found")

    vectors = build_vectors()
    all_records, all_stats, derived_params = [], [], []
    for f in files:
        records, derived, stats = extract_records(f)
        all_records += records
        derived_params += derived
        all_stats.append(stats)

    # Deduplicate conversion signatures; keep coverage lists.
    # all_records (every extracted record, pre-dedup) stays available for the
    # calculated-channel dependency index below.
    signatures = {}
    for rec in all_records:
        key = sig_key(rec)
        sig = signatures.get(key)
        if sig is None:
            rec["recid"] = f"r{len(signatures)}"
            rec["coverage"] = []
            signatures[key] = rec
        rec["recid"] = signatures[key]["recid"]
        signatures[key]["coverage"].append((rec["file"], rec["protocol"], rec["param"], rec["units"], rec["target"]))
    records = list(signatures.values())

    # Assign RAW vectors and record-level production skips.
    for rec in records:
        rec["vecids"] = {}
        width, signed, is_float = resolve_storage(rec["type_present"], rec["type_attr"], rec["fallback"])
        rec["width"], rec["is_float"] = width, is_float
        endian_invalid = rec["subuds"] and rec["endian_attr"] not in ("big", "little")
        wire_skip = False
        if rec["obd"] and rec.get("pid", -1) >= 0:
            wire = obd_wire_width(rec["pid"], width if width else 1)
            wire_skip = wire < width
        record_skip = endian_invalid or wire_skip or width == 0 or (
            not rec["obd"] and width != rec["fallback"])
        if record_skip or rec["kind"] == "switch":
            raws = ["00"] if record_skip else vectors["w1"]
        else:
            raws = vectors["float"] if is_float else vectors[f"w{width}"]
        rec["raws"] = raws
        rec["record_skip"] = record_skip

    lines, rec_of = [], {}
    for rec in records:
        rec_of[rec["recid"]] = rec
        if rec["record_skip"]:
            lines.append(encode_line(rec, "v0", "00"))
            rec["vecids"]["v0"] = "00"
            continue
        for i, raw in enumerate(rec["raws"]):
            vid = f"v{i:04d}"
            rec["vecids"][vid] = raw
            lines.append(encode_line(rec, vid, raw))

    build = args.build or Path(tempfile.gettempdir()) / "fasteucu-formula-compare-build"
    cpp, jep, classes = build_tools(build, args.romraider)
    fastecu = run_fastecu(cpp, lines)
    romraider = run_romraider(jep, classes, lines)

    # --- calculated (derived) channels -------------------------------------
    # Expansion mirrors parseCalculated() fragments and the calculateRows()
    # substitution "(" + value + ")". Dependency values come from the oracle
    # first pass, so both engines evaluate the identical expanded expression;
    # dependency correctness itself is covered by the main comparison.
    # The dependency index covers every extracted record (pre-dedup): values
    # point at the deduplicated twins that carry recid/vectors, while unit
    # matching uses the original record's units, exactly like production
    # parseCalculated() binds [id:units] references.
    dep_index = {}
    for rec in all_records:
        twin = signatures[sig_key(rec)]
        for key in dependency_keys(rec):
            dep_index.setdefault(key, []).append(("rec", twin, rec["units"]))

    def vec_id_for(rec, raw):
        for vid, r in rec["vecids"].items():
            if r == raw:
                return vid
        return None

    def pick_dep(cands, units):
        for entry in cands:
            kind, obj = entry[0], entry[1]
            entry_units = entry[2] if len(entry) > 2 else obj["units"]
            if units is None or entry_units == units:
                return (kind, obj)
        # Production rejects the whole calculated parameter when a declared
        # unit is missing; never silently substitute another unit.
        return None

    # Phase A: skeletons, so a later calculated channel can reference an
    # earlier one exactly like production parseCalculated() does.
    derived_defs = []
    derived_by_key = {}
    tuple_count = 64
    for d in derived_params:
        element = d["element"]
        depends = element.find("depends")
        declared = {r.get("parameter") for r in depends.findall("ref")} if depends is not None else set()
        convs = element.find("conversions")
        if convs is None:
            continue
        for c in convs.findall("conversion"):
            expr = c.get("expr")
            if not expr or len(expr) > 256:
                continue
            defn = {"recid": f"d{len(derived_defs)}", "kind": "derived", "file": d["file"],
                    "protocol": d["protocol"], "target": d["module"],
                    "param": d["id"], "name": d["name"], "units": c.get("units") or "",
                    "expr": expr, "fragments": [], "tokens": [], "tuples": {}}
            tokens, fragments, pos, bad = [], [], 0, False
            for m in DERIVED_TOKEN.finditer(expr):
                rid = m.group(1) or m.group(3)
                units = m.group(2)
                if rid not in declared:
                    bad = True
                    break
                cands = dep_index.get((d["file"], d["protocol"], d["module"], rid), []) + \
                    derived_by_key.get((d["file"], d["protocol"], d["module"], rid), [])
                chosen = pick_dep(cands, units)
                if chosen is None:
                    bad = True
                    break
                if chosen[0] == "rec" and chosen[1]["record_skip"]:
                    bad = True
                    break
                tokens.append(chosen)
                fragments.append(expr[pos:m.start()])
                pos = m.end()
            if bad or not tokens:
                continue
            fragments.append(expr[pos:])
            defn["fragments"], defn["tokens"] = fragments, tokens
            derived_defs.append(defn)
            derived_by_key.setdefault((d["file"], d["protocol"], d["module"], d["id"]), []).append(("def", defn))

    # Phase B: rounds. A def runs when every calculated dependency already has
    # oracle values; dependency values always come from the oracle so both
    # engines expand the identical expression.
    derived_fastecu, derived_romraider = {}, {}
    derived_jobs = []
    derived_dep_fail = 0
    processed = set()
    pending = derived_defs
    for _round in range(len(derived_defs) + 1):
        ready = [d for d in pending
                 if all(kind == "rec" or obj["recid"] in processed for kind, obj in d["tokens"])]
        if not ready:
            break
        round_lines = []
        for d in ready:
            for t in range(tuple_count):
                values, ok = [], True
                for kind, obj in d["tokens"]:
                    if kind == "rec":
                        raws = obj["raws"]
                        raw = raws[t % len(raws)]
                        vid = vec_id_for(obj, raw)
                        status, value = romraider.get((obj["recid"], vid), ("MISSING", 0.0))
                    else:
                        status, value = derived_romraider.get((obj["recid"], f"t{t:03d}"), ("MISSING", 0.0))
                    if status != "OK":
                        ok = False
                        break
                    values.append(value)
                if not ok:
                    derived_dep_fail += 1
                    continue
                expanded = d["fragments"][0]
                for j, value in enumerate(values):
                    expanded += "(" + ("%.17g" % value) + ")" + d["fragments"][j + 1]
                drec = {"recid": d["recid"], "kind": "derived", "expr": expanded,
                        "type_present": False, "type_attr": "", "fallback": 1, "subuds": False,
                        "obd": False, "endian_attr": "big", "bit": -1}
                vid = f"t{t:03d}"
                d["tuples"][vid] = expanded
                round_lines.append(encode_line(drec, vid, ""))
                derived_jobs.append((d, vid))
        if round_lines:
            derived_fastecu.update(run_fastecu(cpp, round_lines))
            derived_romraider.update(run_romraider(jep, classes, round_lines))
        for d in ready:
            processed.add(d["recid"])
        pending = [d for d in pending if d["recid"] not in processed]
    derived_cycle = len(pending)

    # --- classification ----------------------------------------------------
    categories = {}
    details = {}
    kind_counts = {}
    REPORTABLE = ("MISMATCH", "DERIVED_MISMATCH", "ROMRAIDER_PARSE_FAIL",
                  "ROMRAIDER_NAN_ZERO", "ROMRAIDER_ERROR", "FASTECU_EXPR_REJECTED",
                  "FASTECU_CONVERT_SKIPPED", "FASTECU_ENDIAN_INVALID", "FASTECU_DECODE_FAIL",
                  "FASTECU_EXPR_FAIL", "FASTECU_OTHER", "EXPR_FAIL_VS_ROMRAIDER_OK",
                  "BOTH_REJECT", "DERIVED_REJECT", "DERIVED_CYCLE",
                  "REFERENCE_MATCH", "REFERENCE_MISMATCH", "REFERENCE_UNVERIFIED",
                  "ORACLE_NOT_APPLICABLE")

    def add(category, rec, vec, extra=None):
        categories[category] = categories.get(category, 0) + 1
        kind = rec.get("kind", "param")
        kind_counts.setdefault(category, {}).setdefault(kind, 0)
        kind_counts[category][kind] += 1
        if category in REPORTABLE:
            details.setdefault(category, []).append(
                {"recid": rec["recid"], "kind": kind, "file": rec["file"],
                 "protocol": rec["protocol"], "target": rec["target"],
                 "param": rec["param"], "name": rec["name"],
                 "units": rec["units"], "expr": rec["expr"], "vec": vec,
                 "coverage": rec.get("coverage", []), "extra": extra})

    for rec in records:
        if rec["record_skip"]:
            fe = fastecu.get((rec["recid"], "v0"), ("?", 0))[0]
            cat = {"EXPR_REJECTED": "FASTECU_EXPR_REJECTED", "CONVERT_SKIPPED": "FASTECU_CONVERT_SKIPPED",
                   "DECODE_FAIL": "FASTECU_DECODE_FAIL", "EXPR_FAIL": "FASTECU_EXPR_FAIL"}.get(fe, "FASTECU_OTHER")
            if rec["subuds"] and rec["endian_attr"] not in ("big", "little"):
                cat = "FASTECU_ENDIAN_INVALID"
            add(cat, rec, "v0", {"fastecu": fe})
            continue
        # Records the oracle cannot represent faithfully are
        # excluded from the numeric comparison instead of producing a vacuous
        # match or a false mismatch.
        applicable, reason = oracle_applicability(rec)
        if not applicable:
            add("ORACLE_NOT_APPLICABLE", rec, "v0", {"reason": reason})
            continue
        for vid, raw in rec["vecids"].items():
            fe_status, fe_value = fastecu.get((rec["recid"], vid), ("MISSING", 0.0))
            rr_status, rr_value = romraider.get((rec["recid"], vid), ("MISSING", 0.0))
            fe_ok, rr_ok = fe_status == "OK", rr_status == "OK"
            # Records with <address bit="N"> are no longer set aside: production
            # now applies the same single-bit test as RomRaider, so they are
            # checked for real numeric agreement like every other conversion. A
            # divergence here is a genuine MISMATCH and fails the verdict.
            if fe_ok and rr_ok:
                cat = "MATCH" if close(fe_value, rr_value) else "MISMATCH"
                add(cat, rec, vid, {"fastecu": fe_value, "romraider": rr_value,
                                    "bit": rec.get("addr_bit", -1)})
            elif fe_ok and not rr_ok:
                if rr_status == "ROMRAIDER_PARSE_FAIL":
                    # JEP cannot parse these C-style expressions,
                    # so the comparison has no oracle. Check FastECU against
                    # the independent Python reference for the known contracts;
                    # anything else stays explicitly unverified.
                    ref = reference_value(rec, raw)
                    cat = ("REFERENCE_MATCH" if ref is not None and close(fe_value, ref)
                           else "REFERENCE_MISMATCH" if ref is not None
                           else "REFERENCE_UNVERIFIED")
                    add(cat, rec, vid, {"fastecu": fe_value, "reference": ref,
                                        "romraider_status": rr_status})
                else:
                    cat = {"ROMRAIDER_NAN_ZERO": "ROMRAIDER_NAN_ZERO"}.get(rr_status, "ROMRAIDER_ERROR")
                    add(cat, rec, vid, {"fastecu": fe_value, "romraider_status": rr_status})
            elif rr_ok and not fe_ok:
                is_nonfinite = rec["is_float"] and raw in ("7f800000", "ff800000", "7fc00000")
                cat = ("NONFINITE_INPUT" if is_nonfinite else
                       {"EXPR_REJECTED": "FASTECU_EXPR_REJECTED",
                        "CONVERT_SKIPPED": "FASTECU_CONVERT_SKIPPED",
                        "DECODE_FAIL": "FASTECU_DECODE_FAIL",
                        "EXPR_FAIL": "EXPR_FAIL_VS_ROMRAIDER_OK"}.get(fe_status, "FASTECU_OTHER"))
                add(cat, rec, vid, {"romraider": rr_value, "fastecu_status": fe_status})
            else:
                is_nonfinite = rec["is_float"] and raw in ("7f800000", "ff800000", "7fc00000")
                cat = "NONFINITE_INPUT" if is_nonfinite else "BOTH_REJECT"
                add(cat, rec, vid, {"fastecu_status": fe_status, "romraider_status": rr_status})

    derived_match = derived_mismatch = derived_other = 0
    for d, vid in derived_jobs:
        fe_status, fe_value = derived_fastecu.get((d["recid"], vid), ("MISSING", 0.0))
        rr_status, rr_value = derived_romraider.get((d["recid"], vid), ("MISSING", 0.0))
        if fe_status == "OK" and rr_status == "OK":
            if close(fe_value, rr_value):
                derived_match += 1
            else:
                derived_mismatch += 1
                add("DERIVED_MISMATCH", d, vid, {"fastecu": fe_value, "romraider": rr_value})
        else:
            derived_other += 1
            add("DERIVED_REJECT", d, vid, {"fastecu_status": fe_status, "romraider_status": rr_status})

    mismatch = (categories.get("MISMATCH", 0) + categories.get("DERIVED_MISMATCH", 0)
                + categories.get("REFERENCE_MISMATCH", 0))
    verdict = "PASS" if mismatch == 0 else "FAIL"

    # --- report -------------------------------------------------------------
    lines_out = []
    w = lines_out.append
    w("# FastECU vs RomRaider conversion comparison")
    w("")
    w(f"Verdict: **{verdict}** | unexpected mismatches: {mismatch}")
    w("")
    w("Only MISMATCH, DERIVED_MISMATCH and REFERENCE_MISMATCH fail the numeric verdict. "
      "Review rejected, skipped and unverified cases separately.")
    w("")
    w("## Environment")
    w("")
    w(f"- FastECU revision: `{git_head(ROOT)}`")
    w(f"- RomRaider tree: `{args.romraider}` revision `{git_head(args.romraider)}`")
    w("- Engines: FastECU `ecu_logger_core.h` (production storage/decode/Expression) vs "
      "real `JEPUtil`/`BitWise` + jep.jar")
    w(f"- RAW vectors: seed {SEED}; w1=256, w2={len(vectors['w2'])}, w3={len(vectors['w3'])}, "
      f"w4={len(vectors['w4'])}, float={len(vectors['float'])} (incl. inf/-inf/NaN)")
    w("")
    w("## Definition files")
    w("")
    w("| File | SHA-256 (first 16) | Records (ECU / TCU / shared) | Switches | Calculated | Rejected params |")
    w("|---|---|---|---|---|---|")
    for s in all_stats:
        counts = s["records_by_target"]
        w(f"| {Path(s['file']).name} | {sha256(s['file'])[:16]} | "
          f"{counts['ECU']} / {counts['TCU']} / {counts['shared']} | "
          f"{s['switches']} | {s['derived']} | {s['params_rejected']} |")
    w("")
    oos = {}
    for s in all_stats:
        for k, v in s["out_of_scope"].items():
            oos[k] = oos.get(k, 0) + v
    if oos:
        w(f"Out of scope (not loaded by FastECU): {', '.join(f'{k}={v}' for k, v in sorted(oos.items()))}")
        w("")
    w("## Categories")
    w("")
    w("| Category | Count | Meaning |")
    w("|---|---|---|")
    meanings = {
        "MATCH": "within tolerance on identical RAW data (relative 1e-9, absolute 1e-12)",
        "MISMATCH": "both engines computed different numbers (unexpected)",
        "FASTECU_EXPR_REJECTED": "FastECU load-time acceptance rejects the expression (conversion not loaded)",
        "FASTECU_CONVERT_SKIPPED": "production parseParameter skips the conversion (width/endian rules)",
        "FASTECU_ENDIAN_INVALID": "SUBUDS conversion with an endian value FastECU rejects",
        "FASTECU_DECODE_FAIL": "FastECU decode rejects the RAW bytes (e.g. non-finite float)",
        "ROMRAIDER_PARSE_FAIL": "JEP cannot parse the expression; stock RomRaider shows 0",
        "ROMRAIDER_NAN_ZERO": "RomRaider maps a non-finite result to 0",
        "ROMRAIDER_ERROR": "exception escaped the RomRaider conversion",
        "EXPR_FAIL_VS_ROMRAIDER_OK": "FastECU expression fails for this value while RomRaider computes (e.g. division by zero)",
        "NONFINITE_INPUT": "RAW float is inf/NaN: FastECU rejects the sample, RomRaider shows 0",
        "BOTH_REJECT": "both engines fail for this value (e.g. division by zero at RAW=0): FastECU invalidates the sample, RomRaider shows 0",
        "DERIVED_REJECT": "the expanded calculated formula divides by zero for the sampled dependency values: FastECU invalidates the sample, RomRaider computes through IEEE-754 (Inf/NaN shown as 0)",
        "DERIVED_CYCLE": "circular or too deep calculated-channel reference (not compared)",
        "FASTECU_OTHER": "unexpected FastECU status",
        "REFERENCE_MATCH": "FastECU agrees with the independent Python reference value for this contract",
        "REFERENCE_MISMATCH": "FastECU disagrees with the independent Python reference (unexpected)",
        "REFERENCE_UNVERIFIED": "JEP cannot parse this expression and no independent reference contract covers it",
        "ORACLE_NOT_APPLICABLE": "the record is outside the oracle's faithful range (storage type the oracle misreads, 24-bit width, or a non-SUBUDS little-endian row that FastECU reads big-endian); excluded from the numeric comparison",
    }
    for cat in sorted(categories, key=lambda k: (-categories[k], k)):
        w(f"| {cat} | {categories[cat]} | {meanings.get(cat, '')} |")
    w("")
    excl = categories.get("ORACLE_NOT_APPLICABLE", 0)
    if excl:
        w(f"ORACLE_NOT_APPLICABLE excludes {excl} record(s) from the numeric "
          "comparison (no faithful oracle); they are listed below and are NOT "
          "counted as verified coverage.")
        w("")
    w("## Calculated (depends) channels")
    w("")
    w(f"Expanded expressions evaluated on both engines: match {derived_match}, "
      f"mismatch {derived_mismatch}, dependency not computable {derived_dep_fail}, "
      f"other rejects {categories.get('DERIVED_REJECT', 0)}, "
      f"unresolved/cyclic {derived_cycle}.")
    w("")
    w("## Category breakdown by record kind")
    w("")
    w("| Category | param | switch | derived |")
    w("|---|---|---|---|")
    for cat in sorted(categories, key=lambda k: (-categories[k], k)):
        kinds = kind_counts.get(cat, {})
        w(f"| {cat} | {kinds.get('param', 0)} | {kinds.get('switch', 0)} | {kinds.get('derived', 0)} |")
    w("")

    def itemize(cat, limit=250):
        items = details.get(cat)
        if not items:
            return
        w(f"## {cat} ({categories[cat]} vector comparisons)")
        w("")
        seen = set()
        for item in items:
            if item["recid"] in seen:
                continue
            seen.add(item["recid"])
            coverage = item["coverage"]
            if coverage:
                where = f"{len(coverage)} definitions, e.g. " + ", ".join(
                    f"{Path(c[0]).name} [{c[1]} target={c[4]}] {c[2]}" for c in coverage[:3])
            else:
                where = f"{Path(item['file']).name} [{item['protocol']} target={item['target']}] {item['param']}"
            extra = item["extra"] or {}
            parts = []
            if "fastecu" in extra:
                parts.append(f"FastECU={extra['fastecu']!r}")
            if "romraider" in extra:
                parts.append(f"RomRaider={extra['romraider']!r}")
            if extra.get("reference") is not None:
                parts.append(f"reference={extra['reference']!r}")
            if "fastecu_status" in extra:
                parts.append(f"FastECU={extra['fastecu_status']}")
            if "romraider_status" in extra:
                parts.append(f"RomRaider={extra['romraider_status']}")
            if extra.get("reason"):
                parts.append(f"reason={extra['reason']}")
            values = (" | " + ", ".join(parts)) if parts else ""
            w(f"- {where} | {item['name']!r} units={item['units']!r} "
              f"expr=`{item['expr']}`{values}")
            if len(seen) >= limit:
                w(f"- ... {categories[cat]} total vector comparisons, {limit} records shown")
                break
        w("")

    if mismatch:
        w("## Mismatches (must be fixed)")
        w("")
        for cat in ("MISMATCH", "DERIVED_MISMATCH", "REFERENCE_MISMATCH"):
            itemize(cat)
    for cat in ("REFERENCE_MATCH", "REFERENCE_UNVERIFIED", "ROMRAIDER_PARSE_FAIL",
                "FASTECU_EXPR_REJECTED", "FASTECU_CONVERT_SKIPPED", "FASTECU_ENDIAN_INVALID",
                "FASTECU_DECODE_FAIL", "EXPR_FAIL_VS_ROMRAIDER_OK", "ROMRAIDER_NAN_ZERO",
                "ROMRAIDER_ERROR", "BOTH_REJECT", "DERIVED_REJECT", "FASTECU_EXPR_FAIL",
                "FASTECU_OTHER", "ORACLE_NOT_APPLICABLE"):
        itemize(cat)
    w("## Known intentional deviations (documented, not failures)")
    w("")
    w("- v370 OBD rewrites applied by production `parseParameter` "
      "(ecu_logger_definitions.h: PID1b `(x>>24)&127`, wideband `(x>>16)/32768[*14.64]`); "
      "asserted by tests/ecu_logger/xml_test.cpp. The core-layer comparison above uses the "
      "literal XML expressions on both sides.")
    w("- FastECU rejects non-finite samples; RomRaider maps them to 0.")
    w("- ROMRAIDER_PARSE_FAIL comparisons carry no JEP oracle. Every")
    w("  comparison of a known contract (the four unique expressions behind those")
    w("  comparisons) is cross-checked against an independent Python reference value")
    w("  (REFERENCE_MATCH/MISMATCH), and any other parse-fail expression is reported")
    w("  as REFERENCE_UNVERIFIED instead of passing silently.")
    w("- FastECU `^` is XOR, JEP `^` is power; neither v370 nor the Jengacat files use `^`.")
    w("- 24-bit storage: FastECU decodes it, RomRaider's converter reads 0 (capacity 3 is "
      "not handled by its switch).")
    w("")
    w("## Reproduce")
    w("")
    w("```bash")
    w("python3 tests/ecu_logger/formula_compare/run_compare.py --selftest")
    w("python3 tests/ecu_logger/formula_compare/run_compare.py --verify-oracle --romraider <romraider>")
    w("python3 tests/ecu_logger/formula_compare/run_compare.py --v370 <logger_METRIC_EN_v370.xml> \\")
    w("    --jengacat <dir-with-jengacat-xml> --romraider <romraider> --out REPORT.md")
    w("```")
    args.out.write_text("\n".join(lines_out) + "\n")
    if args.json:
        args.json.write_text(json.dumps({
            "verdict": verdict, "categories": categories,
            "derived": {"match": derived_match, "mismatch": derived_mismatch,
                        "dep_fail": derived_dep_fail},
            "mismatches": (details.get("MISMATCH", []) + details.get("DERIVED_MISMATCH", [])
                           + details.get("REFERENCE_MISMATCH", [])),
            "stats": all_stats,
        }, indent=1))
    print(f"verdict={verdict} categories={json.dumps(categories, sort_keys=True)}")
    print(f"report: {args.out}")
    return 0 if verdict == "PASS" else 1


if __name__ == "__main__":
    sys.exit(main())