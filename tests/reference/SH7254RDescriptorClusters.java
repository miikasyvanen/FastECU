// @category SH7254R
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.data.DataType;
import ghidra.program.model.data.LongDataType;
import ghidra.program.model.data.PointerDataType;
import java.nio.file.*;
import java.security.MessageDigest;
import java.util.*;

/**
 * Structural descriptor-directory cluster scan. Operator-confirmed directory window
 * [0x10000,0x80000) of the LF9F000R family bounds the search; inside it membership is purely
 * structural (contiguous records at exact stride), never a fixed address or size. Axis/data
 * pointers below 0x10000 reference the RAM/register space and are rejected. A directory cluster
 * requires at least two chained records; single candidates are counted but never listed as
 * clusters. After the cluster array is built, an explicit apply step rewrites each cluster cell
 * in the listing: clear code bytes first, then createData with long (count fields) or pointer
 * (address fields). Before every pointer declaration its target is marked as byte (operator
 * rule: axis/data tables are never code; a defined unit blocks the analyzer from disassembling
 * reference targets). Targets that already hold data are left untouched. Without apply the
 * listing is never modified; results remain hypotheses.
 */
public class SH7254RDescriptorClusters extends GhidraScript {
 record Cand(long p,String layout,int size,int dim,int nx,int ny,long x,long y,long data){}
 static final long SCAN_START=0x10000,SCAN_END=0x80000; // operator-confirmed catalog window
 static final long POINTER_FLOOR=0x10000; // axis/data pointers never live below this address
 static final String[] LAYOUT_ORDER={"LEADING_12","TRAILING_12","LEADING_20","TRAILING_16"};
 public void run() throws Exception {
  String[] args=getScriptArgs();
  boolean apply=args.length>1&&args[1].equals("apply");
  Path out;
  if(args.length>0)out=Path.of(args[0]);
  else{out=askDirectory("Descriptor cluster scan","Select").toPath();}
  Files.createDirectories(out);
  // Stale outputs of a previous image must never masquerade as this run's results.
  Files.deleteIfExists(out.resolve("descriptor-clusters.tsv"));
  Files.deleteIfExists(out.resolve("descriptor-cluster-summary.tsv"));
  Files.deleteIfExists(out.resolve("summary.txt"));
  var rom=currentProgram.getMemory().getBlock(toAddr(0));
  if(rom==null||!rom.isInitialized()||rom.getSize()>Integer.MAX_VALUE)throw new IllegalArgumentException("Base-zero ROM required");
  byte[] b=new byte[(int)rom.getSize()];currentProgram.getMemory().getBytes(toAddr(0),b);
  StringBuilder imageHash=new StringBuilder();
  for(byte x:MessageDigest.getInstance("SHA-256").digest(b))imageHash.append(String.format("%02x",x));
  long scanEnd=Math.min(SCAN_END,b.length);
  if(scanEnd<=SCAN_START)throw new IllegalArgumentException("Image ends before the catalog window 0x"+Long.toHexString(SCAN_START));
  Map<Long,List<Cand>> byAddr=new TreeMap<>();
  for(long p=SCAN_START;p+12<=scanEnd;p+=4){
   if((p&0xffff)==0)monitor.checkCancelled();
   for(Cand c:shapes(b,(int)p))if(c.p+c.size<=scanEnd)byAddr.computeIfAbsent(c.p,k->new ArrayList<>()).add(c);
  }
  // Chains walk exact record boundaries; the lowest uncovered candidate address starts one.
  List<long[]> covered=new ArrayList<>();
  List<List<Cand>> chains=new ArrayList<>();
  for(List<Cand> at:byAddr.values()){
   long p=at.get(0).p;if(isCovered(covered,p))continue;
   Cand first=chooseStart(at,byAddr);
   List<Cand> chain=new ArrayList<>();chain.add(first);
   covered.add(new long[]{p,p+first.size});long cursor=p+first.size;String layout=first.layout;
   while(true){
    List<Cand> next=byAddr.get(cursor);if(next==null)break;
    List<Cand> avail=new ArrayList<>();for(Cand c:next)if(!isCovered(covered,c.p))avail.add(c);
    if(avail.isEmpty())break;
    Cand pick=null;
    for(Cand c:avail)if(c.layout.equals(layout)){pick=c;break;} // continue the same-layout section first
    if(pick==null)for(String name:LAYOUT_ORDER){
     if(pick!=null)break;
     for(Cand c:avail)if(c.layout.equals(name)){pick=c;break;} // boundary transition to a new section
    }
    chain.add(pick);covered.add(new long[]{cursor,cursor+pick.size});
    layout=pick.layout;cursor+=pick.size;
   }
   chains.add(chain);
  }
  // A directory cluster is a chain of at least two records; a lone candidate is never a cluster.
  List<List<Cand>> clustersOnly=new ArrayList<>();int standalone=0;
  for(List<Cand> chain:chains)if(chain.size()>=2)clustersOnly.add(chain);else standalone++;
  var perRows=new ArrayList<String>();
  perRows.add("cluster\tstatus\tdescriptor\tlayout\tsize\tdimension\tnx\tny\txaxis\tyaxis\tdata\talternates");
  var summaryRows=new ArrayList<String>();
  summaryRows.add("cluster\tstatus\tstart\tend\tbytes\tdescriptors\tsections\ttransitions");
  int clusterDescriptors=0,transitionsTotal=0;
  var layoutTotals=new TreeMap<String,Integer>();
  for(List<Cand> at:byAddr.values())for(Cand c:at)layoutTotals.merge(c.layout,1,Integer::sum);
  for(int id=0;id<clustersOnly.size();id++){
   List<Cand> chain=clustersOnly.get(id);
   long start=chain.get(0).p,end=chain.get(chain.size()-1).p+chain.get(chain.size()-1).size;
   var sections=new ArrayList<String>();var transitions=new ArrayList<String>();
   String previous=null;int runLength=0;
   for(int i=0;i<chain.size();i++){
    Cand c=chain.get(i);
    if(previous==null||!previous.equals(c.layout)){if(runLength>0)sections.add(previous+"x"+runLength);runLength=1;previous=c.layout;}
    else runLength++;
    if(i>0&&!chain.get(i-1).layout.equals(c.layout))
     transitions.add(String.format("%06x:%s->%s",c.p,chain.get(i-1).layout,c.layout));
   }
   sections.add(previous+"x"+runLength);
   clusterDescriptors+=chain.size();transitionsTotal+=transitions.size();
   for(Cand c:chain){
    var alternates=new ArrayList<String>();
    for(Cand o:byAddr.get(c.p))if(!o.layout.equals(c.layout))alternates.add(o.layout);
    perRows.add(String.format("%d\tCLUSTER\t%06x\t%s\t%d\t%d\t%d\t%d\t%x\t%x\t%x\t%s",id,c.p,c.layout,c.size,c.dim,c.nx,c.ny,c.x,c.y,c.data,alternates.isEmpty()?"-":String.join("|",alternates)));
   }
   summaryRows.add(String.format("%d\tCLUSTER\t%06x\t%06x\t%d\t%d\t%s\t%s",id,start,end,end-start,chain.size(),String.join("|",sections),transitions.isEmpty()?"NONE":String.join("|",transitions)));
  }
  Files.write(out.resolve("descriptor-clusters.tsv"),perRows);
  Files.write(out.resolve("descriptor-cluster-summary.tsv"),summaryRows);
  // Interactive flow confirms before touching the listing; headless callers opt in via "apply".
  if(!apply&&args.length==0)
   apply=askYesNo("Apply listing markup to the confirmed cluster array?\n"
    +"Each cluster cell: Clear code bytes, then long (count fields) or pointer (address fields).\n"
    +"Pointer targets are marked as byte first to keep the analyzer off data tables.","No");
  int applied=0,targetMarks=0,targetExisting=0,targetConflicts=0,cellConflicts=0;
  if(apply){
   var dtm=currentProgram.getDataTypeManager();
   DataType longType=new LongDataType(dtm);       // SH cspec long_size=4 -> "long", 4 bytes
   DataType pointerType=new PointerDataType(null,4,dtm);
   DataType byteType=new ghidra.program.model.data.ByteDataType(dtm);
   for(List<Cand> chain:clustersOnly)for(Cand c:chain){
    int cells=c.size/4;
    for(int i=0;i<cells;i++){
     Address a=toAddr(c.p+4L*i);
     currentProgram.getListing().clearCodeUnits(a,a.add(3),false,monitor); // Clear code bytes first
     try{
      if(pointerCell(c,i)){
       // Operator rule: mark the referenced table byte first, then declare the pointer, so the
       // analyzer never finds a disassembly entry point inside ROM data tables.
       switch(markTargetByte(pointerTarget(c,i),byteType)){
        case 0:targetMarks++;break;case 1:targetExisting++;break;default:targetConflicts++;
       }
       createData(a,pointerType);
      }else createData(a,longType);
      applied++;
     }catch(ghidra.program.model.util.CodeUnitInsertionException cellConflict){
      // R28-02: a unit starting outside the cell is not cleared by clearCodeUnits(...,false);
      // count the lost cell and keep going instead of aborting the array mid-markup.
      cellConflicts++;
     }
    }
    monitor.checkCancelled();
   }
  }
  var layouts=new ArrayList<String>();for(String name:LAYOUT_ORDER)layouts.add(name+":"+layoutTotals.getOrDefault(name,0));
  String summary="program="+currentProgram.getName()+"\nimage_bytes="+b.length+"\nimage_sha256="+imageHash
   +"\nscan_start="+Long.toHexString(SCAN_START)+"\nscan_end_effective="+Long.toHexString(scanEnd)
   +"\npointer_floor="+Long.toHexString(POINTER_FLOOR)
   +"\nclusters="+clustersOnly.size()+"\ncluster_descriptors="+clusterDescriptors+"\nstandalone_candidates="+standalone
   +"\ntransitions="+transitionsTotal+"\ncandidates_total="+byAddr.values().stream().mapToInt(List::size).sum()
   +"\nlayout_totals="+String.join(";",layouts)
   +"\nlisting_changes="+applied+(applied==0?";structural_hypotheses_only":"")
   +"\ntarget_byte_marks="+targetMarks+"\ntarget_byte_existing="+targetExisting
   +"\ntarget_byte_conflicts="+targetConflicts+"\ncell_conflicts="+cellConflicts
   +"\nstatus="+(applied==0?"STRUCTURAL_CLUSTER_SCAN_NO_LISTING_MODIFICATION":"CLUSTER_SCAN_LISTING_MARKUP_APPLIED")+"\n";
  Files.writeString(out.resolve("summary.txt"),summary);println(summary);
 }
 // Target address of a pointer cell, mirroring the Cand constructor field order per layout.
 long pointerTarget(Cand c,int i){
  switch(c.layout){
   case "LEADING_12":return i==1?c.y:c.data;
   case "LEADING_20":return i==1?c.y:(i==3?c.x:c.data);
   case "TRAILING_12":return i==0?c.data:c.y;
   default:return i==0?c.data:(i==1?c.x:c.y); // TRAILING_16: data,xaxis,yaxis
  }
 }
 // Mark a pointer target as byte so the analyzer cannot start disassembly there.
 // 0 = new byte created, 1 = data unit already present (kept), 2 = conflicting unit (kept).
 int markTargetByte(long t,DataType byteType) throws Exception {
  var listing=currentProgram.getListing();Address ta=toAddr(t);
  // Ghidra 12.2 getCodeUnitAt() also returns undefined byte units: test user-defined data
  // and instructions separately, never treat "undefined" as an existing unit.
  if(listing.getDefinedDataAt(ta)!=null)return 1;
  if(listing.getInstructionAt(ta)!=null)listing.clearCodeUnits(ta,ta,false,monitor);
  try{createData(ta,byteType);return 0;}
  catch(ghidra.program.model.util.CodeUnitInsertionException e){return 2;}
 }
 // Layout -> 4-byte cell types: LEADING_12 [count,y,data]; LEADING_20 [ny,y,nx,x,data];
 // TRAILING_12 [data,axis,count]; TRAILING_16 [data,xaxis,yaxis,count-header].
 boolean pointerCell(Cand c,int i){
  switch(c.layout){
   case "LEADING_12":return i==1||i==2;
   case "LEADING_20":return i==1||i==3||i==4;
   case "TRAILING_12":return i==0||i==1;
   default:return i<=2; // TRAILING_16
  }
 }
 // Shape predicates mirror SH7254RDescriptors, tightened by the operator pointer floor: every
 // axis/data pointer must stay inside [0x10000, image-end] for its element count.
 List<Cand> shapes(byte[] b,int p){
  var found=new ArrayList<Cand>();
  int ny=b[p]&255;
  if(ny>=2&&b[p+1]==0&&b[p+2]==0&&b[p+3]==0){
   long y=u32(b,p+4),data=u32(b,p+8);
   if(inside(y,ny,b.length)&&inside(data,ny,b.length))found.add(new Cand(p,"LEADING_12",12,2,1,ny,0,y,data));
   if(p+20<=b.length){int nx=b[p+8]&255;long x=u32(b,p+12),v=u32(b,p+16);
    if(inside(y,ny,b.length)&&nx>=2&&b[p+9]==0&&b[p+10]==0&&b[p+11]==0&&inside(x,nx,b.length)&&inside(v,nx*ny,b.length))
     found.add(new Cand(p,"LEADING_20",20,3,nx,ny,x,y,v));}
  }
  int n=b[p+8]&255;
  if(n>=2&&b[p+9]==0&&b[p+10]==0&&b[p+11]==0){
   long data=u32(b,p),axis=u32(b,p+4);
   if(inside(data,n,b.length)&&inside(axis,n,b.length))found.add(new Cand(p,"TRAILING_12",12,2,1,n,0,axis,data));
  }
  if(p+16<=b.length){int tnx=b[p+12]&255,tny=b[p+13]&255;
   if(tnx>=2&&tny>=2&&b[p+14]==0&&b[p+15]==0){
    long data=u32(b,p),axis=u32(b,p+4),second=u32(b,p+8);
    if(inside(data,tnx*tny,b.length)&&inside(axis,tnx,b.length)&&inside(second,tny,b.length))
     found.add(new Cand(p,"TRAILING_16",16,3,tnx,tny,axis,second,data));}}
  return found;
 }
 // Cluster start uses the candidate layout whose same-layout run covers the most records.
 Cand chooseStart(List<Cand> at,Map<Long,List<Cand>> byAddr){
  Cand best=null;int bestRun=-1;
  for(Cand c:at){int run=sameLayoutRun(c,byAddr);
   if(run>bestRun||(run==bestRun&&best!=null&&c.size>best.size)){best=c;bestRun=run;}}
  return best;
 }
 int sameLayoutRun(Cand from,Map<Long,List<Cand>> byAddr){
  long cursor=from.p;int run=0;
  while(true){
   List<Cand> at=byAddr.get(cursor);if(at==null)break;
   boolean matches=false;for(Cand c:at)if(c.layout.equals(from.layout)&&c.size==from.size){matches=true;break;}
   if(!matches)break;run++;cursor+=from.size;
  }
  return run;
 }
 boolean isCovered(List<long[]> covered,long p){
  for(long[] r:covered)if(p>=r[0]&&p<r[1])return true;
  return false;
 }
 long u32(byte[] b,int p){return ((long)(b[p]&255)<<24)|((long)(b[p+1]&255)<<16)|((long)(b[p+2]&255)<<8)|(b[p+3]&255);}
 boolean inside(long a,int n,int length){return a>=POINTER_FLOOR&&a<=length-(long)n;}
}
