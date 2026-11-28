// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <QFile>
#include <QString>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
namespace WinixCopyLog {
// Readers/exports and writers share this lock; only cleanup takes it exclusively.
// Keep it separate from the writer lease and SQLite's own POSIX locks.
class AccessLock {
    int fd = -1;
public:
    AccessLock() = default;
    AccessLock(const AccessLock &) = delete;
    ~AccessLock() { if (fd >= 0) ::close(fd); }
    bool acquire(const QString &path, bool exclusive = false) {
        if (fd >= 0) return false;
        fd = ::open(QFile::encodeName(path + ".access").constData(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK, 0600);
        struct stat info;
        if (fd >= 0 && ::fstat(fd, &info) == 0 && S_ISREG(info.st_mode) && info.st_uid == getuid() && info.st_nlink == 1
            && ::flock(fd, (exclusive ? LOCK_EX : LOCK_SH) | LOCK_NB) == 0) return true;
        if (fd >= 0) ::close(fd);
        fd = -1;
        return false;
    }
};
}
