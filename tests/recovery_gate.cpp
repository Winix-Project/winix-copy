// SPDX-License-Identifier: GPL-3.0-or-later
// Deterministic lifecycle scheduling, restricted to this test's recovery tree.
#include <atomic>
#include <cstdlib>
#include <dlfcn.h>
#include <fcntl.h>
#include <string>
#include <sys/file.h>
#include <unistd.h>

namespace {
std::string target(int fd) {
    char value[4096];
    const auto length=::readlink(("/proc/self/fd/"+std::to_string(fd)).c_str(),value,sizeof(value));
    return length<0?std::string():std::string(value,size_t(length));
}
void gate(int fd,const char *kind,bool producer) {
    const auto configured=std::getenv("WINIXCOPY_TEST_GATE_KIND");
    const auto root=std::getenv("WINIXCOPY_TEST_GATE_RECOVERY");
    const auto marker=std::getenv("WINIXCOPY_TEST_GATE");
    if(!configured||!root||!marker||std::string(configured)!=kind)return;
    const auto file=target(fd);
    if(!file.starts_with(std::string(root)+"/"))return;
    char executable[4096];const auto size=::readlink("/proc/self/exe",executable,sizeof(executable));
    if(size<0)return;
    const bool publisher=std::string(executable,size_t(size)).ends_with("/winixcopy-log-recovery-driver");
    if(producer!=publisher)return;
    if(std::string(kind)=="publisher-seal"){
        if(::access((file+"/closed.json").c_str(),F_OK))return;
    }else if(!file.ends_with("/publisher.lease"))return;
    const auto base=std::string(marker);
    if(::access((base+".armed").c_str(),F_OK))return;
    static std::atomic_bool entered=false;
    if(entered.exchange(true))return;
    const int ready=::open((base+".ready").c_str(),O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC,0600);
    if(ready<0)return;
    ::close(ready);
    for(int i=0;i<2000;++i){
        if(!::access((base+".release").c_str(),F_OK))return;
        ::usleep(10000);
    }
    const int timeout=::open((base+".timeout").c_str(),O_WRONLY|O_CREAT|O_CLOEXEC,0600);
    if(timeout>=0)::close(timeout);
}
}
extern "C" int flock(int fd,int flags) {
    static auto real=reinterpret_cast<int (*)(int,int)>(dlsym(RTLD_NEXT,"flock"));
    if(flags&LOCK_EX){gate(fd,"publisher-lock",true);gate(fd,"worker-scan",false);}
    return real(fd,flags);
}
extern "C" int fsync(int fd) {
    static auto real=reinterpret_cast<int (*)(int)>(dlsym(RTLD_NEXT,"fsync"));
    gate(fd,"publisher-seal",true);
    return real(fd);
}
