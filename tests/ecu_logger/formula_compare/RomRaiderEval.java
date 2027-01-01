// RomRaider side of the FastECU-vs-RomRaider conversion comparison.
//
// The expression engine is the real one: JEPUtil/BitWise/ByteUtil/ParamChecker
// are compiled from the RomRaider tree passed by run_compare.py (--romraider),
// together with that tree's lib/common/jep.jar. Values come from the very
// JEPUtil.evaluate() that EcuParameterConvertorImpl calls in production.
//
// Byte decoding mirrors EcuParameterConvertorImpl.convert(byte[]) (RomRaider
// 1.2.0, src/main/java/com/romraider/logger/ecu/definition/EcuParameter-
// ConvertorImpl.java) with Settings.Endian reduced to a boolean and one
// documented deviation: the original lets BufferUnderflowException escape for
// a "float" storagetype shorter than 4 bytes; the harness classifies it as
// ROMRAIDER_ERROR instead of crashing the batch. run_compare.py
// --verify-oracle differentially tests this mirror against the real class
// (compiled with minimal Settings/GaugeMinMax stubs).
//
// Switch records mirror EcuSwitchConvertorImpl.convert(byte[]):
//   (bytes[0] & (1 << bit)) > 0 ? 1 : 0
//
// stdin lines (tab separated, 12 fields, identical to fastecu_eval.cpp):
//   recId  vecId  kind  typeAttrPresent  storagetypeAttr  fallbackWidth
//   subuds(0|1)  obd(0|1)  endianAttr  bit  exprBase64  rawHex
//
// stdout lines:
//   recId  vecId  status  value(%.17g)
//
// status:
//   OK                    converted like EcuParameterConvertorImpl
//   ROMRAIDER_PARSE_FAIL  JEP cannot parse the expression (production shows 0)
//   ROMRAIDER_NAN_ZERO    non-finite result mapped to 0 by convert()
//   ROMRAIDER_ERROR:<Exc> exception escaped the conversion
//   BAD_LINE              malformed input
import com.romraider.util.ByteUtil;
import com.romraider.util.JEPUtil;
import org.nfunk.jep.JEP;

import java.io.BufferedReader;
import java.io.InputStreamReader;
import java.io.PrintStream;
import java.lang.reflect.Constructor;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.util.Base64;
import java.util.HashMap;
import java.util.Map;

public final class RomRaiderEval {
    public static String lastStatus = "OK";

    private RomRaiderEval() {}

    /** Mirror of EcuParameterConvertorImpl.convert(byte[]). */
    public static double convertMirror(byte[] bytes, int bit, String dataType, boolean little,
                                       String expression) {
        lastStatus = "OK";
        final ByteBuffer bb = ByteBuffer.wrap(bytes);
        if (little) {
            bb.order(ByteOrder.LITTLE_ENDIAN);
        }
        double result;
        try {
            if (bit >= 0 && bit <= 31) {
                return (ByteUtil.asUnsignedInt(bytes) & (1 << bit)) != 0 ? 1 : 0;
            }
            if (dataType.equalsIgnoreCase("float")) {
                result = JEPUtil.evaluate(expression, bb.getFloat());
            } else {
                long value = 0;
                switch (bb.capacity()) {
                    case 1:
                        value = bb.get();
                        break;
                    case 2:
                        value = bb.getShort();
                        break;
                    case 4:
                        value = bb.getInt();
                        break;
                    default:
                        break; // 3-byte capacity leaves value 0 exactly as the original switch does
                }
                if (dataType.toLowerCase().startsWith("uint")) {
                    switch (bb.capacity()) {
                        case 1:
                            value = value & 0xff;
                            break;
                        case 2:
                            value = value & 0xffff;
                            break;
                        case 4:
                            value = value & 0xffffffffL;
                            break;
                        default:
                            break;
                    }
                }
                result = JEPUtil.evaluate(expression, (double) value);
            }
        } catch (RuntimeException e) {
            lastStatus = "ROMRAIDER_ERROR:" + e.getClass().getSimpleName();
            return 0.0;
        }
        if (Double.isNaN(result) || Double.isInfinite(result)) {
            lastStatus = "ROMRAIDER_NAN_ZERO";
            return 0.0;
        }
        return result;
    }

