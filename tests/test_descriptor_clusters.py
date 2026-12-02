#!/usr/bin/env python3
"""Differential test against the operator's original Java discovery algorithm.

The reference is executed outside Ghidra: record/shape/chain logic is copied
verbatim, while Ghidra I/O and listing mutation are not used. Only scan bounds
and pointer floor are parameterized. No physical ECU or proprietary ROM needed.
"""
from pathlib import Path
import hashlib
import random
import struct
import sys
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
REFERENCE = ROOT / 'tests/reference/SH7254RDescriptorClusters.java'
original = REFERENCE.read_text(encoding='utf-8')
record = original[original.index(' record Cand('):original.index(' static final long SCAN_START')]
order = original[original.index(' static final String[] LAYOUT_ORDER'):original.index(' public void run()')]
chain = original[original.index('  Map<Long,List<Cand>> byAddr='):original.index('  var perRows=')]
chain = chain.replace('if((p&0xffff)==0)monitor.checkCancelled();', '')
helpers = original[original.index(' List<Cand> shapes('):].rstrip()
assert helpers.endswith('}')
# Avoid a Ghidra dependency; use the identical predicates and greedy chain logic.
java = '''import java.nio.file.*;
import java.util.*;
public class Reference {
''' + record + order + '''
 long SCAN_START, POINTER_FLOOR;
 public static void main(String[] args) throws Exception {new Reference().scan(args);}
 void scan(String[] args) throws Exception {
  byte[] b=Files.readAllBytes(Path.of(args[0]));
  SCAN_START=Long.parseLong(args[1]);
  long scanEnd=Math.min(Long.parseLong(args[2]),b.length);
  POINTER_FLOOR=Long.parseLong(args[3]);
  // Match native absolute four-byte alignment for nonaligned user ranges.
  SCAN_START=(SCAN_START+3)/4*4;
''' + chain + '''
  int transitions=0, descriptors=0;
  for(int id=0;id<clustersOnly.size();id++){
   List<Cand> cs=clustersOnly.get(id);
   descriptors+=cs.size();
   for(int i=0;i<cs.size();i++){
    Cand c=cs.get(i);
    if(i>0&&!cs.get(i-1).layout.equals(c.layout))transitions++;
    int mask=0;
    for(Cand o:byAddr.get(c.p))if(!o.layout.equals(c.layout))
     mask|=1<<Arrays.asList(LAYOUT_ORDER).indexOf(o.layout);
    // Normalize Java's vertical curve representation to UI X/1.
    int nx=c.dim==2?c.ny:c.nx,ny=c.dim==2?1:c.ny;
    long x=c.dim==2?c.y:c.x,y=c.dim==2?-1:c.y;
    System.out.printf("%d %d %s %d %d %d %d %d %d %d%n",id,c.p,c.layout,c.size,nx,ny,x,y,c.data,mask);
   }
  }
  System.out.printf("summary %d %d %d %d %d%n",clustersOnly.size(),descriptors,standalone,byAddr.values().stream().mapToInt(List::size).sum(),transitions);
 }
''' + helpers
cpp = r'''
#include "hexedit/rom_inspector_core.h"
#include <cassert>
#include <fstream>
#include <iostream>
#include <iterator>
using namespace rom_inspector;
int main(int argc,char **argv){
    assert(argc==5);
    std::ifstream in(argv[1],std::ios::binary);assert(in);
    std::vector<unsigned char> b((std::istreambuf_iterator<char>(in)),{});
    const Offset start=std::stoll(argv[2]),end=std::min<Offset>(std::stoll(argv[3]),b.size()),floor=std::stoll(argv[4]);
    assert(start>=0&&start<=end);
    const auto r=findDescriptorClusters(b.data()+start,end-start,start,b.size(),floor);
    for(const auto &row:r.rows){const auto &c=row.candidate;
        std::cout<<row.cluster<<' '<<c.address<<' '<<descriptorLayoutName(c.layout)<<' '<<c.size<<' '<<c.columns<<' '<<c.rows<<' '<<c.x<<' '<<c.y<<' '<<c.data<<' '<<row.alternates<<'\n';
    }
    std::cout<<"summary "<<r.clusters<<' '<<r.rows.size()<<' '<<r.standalone<<' '<<r.candidates<<' '<<r.transitions<<'\n';
}
'''


def count(n):
    return bytes([n, 0, 0, 0])


def addr(n):
    return struct.pack('>I', n)


def leading12(n, x, data):
    return count(n) + addr(x) + addr(data)


def trailing12(n, x, data):
    return addr(data) + addr(x) + count(n)


def leading20(nx, ny, x, y, data):
    return count(ny) + addr(y) + count(nx) + addr(x) + addr(data)


def trailing16(nx, ny, x, y, data):
    return addr(data) + addr(x) + addr(y) + bytes([nx, ny, 0, 0])


