#pragma once
#include <bolt/Project.hpp>
#include <bolt/Path.hpp>
#include <cerrno>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif
namespace bolt::project {
// OS locks release on process death, unlike stale
// directory locks. Never follow a user-provided symlink to an unrelated file.
class FileLock {
#ifdef _WIN32
    HANDLE handle=INVALID_HANDLE_VALUE;
#else
    int fd=-1;
#endif
public:
    FileLock(const fs::path& root,const std::string& filename){
        auto dir=root/".bolt"/"locks";
        for(auto p=dir;p!=root;p=p.parent_path())if(fs::is_symlink(p))throw Error({path_to_utf8(p),1,1},"build lock directory must not be a symlink","BLT4102");
        fs::create_directories(dir);auto file=dir/filename;
        if(fs::is_symlink(file))throw Error({path_to_utf8(file),1,1},"build lock must not be a symlink","BLT4102");
#ifdef _WIN32
        handle=CreateFileW(file.c_str(),GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(handle==INVALID_HANDLE_VALUE)throw std::runtime_error("cannot open project build lock");
        OVERLAPPED operation{};if(!LockFileEx(handle,LOCKFILE_EXCLUSIVE_LOCK,0,1,0,&operation)){CloseHandle(handle);handle=INVALID_HANDLE_VALUE;throw std::runtime_error("cannot acquire project build lock");}
#else
        fd=::open(file.c_str(),O_RDWR|O_CREAT|O_NOFOLLOW|O_CLOEXEC,0600);if(fd<0)throw std::runtime_error("cannot open project build lock");
        while(flock(fd,LOCK_EX)<0){if(errno==EINTR)continue;close(fd);fd=-1;throw std::runtime_error("cannot acquire project build lock");}
#endif
    }
    ~FileLock(){
#ifdef _WIN32
        if(handle!=INVALID_HANDLE_VALUE)CloseHandle(handle);
#else
        if(fd>=0)close(fd);
#endif
    }
    FileLock(const FileLock&)=delete;FileLock& operator=(const FileLock&)=delete;
};
} // namespace bolt::project
