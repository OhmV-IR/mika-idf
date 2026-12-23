#pragma once
/** A light RAII wrapper over C FILE */
#include <cstdio>

class FileHandle {
    private:
        FILE* rawHandle;
    public:
        FileHandle(FILE* file);
        ~FileHandle();
        // A copy would close the same file twice
        FileHandle(const FileHandle&) = delete;
        FileHandle& operator=(const FileHandle&) = delete;

        bool IsValid() const;

        operator FILE*() const;
        operator bool() const;
};