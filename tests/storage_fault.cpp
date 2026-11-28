// SPDX-License-Identifier: GPL-3.0-or-later
// Faults affect only helper descriptors below a test-owned target directory.
// The publisher's local recovery journal and runtime status remain untouched.
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <fcntl.h>
#include <string>
#include <strings.h>
#include <unistd.h>

namespace {
std::string mode(const char *target) {
    const char *root=std::getenv("WINIXCOPY_TEST_STORAGE_ROOT"),*marker=std::getenv("WINIXCOPY_TEST_STORAGE_FAULT");
    if(!root||!marker||!target)return {};
    const auto prefix=std::string(root)+"/";
    if(std::strncmp(target,prefix.c_str(),prefix.size()))return {};
    const int control=::open(marker,O_RDONLY|O_CLOEXEC);if(control<0)return {};
    char value[64]={};const auto n=::read(control,value,sizeof(value)-1);::close(control);
    return n>0?std::string(value,n):std::string();
}
std::string mode(int fd) {
    char target[4096];const auto name="/proc/self/fd/"+std::to_string(fd);
    const auto length=::readlink(name.c_str(),target,sizeof(target)-1);
    if(length<0)return {};target[length]=0;
    return mode(target);
}
bool failed(const std::string &mode) {
    if(mode=="io"){errno=EIO;return true;}
    if(mode=="full"){errno=ENOSPC;return true;}
    if(mode=="readonly"){errno=EROFS;return true;}
    return false;
}
int sync(int fd,int (*real)(int)) {
    const auto action=mode(fd);if(failed(action))return -1;
    return real(fd);
}
void *sqliteSymbol(const char *name) {
    // Qt loads its SQLite plugin locally, so RTLD_NEXT alone cannot reliably
    // resolve that plugin's dependency from this preloaded fixture.
    static void *library=::dlopen("libsqlite3.so.0",RTLD_LAZY|RTLD_NOLOAD);
    void *symbol=library?::dlsym(library,name):nullptr;
    if(!symbol)::_exit(75);
    return symbol;
}
}
struct sqlite3;
struct sqlite3_stmt;
extern "C" int sqlite3_step(sqlite3_stmt *statement) {
    static auto real=reinterpret_cast<int (*)(sqlite3_stmt *)>(sqliteSymbol("sqlite3_step"));
    static auto sql=reinterpret_cast<const char *(*)(sqlite3_stmt *)>(sqliteSymbol("sqlite3_sql"));
    static auto database=reinterpret_cast<sqlite3 *(*)(sqlite3_stmt *)>(sqliteSymbol("sqlite3_db_handle"));
    static auto filename=reinterpret_cast<const char *(*)(sqlite3 *,const char *)>(sqliteSymbol("sqlite3_db_filename"));
    const int result=real(statement);
    const char *text=sql(statement);
    if(text)text+=std::strspn(text," \t\r\n");
    // SQLITE_DONE after COMMIT is the SQL transaction boundary. The first
    // fsync can instead persist a WAL header or a partially written transaction.
    if(result==101&&text&&!::strncasecmp(text,"COMMIT",6)
       &&mode(filename(database(statement),"main"))=="after-commit"){
        const auto marker=std::string(std::getenv("WINIXCOPY_TEST_STORAGE_FAULT"));
        const int control=::open(marker.c_str(),O_WRONLY|O_TRUNC|O_CLOEXEC);if(control>=0)::close(control);
        const int entered=::open((marker+".entered").c_str(),O_WRONLY|O_CREAT|O_CLOEXEC,0600);if(entered>=0)::close(entered);
        // The durable commit returned; its delivery acknowledgement is absent.
        ::_exit(76);
    }
    return result;
}
extern "C" int fsync(int fd){static auto real=reinterpret_cast<int (*)(int)>(dlsym(RTLD_NEXT,"fsync"));return sync(fd,real);}
extern "C" int fdatasync(int fd){static auto real=reinterpret_cast<int (*)(int)>(dlsym(RTLD_NEXT,"fdatasync"));return sync(fd,real);}
extern "C" ssize_t pwrite(int fd,const void *data,size_t count,off_t offset){
    static auto real=reinterpret_cast<ssize_t (*)(int,const void*,size_t,off_t)>(dlsym(RTLD_NEXT,"pwrite"));
    if(failed(mode(fd)))return -1;return real(fd,data,count,offset);
}
extern "C" ssize_t pwrite64(int fd,const void *data,size_t count,off64_t offset){
    static auto real=reinterpret_cast<ssize_t (*)(int,const void*,size_t,off64_t)>(dlsym(RTLD_NEXT,"pwrite64"));
    if(failed(mode(fd)))return -1;return real(fd,data,count,offset);
}