    /** Mirror of EcuSwitchConvertorImpl.convert(byte[]). */
    public static double switchMirror(byte[] bytes, int bit) {
        return (bytes[0] & (1 << bit)) > 0 ? 1 : 0;
    }

    // Parse probe configured exactly like JEPUtil (standard functions + BitWise).
    private static final Map<String, Boolean> parseCache = new HashMap<>();

    private static boolean jepParses(String expression) {
        Boolean cached = parseCache.get(expression);
        if (cached != null) return cached;
        boolean ok;
        try {
            JEP parser = new JEP();
            parser.addStandardFunctions();
            Class<?> bitWise = Class.forName("com.romraider.util.BitWise");
            Constructor<?> ctor = bitWise.getDeclaredConstructor();
            ctor.setAccessible(true);
            parser.addFunction("BitWise", (org.nfunk.jep.function.PostfixMathCommand) ctor.newInstance());
            parser.initSymTab();
            parser.addVariable("x", 0.0);
            parser.parseExpression(expression);
            ok = !parser.hasError();
        } catch (ReflectiveOperationException | RuntimeException e) {
            ok = false;
        }
        parseCache.put(expression, ok);
        return ok;
    }

    private static byte[] unhex(String in) {
        byte[] out = new byte[in.length() / 2];
        for (int i = 0; i < out.length; i++) {
            out[i] = (byte) Integer.parseInt(in.substring(2 * i, 2 * i + 2), 16);
        }
        return out;
    }

    public static void main(String[] args) throws Exception {
        BufferedReader in = new BufferedReader(new InputStreamReader(System.in, StandardCharsets.UTF_8));
        PrintStream out = new PrintStream(System.out, true, StandardCharsets.UTF_8);
        String line;
        while ((line = in.readLine()) != null) {
            if (line.isEmpty()) continue;
            String[] f = line.split("\t", -1);
            if (f.length != 12) {
                out.println("-\t-\tBAD_LINE\t0");
                continue;
            }
            String recId = f[0], vecId = f[1], kind = f[2];
            boolean typePresent = "1".equals(f[3]);
            String typeAttr = f[4];
            boolean subuds = "1".equals(f[6]);
            boolean obd = "1".equals(f[7]);
            String endianAttr = f[8];
            int bit = Integer.parseInt(f[9]);
            String expr = new String(Base64.getDecoder().decode(f[10]), StandardCharsets.UTF_8);
            String rawHex = f[11];

            String status;
            double value;
            if (kind.equals("switch")) {
                value = switchMirror(unhex(rawHex), bit);
                status = "OK";
            } else if (kind.equals("derived") || rawHex.isEmpty()) {
                // Expanded calculated-row expressions are evaluated with x = 0,
                // exactly like EcuLoggerWindow::calculateRows does on the FastECU side.
                if (!jepParses(expr)) {
                    status = "ROMRAIDER_PARSE_FAIL";
                    value = 0.0;
                } else {
                    value = JEPUtil.evaluate(expr, 0.0);
                    status = Double.isNaN(value) || Double.isInfinite(value) ? "ROMRAIDER_NAN_ZERO" : "OK";
                    if ("ROMRAIDER_NAN_ZERO".equals(status)) value = 0.0;
                }
            } else {
                // Production default: a missing storagetype attribute becomes "uint8"
                // (EcuParameterConvertorImpl constructor); FastECU instead passes the
                // empty string to storage() and gets the unsigned fallback width.
                String dataType = typePresent ? typeAttr : "uint8";
                boolean little = "little".equals(endianAttr);
                value = convertMirror(unhex(rawHex), bit, dataType, little, expr);
                status = lastStatus;
                boolean bitPath = bit >= 0 && bit <= 31;
                if (!bitPath && "ROMRAIDER_NAN_ZERO".equals(status) && !jepParses(expr)) {
                    // A parse error yields NaN inside JEP; classify it explicitly so a
                    // syntax failure can never be mistaken for a computed zero.
                    status = "ROMRAIDER_PARSE_FAIL";
                    value = 0.0;
                } else if (!bitPath && "OK".equals(status) && !jepParses(expr)) {
                    // Unreachable in principle (JEPUtil would have returned NaN), kept
                    // so a parse failure can never surface as a computed value.
                    status = "ROMRAIDER_PARSE_FAIL";
                    value = 0.0;
                }
            }
            out.println(recId + "\t" + vecId + "\t" + status + "\t" + value);
        }
    }
}