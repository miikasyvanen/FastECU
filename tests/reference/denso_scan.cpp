#include "hexedit/rom_inspector_core.h"
#include <fstream>
#include <iostream>
#include <iomanip>
#include <iterator>
using namespace rom_inspector;
int main(int argc,char **argv){if(argc!=2)return 2;std::ifstream in(argv[1],std::ios::binary);std::vector<unsigned char>b((std::istreambuf_iterator<char>(in)),{});auto r=findDensoDescriptorClusters(b.data(),b.size(),0,b.size(),0x10000);auto m=collectDescriptorMaps(r);std::cerr<<"clusters="<<r.clusters<<" descriptors="<<r.rows.size()<<" maps="<<m.size()<<" standalone="<<r.standalone<<"\n";for(auto &a:m){const auto c=descriptorTypedMetadata(r,a);if(!c)return 1;std::cout<<std::hex<<a.data<<'\t'<<a.x<<'\t'<<(a.y<0?0:a.y)<<std::dec<<'\t'<<a.columns<<'\t'<<a.rows<<'\t'<<int((*c).storage)<<'\t'<<std::setprecision(17)<<(*c).multiplier<<'\t'<<(*c).addition<<'\n';}}
