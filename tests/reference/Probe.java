import java.nio.file.*;
import ru.ecuresearch.subaru.romparser.RomParser;
import ru.ecuresearch.subaru.romparser.EcuType;
import ru.ecuresearch.subaru.romparser.canhandler.A8HandlerParams;
import ru.ecuresearch.subaru.ecustructs.sub32.MapDefinition;
public class Probe extends RomParser {
 Probe(byte[] b){super(b);}
 public EcuType getEcuType(){return EcuType.LEGACY;}
 protected Integer findCalibrationIdAddress(byte[] b){for(int i=0;i+8<=b.length;i+=4)if(new String(b,i,8,java.nio.charset.StandardCharsets.US_ASCII).equals("A8DH200O"))return i;return null;}
 public boolean isA8HandlerKnown(){return false;}
 public boolean isB8HandlerKnown(){return false;}
 public A8HandlerParams getA8HandlerParams(){return null;}
 public static void main(String[] args) throws Exception {
  byte[] b=Files.readAllBytes(Path.of(args[0]));var p=new Probe(b);
  System.err.println("CAL="+p.getCalibrationId()+" maps="+p.getMaps().size()+" brute="+p.isBruteForceUsed());
  System.out.println("data\tx\ty\tnx\tny\tstorage\tmult\tadd");
  for(MapDefinition m:p.getMaps().values()){
    System.out.printf("%x\t%x\t%x\t%d\t%d\t%s\t%s\t%s%n",m.getValuesOffset().longValue(),m.is3dMap()?m.getColsOffset().longValue():m.getRowsOffset().longValue(),m.is3dMap()?m.getRowsOffset().longValue():0,m.is3dMap()?m.getColsSize():m.getRowsSize(),m.is3dMap()?m.getRowsSize():1,m.getValuesDataType(),m.getValuesMultiplier(),m.getValuesAddition());
  }
  if(!java.util.Arrays.equals(b,p.getRomData()))throw new AssertionError("ROM changed");
 }
}