with tempfile.TemporaryDirectory() as tmp:
    work = Path(tmp)
    (work / 'Reference.java').write_text(java)
    (work / 'scan.cpp').write_text(cpp)
    subprocess.run(['javac', str(work / 'Reference.java')], check=True)
    exe = work / 'scan'
    subprocess.run(['g++', '-std=c++11', '-O1', '-Wall', '-Wextra', '-Werror', '-fsanitize=undefined', '-fno-sanitize-recover=all', '-I', str(ROOT), str(work / 'scan.cpp'), '-o', str(exe)], check=True)
    fixtures = 0
    rows_compared = 0

    def compare(image, start, end, floor):
        global fixtures, rows_compared
        path = work / 'fixture.bin'
        path.write_bytes(image)
        args = [str(path), str(start), str(end), str(floor)]
        native = subprocess.check_output([str(exe), *args], text=True)
        reference = subprocess.check_output(['java', '-cp', str(work), 'Reference', *args], text=True)
        assert native == reference, (start, end, floor, native[:1000], reference[:1000])
        fixtures += 1
        lines = native.splitlines()
        rows_compared += len(lines) - 1
        return lines

    # Mixed layout chain with counts including 2, 128, 129 and 255;
    # all axis/data pointers are deliberately outside the directory window.
    image = bytearray(b'\xff' * 0x300000)
    start = 0x10000
    mixed = (leading12(2, 0x180000, 0x180100) + leading12(255, 0x180200, 0x181000)
             + trailing12(128, 0x180400, 0x182000)
             + leading20(129, 2, 0x180600, 0x180800, 0x183000)
             + trailing16(255, 255, 0x180a00, 0x180c00, 0x190000))
    image[start:start+len(mixed)] = mixed
    single = leading12(9, 0x180000, 0x180100)
    image[0x11000:0x11000+len(single)] = single
    lines = compare(image, start, 0x80000, 0x10000)
    assert lines[-1] == 'summary 1 5 1 8 3', lines
    assert any('LEADING_12 12 255 1' in x for x in lines)
    assert any('LEADING_20 20 129 2' in x for x in lines)
    assert any('TRAILING_16 16 255 255' in x for x in lines)
    # Exclusive end: partial next record must not leak into the scan.
    assert compare(image, start, start+12, 0x10000)[-1] == 'summary 0 0 1 1 0'
    assert compare(image, start, start+23, 0x10000)[-1] == 'summary 0 0 1 2 0'
    assert compare(image, start, start+24, 0x10000)[-1] == 'summary 1 2 0 3 0'
    assert compare(image, start, 0x80000, 0x200000)[-1] == 'summary 0 0 0 0 0'
    compare(image, start-1, 0x80000, 0x10000)
    compare(image, start+1, 0x80000, 0x10000)
    compare(image, start, 0x900000, 0x10000)
    # At exact ROM end, one byte per element is only a structural bound.
    image = bytearray(b'\xff' * 0x20000)
    edge = leading12(2, 0x1fffe, 0x1fffe) * 2
    image[start:start+len(edge)] = edge
    assert compare(image, start, start+len(edge), 0x10000)[-1] == 'summary 1 2 0 3 0'
    edge = leading12(2, 0x1ffff, 0x1fffe) * 2
    image[start:start+len(edge)] = edge
    assert compare(image, start, start+len(edge), 0x10000)[-1] == 'summary 0 0 0 0 0'
    # Large cluster across result pages; no splitting or loss at row 200.
    image = bytearray(b'\xff' * 0x280000)
    long_chain = b''.join(leading12((i % 254)+2, 0x200000, 0x210000) for i in range(421))
    image[start:start+len(long_chain)] = long_chain
    lines = compare(image, start, start+len(long_chain), 0x10000)
    assert lines[-1] == 'summary 1 421 0 841 0'
    assert all(x.startswith('0 ') for x in lines[:-1])
    # Ambiguous layouts become possible in a >32 MiB logical ROM. A count
    # header can itself satisfy the pointer predicate. Both interpretations
    # must be visible and the Java tie/run rules must still be obeyed.
    image = bytearray(b'\xff' * 0x2010000)
    ambiguous = leading20(2, 2, 0x18000, 0x18100, 0x18200)
    image[start:start+len(ambiguous)*2] = ambiguous*2
    lines = compare(image, start, start+len(ambiguous)*2, 0x10000)
    assert any(x.split()[-1] != '0' for x in lines[:-1]), lines
    # Randomized mixed records, malformed fields, gaps and accidental matches.
    rng = random.Random(72544)
    for case in range(24):
        image = bytearray(rng.randbytes(0x20000))
        p = start + rng.randrange(4)*4
        for _ in range(80):
            nx, ny = rng.randint(2, 255), rng.randint(2, 255)
            ptrs = [rng.randrange(0x10000, 0x1f000, 4) for _ in range(3)]
            kind = rng.randrange(4)
            rec = [leading12(nx, ptrs[0], ptrs[2]), trailing12(nx, ptrs[0], ptrs[2]),
                   leading20(nx, ny, *ptrs), trailing16(nx, ny, *ptrs)][kind]
            if rng.randrange(5)==0:
                rec = bytearray(rec);rec[rng.randrange(len(rec))] ^= 0x80
            image[p:p+len(rec)] = rec
            p += len(rec) + rng.choice([0, 0, 0, 4, 8, 12])
        compare(image, start+rng.randrange(4), p+rng.randrange(4), rng.choice([0,0x10000,0x18000]))
    for input_path in sys.argv[1:]:
        image = Path(input_path).read_bytes()
        compare(image, 0x10000, 0x80000, 0x10000)
        print(f"PASS: real ROM {Path(input_path).name}, SHA-256={hashlib.sha256(image).hexdigest()}")
    print(f'PASS: {fixtures} differential fixtures, {rows_compared} descriptor rows match the original Java algorithm (normalized curves); source SHA-256={hashlib.sha256(REFERENCE.read_bytes()).hexdigest()}')
