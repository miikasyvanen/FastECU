#!/usr/bin/env python3
"""Exercise the actual PE reader, bridge framing, host dispatch and client with WinAPI doubles.

The Linux test uses host-native C++ type sizes; Windows x86/x64 ABI assertions,
process/handle security and physical J2534 operation require native tests.
"""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
BRIDGE = ROOT / 'serial_port/j2534_bridge'
WINDOWS = r'''
#pragma once
#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>
using DWORD=uint32_t;using BOOL=int;using SIZE_T=size_t;
struct FakeHandle { std::vector<unsigned char> data;size_t pos=0;bool closed=false;bool process=false;uint64_t ready=0;DWORD chunk=0xffffffff;bool event=false,signaled=false;void *pending=nullptr;};
using HANDLE=FakeHandle*;using HMODULE=void*;using ULONG=unsigned long;
struct OVERLAPPED { HANDLE hEvent=nullptr; HANDLE pipe=nullptr; void *buffer=nullptr; DWORD count=0,got=0; bool active=false,canceled=false; };
#define ERROR_SUCCESS 0
#define ERROR_ACCESS_DENIED 5
#define ERROR_INVALID_DATA 13
#define ERROR_BROKEN_PIPE 109
#define ERROR_PIPE_CONNECTED 535
#define ERROR_IO_PENDING 997
#define ERROR_IO_INCOMPLETE 996
#define ERROR_OPERATION_ABORTED 995
#define ERROR_NOT_FOUND 1168
#define PIPE_ACCESS_INBOUND 1
#define FILE_FLAG_OVERLAPPED 0x40000000
#define FILE_FLAG_FIRST_PIPE_INSTANCE 0x80000
#define PIPE_TYPE_BYTE 0
#define PIPE_READMODE_BYTE 0
#define PIPE_WAIT 0
#define PIPE_REJECT_REMOTE_CLIENTS 8
#define WAIT_FAILED 0xffffffffu
extern unsigned cancels,drains,liveEvents;
extern bool failWait, failProcessWait, refuseTermination;
inline DWORD GetCurrentProcessId(){return 123;}

#define INVALID_HANDLE_VALUE reinterpret_cast<HANDLE>(-1)
#define TRUE 1
#define FALSE 0
#define GENERIC_WRITE 0x40000000
#define FILE_SHARE_READ 1
#define FILE_SHARE_WRITE 2
#define OPEN_EXISTING 3
#define FILE_ATTRIBUTE_NORMAL 0x80
#define STARTF_USESTDHANDLES 0x100
#define CREATE_SUSPENDED 4
#define CREATE_NO_WINDOW 0x08000000
#define EXTENDED_STARTUPINFO_PRESENT 0x80000
#define HANDLE_FLAG_INHERIT 1
#define JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE 0x2000
#define JobObjectExtendedLimitInformation 9
#define PROC_THREAD_ATTRIBUTE_HANDLE_LIST 0x20002
#define WAIT_OBJECT_0 0
#define WAIT_TIMEOUT 258
#define ERROR_PROC_NOT_FOUND 127
#define LOAD_WITH_ALTERED_SEARCH_PATH 8
#define STD_INPUT_HANDLE 0xfffffff6
#define STD_OUTPUT_HANDLE 0xfffffff5
struct SECURITY_ATTRIBUTES{DWORD nLength;void *security;BOOL inherit;};
struct STARTUPINFOA{DWORD cb,dwFlags;HANDLE hStdInput,hStdOutput,hStdError;};
struct STARTUPINFOEXA{STARTUPINFOA StartupInfo;void *lpAttributeList;};
using LPPROC_THREAD_ATTRIBUTE_LIST=void*;
struct PROCESS_INFORMATION{HANDLE hProcess,hThread;DWORD dwProcessId,dwThreadId;};
struct JOBOBJECT_EXTENDED_LIMIT_INFORMATION{struct {DWORD LimitFlags;} BasicLimitInformation;};
extern uint64_t ticks;
extern DWORD lastError;
extern HANDLE inputPipe,outputPipe;
inline uint64_t GetTickCount64(){return ticks;}
inline BOOL copyReady(HANDLE h,void *b,DWORD n,DWORD *out){
    if(!h||h->closed||ticks<h->ready)return 0;
    *out=static_cast<DWORD>(std::min<size_t>(std::min(n,h->chunk),h->data.size()-h->pos));
    if(*out)std::memcpy(b,h->data.data()+h->pos,*out);
    h->pos+=*out;return 1;
}
inline BOOL ReadFile(HANDLE h,void *b,DWORD n,DWORD *out,OVERLAPPED *ov){
    if(!h||h->closed){lastError=ERROR_BROKEN_PIPE;return 0;}
    if(!ov)return copyReady(h,b,n,out);
    ov->pipe=h;ov->buffer=b;ov->count=n;ov->got=0;ov->canceled=false;
    if(ticks>=h->ready&&h->pos<h->data.size()){
        copyReady(h,b,n,&ov->got);*out=ov->got;ov->hEvent->signaled=true;return 1;
    }
    *out=0;ov->active=true;ov->hEvent->pending=ov;lastError=ERROR_IO_PENDING;return 0;
}
inline HANDLE CreateEventA(SECURITY_ATTRIBUTES*,BOOL,BOOL initial,const char*){
    auto h=new FakeHandle;h->event=true;h->signaled=initial;++liveEvents;return h;
}
inline BOOL ResetEvent(HANDLE h){assert(h&&h->event&&!h->pending);h->signaled=false;return 1;}
inline BOOL CancelIoEx(HANDLE,OVERLAPPED *ov){
    if(!ov->active){lastError=ERROR_NOT_FOUND;return 0;}
    ++cancels;ov->active=false;ov->canceled=true;ov->hEvent->pending=nullptr;ov->hEvent->signaled=true;return 1;
}
inline BOOL GetOverlappedResult(HANDLE,OVERLAPPED *ov,DWORD *out,BOOL wait){
    if(wait)++drains;
    assert(!wait||!ov->active);
    if(ov->active){lastError=ERROR_IO_INCOMPLETE;return 0;}
    if(ov->canceled){lastError=ERROR_OPERATION_ABORTED;return 0;}
    *out=ov->got;return 1;
}
inline BOOL WriteFile(HANDLE h,const void *b,DWORD n,DWORD *out,void*){
    if(!h||h->closed)return 0;
    *out=std::min(n,h->chunk);auto p=static_cast<const unsigned char*>(b);
    h->data.insert(h->data.end(),p,p+*out);return 1;
}
inline BOOL CloseHandle(HANDLE h){
    if(h&&h!=INVALID_HANDLE_VALUE){if(h->event){assert(!h->pending);--liveEvents;delete h;}else h->closed=true;}return 1;
}
inline DWORD WaitForSingleObject(HANDLE h,DWORD ms){
    if(h&&h->process&&failProcessWait)return WAIT_FAILED;
    if(!h||!h->event)return h&&h->process&&!h->closed?WAIT_TIMEOUT:WAIT_OBJECT_0;
    if(failWait)return WAIT_FAILED;
    if(h->signaled)return WAIT_OBJECT_0;
    auto ov=static_cast<OVERLAPPED*>(h->pending);assert(ov&&ov->active);
    auto p=ov->pipe;
    if(p->pos<p->data.size()&&p->ready<=ticks+ms){
        ticks=std::max(ticks,p->ready);copyReady(p,ov->buffer,ov->count,&ov->got);
        ov->active=false;h->pending=nullptr;h->signaled=true;return WAIT_OBJECT_0;
    }
    ticks+=ms;return WAIT_TIMEOUT;
}
inline BOOL TerminateProcess(HANDLE h,unsigned){if(refuseTermination)return 0;if(h)h->process=false;return 1;}
inline DWORD GetLastError(){return lastError;}
inline void SetLastError(DWORD e){lastError=e;}
inline BOOL CreatePipe(HANDLE*,HANDLE*,SECURITY_ATTRIBUTES*,DWORD){return 0;}
inline BOOL SetHandleInformation(HANDLE,DWORD,DWORD){return 1;}
extern FakeHandle namedServer,namedClient;
extern bool namedOpen,wrongPeer,failClient;
inline HANDLE CreateNamedPipeA(const char*,DWORD access,DWORD mode,DWORD instances,DWORD,DWORD,DWORD,SECURITY_ATTRIBUTES *sa){
    assert((access&FILE_FLAG_OVERLAPPED)&&(access&FILE_FLAG_FIRST_PIPE_INSTANCE)&&(mode&PIPE_REJECT_REMOTE_CLIENTS)&&instances==1&&!sa);
    namedServer={};namedClient={};namedOpen=true;return &namedServer;
}
inline HANDLE CreateFileA(const char*,DWORD,DWORD,SECURITY_ATTRIBUTES *sa,DWORD,DWORD,HANDLE){
    if(!namedOpen||failClient){lastError=ERROR_ACCESS_DENIED;return INVALID_HANDLE_VALUE;}
    assert(sa&&sa->inherit);return &namedClient;
}
inline BOOL ConnectNamedPipe(HANDLE h,OVERLAPPED *ov){assert(h==&namedServer&&ov&&ov->hEvent);lastError=ERROR_PIPE_CONNECTED;return 0;}
inline BOOL GetNamedPipeClientProcessId(HANDLE h,ULONG *peer){assert(h==&namedServer);*peer=wrongPeer?999:GetCurrentProcessId();return 1;}
inline BOOL InitializeProcThreadAttributeList(void*,DWORD,DWORD,SIZE_T *sz){*sz=64;return 1;}
inline BOOL UpdateProcThreadAttribute(void*,DWORD,size_t,void*,size_t,void*,void*){return 1;}
inline void DeleteProcThreadAttributeList(void*){}
inline BOOL CreateProcessA(const char*,char*,void*,void*,BOOL,DWORD,void*,void*,STARTUPINFOA*,PROCESS_INFORMATION*){return 0;}
inline HANDLE CreateJobObjectA(void*,const char*){return nullptr;}
inline BOOL SetInformationJobObject(HANDLE,int,void*,DWORD){return 0;}
inline BOOL AssignProcessToJobObject(HANDLE,HANDLE){return 0;}
inline DWORD ResumeThread(HANDLE){return DWORD(-1);}
inline HMODULE LoadLibraryExA(const char*,void*,DWORD){return nullptr;}
inline BOOL FreeLibrary(HMODULE){return 1;}
inline void *GetProcAddress(HMODULE,const char*){return nullptr;}
inline HANDLE GetStdHandle(DWORD id){return id==STD_INPUT_HANDLE?inputPipe:outputPipe;}
'''
TEST = r'''
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <string>
#include <utility>
#include <vector>
#include "windows.h"
#include "pe_bitness.h"
#include "j2534_bridge_protocol.cpp"
#define private public
#include "j2534_bridge_client.h"
#undef private
#include "j2534_bridge_client.cpp"
#define main helper_main
#include "host_main.cpp"
#undef main
uint64_t ticks=0;DWORD lastError=0;HANDLE inputPipe=nullptr,outputPipe=nullptr;
unsigned cancels=0,drains=0,liveEvents=0;
bool failWait=false, failProcessWait=false, refuseTermination=false;
FakeHandle namedServer,namedClient;
bool namedOpen=false,wrongPeer=false,failClient=false;
using namespace j2534_bridge;
static unsigned count=0,idles=0,vendorCalls=0;
void check(bool v){assert(v);++count;}
void idle(){++idles;}
static void save(const char *path,const std::vector<unsigned char>& b){auto f=std::fopen(path,"wb");assert(f);assert(std::fwrite(b.data(),1,b.size(),f)==b.size());std::fclose(f);}
static long vendorRead(unsigned long,PASSTHRU_MSG *msg,unsigned long *n,unsigned long timeout){
    ++vendorCalls;assert(*n==1&&timeout==50);msg->DataSize=3;msg->Data[0]=1;msg->Data[1]=2;msg->Data[2]=3;return STATUS_NOERROR;
}
static long vendorIoctl(unsigned long,unsigned long id,const void *in,void *out){
    ++vendorCalls;
    if(id==FIVE_BAUD_INIT){auto i=static_cast<const SBYTE_ARRAY*>(in);auto o=static_cast<SBYTE_ARRAY*>(out);assert(i->NumOfBytes==1&&o->NumOfBytes==2);o->BytePtr[0]=0x55;o->BytePtr[1]=0x08;return STATUS_NOERROR;}
    if(id==FAST_INIT){auto i=static_cast<const PASSTHRU_MSG*>(in);auto o=static_cast<PASSTHRU_MSG*>(out);assert(i->DataSize==1);o->DataSize=1;o->Data[0]=0x42;return STATUS_NOERROR;}
    return ERR_INVALID_IOCTL_ID;
}
int main(){
    bool x86=false;
    std::vector<unsigned char> pe(70,0);pe[0]='M';pe[1]='Z';pe[0x3c]=64;pe[64]='P';pe[65]='E';pe[68]=0x4c;pe[69]=1;
    save("fixture.dll",pe);check(IsDll32Bit("fixture.dll",x86)&&x86);
    pe[68]=0x64;pe[69]=0x86;save("fixture.dll",pe);check(IsDll32Bit("fixture.dll",x86)&&!x86);
    pe[68]=0x64;pe[69]=0xaa;save("fixture.dll",pe);check(!IsDll32Bit("fixture.dll",x86));
    pe[0]='X';save("fixture.dll",pe);check(!IsDll32Bit("fixture.dll",x86));
    pe.resize(63);save("fixture.dll",pe);check(!IsDll32Bit("fixture.dll",x86));
    check(!IsDll32Bit("missing.dll",x86));
    FakeHandle wire;wire.chunk=3;const unsigned char message[]={1,2,3,4,5};
    check(WriteFrame(&wire,Function::kPassThruReadMsgs,message,5));
    wire.ready=25;unsigned char result[5]={};check(ReadFrameExactTimed(&wire,Function::kPassThruReadMsgs,result,5,50,idle));
    check(ticks==25&&idles==2&&std::memcmp(message,result,5)==0);
    wire.pos=0;check(!ReadFrameExactTimed(&wire,Function::kHello,result,5,50));
    wire.pos=0;check(!ReadFrameExactTimed(&wire,Function::kPassThruReadMsgs,result,4,50));
    wire.pos=0;wire.data.pop_back();ticks=0;wire.ready=0;check(!ReadFrameExactTimed(&wire,Function::kPassThruReadMsgs,result,5,50));check(ticks==50);
    wire.closed=true;check(!ReadFrameExactTimed(&wire,Function::kPassThruReadMsgs,result,5,50));
    check(cancels==1&&drains==1&&liveEvents==0);
    // Event completion wakes exactly when the data becomes ready, not at a
    // polling/timer boundary. Sliced idle handling remains optional.
    FakeHandle fast;check(WriteFrame(&fast,Function::kHello,message,5));
    ticks=0;fast.ready=1;check(ReadFrameExactTimed(&fast,Function::kHello,result,5,50));
    check(ticks==1&&std::memcmp(message,result,5)==0&&liveEvents==0);
    // A wait error must cancel and drain, just like deadline expiry.
    FakeHandle stalled;ticks=0;failWait=true;
    check(!ReadFrameExactTimed(&stalled,Function::kHello,result,5,50));failWait=false;
    check(cancels==2&&drains==2&&liveEvents==0);
    // No indefinite wait or leak on a bad pointer/size.
    check(!ReadFrameExactTimed(nullptr,Function::kHello,result,5,50));
    check(!ReadFrameExactTimed(&fast,Function::kHello,nullptr,1,50));
    check(!ReadFrameExactTimed(&fast,Function::kHello,result,kMaxFramePayload+1,50));
    check(liveEvents==0);
    // Only the child-facing writer is inheritable; refuse a foreign client.
    HANDLE rx=nullptr,tx=nullptr;SECURITY_ATTRIBUTES sa{sizeof(sa),nullptr,TRUE};
    check(CreateReplyPipe(rx,tx,sa,65536)&&rx==&namedServer&&tx==&namedClient);
    CloseHandle(rx);CloseHandle(tx);
    wrongPeer=true;check(!CreateReplyPipe(rx,tx,sa,65536)&&!rx&&!tx&&namedServer.closed&&namedClient.closed);wrongPeer=false;
    failClient=true;check(!CreateReplyPipe(rx,tx,sa,65536)&&!rx&&!tx&&namedServer.closed);failClient=false;namedOpen=false;
    check(liveEvents==0);
    check(!WriteFrame(&wire,Function::kHello,nullptr,1));
    check(!WriteFrame(&wire,Function::kHello,message,kMaxFramePayload+1));
    VendorApi api;api.read_msgs=vendorRead;api.ioctl=vendorIoctl;
    FakeHandle in,out;inputPipe=&in;outputPipe=&out;
    PassThruReadMsgsRequest readReq{7,50};
    check(WriteFrame(&in,Function::kPassThruReadMsgs,&readReq,sizeof(readReq)));
    check(RunLoop(api));FrameHeader header{};PassThruReadMsgsResponse readResp{};
    check(ReadFrame(&out,header,&readResp,sizeof(readResp))&&header.function==Function::kPassThruReadMsgs);
    check(readResp.result==STATUS_NOERROR&&readResp.num_msgs==1&&readResp.msg.DataSize==3&&vendorCalls==1);
    // Wrong payload size must never call the vendor.
    in={};out={};check(WriteFrame(&in,Function::kPassThruReadMsgs,&readReq,sizeof(readReq)-1));check(!RunLoop(api)&&vendorCalls==1);
    PassThruIoctlRequest ioctlReq{};PassThruIoctlResponse ioctlResp{};ioctlReq.ioctl_id=FIVE_BAUD_INIT;ioctlReq.input_byte_count=1;ioctlReq.output_capacity=2;
    CallIoctl(api,ioctlReq,ioctlResp);check(ioctlResp.result==STATUS_NOERROR&&ioctlResp.output_byte_count==2&&ioctlResp.output_bytes[0]==0x55&&vendorCalls==2);
    ioctlReq.output_capacity=65;CallIoctl(api,ioctlReq,ioctlResp);check(ioctlResp.result==ERR_INVALID_IOCTL_VALUE&&vendorCalls==2);
    ioctlReq.ioctl_id=FAST_INIT;ioctlReq.fast_init_msg.DataSize=1;CallIoctl(api,ioctlReq,ioctlResp);check(ioctlResp.result==STATUS_NOERROR&&ioctlResp.fast_init_msg.Data[0]==0x42&&vendorCalls==3);
    ioctlReq.ioctl_id=0xffffffff;CallIoctl(api,ioctlReq,ioctlResp);check(ioctlResp.result==ERR_INVALID_IOCTL_ID&&vendorCalls==3);
    // Use real client marshaling with a preloaded fake response, and verify
    // exact frame parameters and that nested calls cannot consume a response.
    FakeHandle reqPipe,respPipe,proc;proc.process=true;
    J2534BridgeClient client("helper","driver");client.running_=true;client.process_info_.hProcess=&proc;client.to_child_write_=&reqPipe;client.from_child_read_=&respPipe;
    check(WriteFrame(&respPipe,Function::kPassThruReadMsgs,&readResp,sizeof(readResp)));
    PASSTHRU_MSG msg{};unsigned long n=1;
    client.in_call_=true;check(client.PassThruReadMsgs(7,&msg,&n,50)==ERR_FAILED&&reqPipe.data.empty()&&respPipe.pos==0&&client.IsRunning());client.in_call_=false;
    n=1;check(client.PassThruReadMsgs(7,&msg,&n,50)==STATUS_NOERROR&&n==1&&msg.DataSize==3&&msg.Data[2]==3);
    PassThruReadMsgsRequest req{};check(ReadFrame(&reqPipe,header,&req,sizeof(req))&&req.channel_id==7&&req.timeout==50);
    n=2;check(client.PassThruReadMsgs(7,&msg,&n,50)!=STATUS_NOERROR&&n==0);
    n=1;check(client.PassThruReadMsgs(7,&msg,&n,50)==ERR_FAILED&&!client.IsRunning()&&n==0);
    check(client.StopAndConfirm());
    check(!client.Start());
    check(!client.StopAndConfirm()); // no stale success from the previous host
    for(bool waitError:{false,true}){
        FakeHandle host;host.process=true;
        J2534BridgeClient blocked("helper","driver");
        blocked.process_info_.hProcess=&host;blocked.running_=true;
        failProcessWait=waitError;refuseTermination=!waitError;
        check(!blocked.StopAndConfirm()&&host.process&&host.closed);
        check(!blocked.StopAndConfirm()); // losing a handle is not proof of exit
        failProcessWait=refuseTermination=false;
    }
    std::cout<<count<<" offline bridge/PE/IPC assertions PASS (WinAPI doubles; not Windows ABI validation)\n";
}
'''
with tempfile.TemporaryDirectory() as td:
    tmp = Path(td)
    (tmp / 'windows.h').write_text(WINDOWS)
    (tmp / 'test.cpp').write_text(TEST)
    # Keep the Windows bridge sources compatible with strict C++11,
    # independently of the application and C++17 helper build settings.
    for unit in ('j2534_bridge_protocol.cpp', 'j2534_bridge_client.cpp', 'pe_bitness.cpp'):
        subprocess.run(['g++', '-std=c++11', '-pedantic-errors', '-Wall', '-Wextra', '-Werror',
                        '-I', str(tmp), '-I', str(BRIDGE), '-c', str(BRIDGE/unit),
                        '-o', str(tmp/(unit + '.o'))], check=True)
    print('3/3 Windows bridge translation units compile in C++11 (WinAPI doubles)', flush=True)
    exe = tmp / 'test'
    subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-fsanitize=undefined', '-fno-sanitize-recover=all', '-I', str(tmp), '-I', str(BRIDGE), str(tmp/'test.cpp'), str(BRIDGE/'pe_bitness.cpp'), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], cwd=tmp, check=True)
