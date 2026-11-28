// SPDX-License-Identifier: GPL-3.0-or-later
// Loaded only in a test helper: one durable write takes longer than five seconds.
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <dlfcn.h>
#include <fcntl.h>
#include <string>
#include <thread>
#include <unistd.h>

namespace {
std::atomic<bool> delayed{false};
int sync(int fd,int (*real)(int)) {
    const int saved=errno;
    const char *arm=std::getenv("WINIXCOPY_TEST_SYNC_ARM");
    if(arm&&::access(arm,F_OK)==0&&!delayed.exchange(true)){
        const auto marker=std::string(arm)+".entered";
        const int file=::open(marker.c_str(),O_CREAT|O_WRONLY|O_CLOEXEC,0600);
        if(file>=0)::close(file);
        std::this_thread::sleep_for(std::chrono::seconds(8));
    }
    errno=saved;return real(fd);
}
}
extern "C" int fsync(int fd) {
    static auto real=reinterpret_cast<int (*)(int)>(dlsym(RTLD_NEXT,"fsync"));
    return sync(fd,real);
}
extern "C" int fdatasync(int fd) {
    static auto real=reinterpret_cast<int (*)(int)>(dlsym(RTLD_NEXT,"fdatasync"));
    return sync(fd,real);
}
