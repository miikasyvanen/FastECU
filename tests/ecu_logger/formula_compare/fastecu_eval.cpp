// FastECU side of the FastECU-vs-RomRaider conversion comparison.
//
// Uses the production conversion helpers from ecu_logger_core.h unchanged:
//   storage()  - storagetype resolution (the same string the XML parser passes)
//   decode()   - raw byte decoding (signed/unsigned/float, endianness)
//   evaluate() - the restricted expression language
//
// stdin lines (tab separated, 12 fields):
//   recId  vecId  kind  typeAttrPresent  storagetypeAttr  fallbackWidth
//   subuds(0|1)  obd(0|1)  endianAttr  bit  exprBase64  rawHex
//
// kind: param | switch | derived
//   derived records carry the fully expanded expression and an empty rawHex;
//   they are evaluated with x = 0 exactly like EcuLoggerWindow::calculateRows.
//   switch records carry the synthesized production expression "(x>>bit)&1".
//
// stdout lines:
//   recId  vecId  status  value(%.17g)  accepted(0|1)
//
// status:
//   OK               decoded and evaluated
//   EXPR_REJECTED    the production load-time acceptance rule rejects the expression
//   CONVERT_SKIPPED  production parseParameter would drop this conversion
//                    (!obd && storagetype width != address byte count)
//   DECODE_FAIL      decode() rejected the raw bytes (width, non-finite float, ...)
//   EXPR_FAIL        evaluate() rejected the expression for this raw value
//
// accepted mirrors the production load-time rule in parseParameter: a
// conversion survives when the expression evaluates for x = 1, 0 or 100.
#include "ecu_logger_core.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

namespace {

std::string b64decode(const std::string &in) {
    auto val = [](char c) -> int {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52;
        if (c == '+') return 62;
        if (c == '/') return 63;
        return -1;
    };
    std::string out;
    int buf = 0, bits = 0;
    for (char c : in) {
        if (c == '=' || c == '\n' || c == '\r') continue;
        const int v = val(c);
        if (v < 0) return {};
        buf = (buf << 6) | v;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back(static_cast<char>((buf >> bits) & 0xff));
        }
    }
    return out;
}

std::vector<std::uint8_t> unhex(const std::string &in) {
    std::vector<std::uint8_t> out;
    auto nib = [](char c, std::uint8_t &v) {
        int n;
        if (c >= '0' && c <= '9') n = c - '0';
        else if (c >= 'a' && c <= 'f') n = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') n = c - 'A' + 10;
        else return false;
        v = static_cast<std::uint8_t>(n);
        return true;
    };
    for (std::size_t i = 0; i + 1 < in.size(); i += 2) {
        std::uint8_t hi, lo;
        if (!nib(in[i], hi) || !nib(in[i + 1], lo)) return {};
        out.push_back(static_cast<std::uint8_t>((hi << 4) | lo));
    }
    return out;
}

bool split(const std::string &line, std::vector<std::string> &fields) {
    fields.clear();
    std::string current;
    for (char c : line) {
        if (c == '\t') { fields.push_back(current); current.clear(); }
        else if (c != '\r' && c != '\n') current.push_back(c);
    }
    fields.push_back(current);
    return fields.size() == 12;
}

} // namespace

int main() {
    std::ios::sync_with_stdio(false);
    std::string line;
    while (std::getline(std::cin, line)) {
        if (line.empty()) continue;
        std::vector<std::string> f;
        if (!split(line, f)) { std::cout << "-\t-\tBAD_LINE\t0\t0\n"; continue; }
        const std::string &recId = f[0], &vecId = f[1], &kind = f[2], &typePresent = f[3],
                          &typeAttr = f[4], &fallbackText = f[5], &subudsText = f[6],
                          &obdText = f[7], &endianAttr = f[8], &exprB64 = f[10], &rawHex = f[11];
        // f[9] is the <address bit> attribute. Production now applies the
        // RomRaider single-bit test for 0 <= bit <= 31 (see bitTest in
        // ecu_logger_core.h); this tool mirrors that exactly.
        const int bitAttr = std::strtol(f[9].c_str(), nullptr, 10);
        const int fallback = std::atoi(fallbackText.c_str());
        const bool subuds = subudsText == "1";
        const bool obd = obdText == "1";
        const std::string expr = b64decode(exprB64);

        // Production load-time acceptance (parseParameter validation rule).
        double sample = 0;
        const bool accepted = ecu_logger::evaluate(expr, 1, sample) ||
                              ecu_logger::evaluate(expr, 0, sample) ||
                              ecu_logger::evaluate(expr, 100, sample);

        std::string status;
        double value = 0;
        if (!accepted) {
            status = "EXPR_REJECTED";
        } else if (kind != "derived" && rawHex.empty()) {
            status = "BAD_INPUT";
        } else if (kind == "derived") {
            // calculateRows evaluates the expanded expression with x = 0.
            double out = 0;
            if (!ecu_logger::evaluate(expr, 0, out)) status = "EXPR_FAIL";
            else { status = "OK"; value = out; }
        } else {
            ecu_logger::Storage st = ecu_logger::storage(typePresent == "1" ? typeAttr : std::string(), fallback);
            if (subuds) st.littleEndian = (endianAttr == "little");
            const auto raw = unhex(rawHex);
            if (st.width < 1 || st.width > 4 || (!obd && st.width != fallback)) {
                // parseParameter: width<1 || width>4 || (!obd && width != addresses) -> continue.
                status = "CONVERT_SKIPPED";
            } else if (kind == "param" && ecu_logger::bitTest(raw, bitAttr, value)) {
                // <address bit="N">: single-bit test on the raw bytes, formula
                // ignored (RomRaider EcuParameterConvertorImpl.convert). Only
                // param records carry an address bit here; switch records reuse
                // the same field for their own bit, but production synthesizes
                // "(x>>bit)&1" for them, so they decode/evaluate normally.
                status = "OK";
            } else if (!ecu_logger::decode(raw, st, value)) {
                status = "DECODE_FAIL";
            } else {
                double out = 0;
                if (!ecu_logger::evaluate(expr, value, out)) status = "EXPR_FAIL";
                else { status = "OK"; value = out; }
            }
        }
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%.17g", status == "OK" ? value : 0.0);
        std::cout << recId << "\t" << vecId << "\t" << status << "\t" << buf << "\t"
                  << (accepted ? 1 : 0) << "\n";
    }
    return 0;
}