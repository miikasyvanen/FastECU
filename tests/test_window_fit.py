#!/usr/bin/env python3
"""Exercise production work-area clipping; check monitor/scroll wiring.
Native frame margins and screen changes still need a Qt desktop test.
"""
from pathlib import Path
import subprocess
import tempfile
root=Path(__file__).resolve().parents[1]
read=lambda p:(root/p).read_text()
fit=read('window_fit.h')
for signal in ('screenChanged','availableGeometryChanged','screenRemoved','screenAdded'):
    assert signal in fit
assert 'current->availableGeometry()' in fit and 'handle->screen()' in fit
assert 'widget->setMaximumSize(cap)' in fit and 'widget->setMinimumSize(originalMin.boundedTo(cap))' in fit
assert 'widget->isMaximized()||widget->isFullScreen()' in fit and 'widget->isMinimized()' in fit
assert 'setWidgetResizable(true)' in fit
assert 'WindowFit::attach(this)' in read('hexedit/hexedit.cpp')
assert 'setCentralWidget(WindowFit::scrollable(inspector))' in read('hexedit/hexedit.cpp')
# Exercise the pure geometry used by every real window guard.
program=r'''
#include "window_geometry_core.h"
#include <cassert>
#include <iostream>
#include <random>
using namespace window_geometry;
bool same(Rect a,Rect b){return a.x==b.x&&a.y==b.y&&a.w==b.w&&a.h==b.h;}
void contained(Rect a,Rect s){assert(a.w>0&&a.h>0&&a.x>=s.x&&a.y>=s.y&&a.x+a.w<=s.x+s.w&&a.y+a.h<=s.y+s.h);}
int main(){
 const Rect laptop{0,0,1366,728}, left{-1920,0,1920,1040}, above{0,-1200,1920,1160};
 assert(same(fitFrame({-1800,100,1700,900},laptop),{0,0,1366,728}));
 assert(same(fitFrame({-1800,20,800,600},left),{-1800,20,800,600}));
 assert(same(fitFrame({100,-1150,600,400},above),{100,-1150,600,400}));
 assert(same(fitFrame({1600,600,600,400},laptop),{766,328,600,400}));
 assert(same(fitFrame({1,2,3,4},{0,0,0,0}),{1,2,3,4}));
 assert(same(fitFrame({-50,900,0,0},laptop),{0,727,1,1}));
 assert(contentLimit(728,40,16777215)==688&&contentLimit(2000,40,900)==900);
 assert(contentLimit(50,60,900)==1&&contentLimit(600,-4,900)==600);
 std::mt19937 gen(54001);std::uniform_int_distribution<int> pos(-4000,4000),size(1,4000);
 for(int i=0;i<10000;++i){
  Rect a{pos(gen),pos(gen),size(gen),size(gen)},s{pos(gen),pos(gen),size(gen),size(gen)};
  const auto b=fitFrame(a,s);contained(b,s);assert(same(fitFrame(b,s),b));
  assert(b.w==std::min(a.w,s.w)&&b.h==std::min(a.h,s.h));
  if(a.x>=s.x&&a.y>=s.y&&a.x+a.w<=s.x+s.w&&a.y+a.h<=s.y+s.h)assert(same(a,b));
 }
 std::cout<<"PASS 10000 randomized geometry cases + focused monitor/decoration checks\n";
}
'''
with tempfile.TemporaryDirectory() as d:
    p=Path(d)/'fit.cpp';exe=Path(d)/'fit';p.write_text(program)
    subprocess.run(['g++','-std=c++11','-Wall','-Wextra','-Werror','-fsanitize=undefined','-fno-sanitize-recover=all','-I',str(root),str(p),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
print('Native Qt multi-monitor validation NOT_RUN')
