/* Windows: folder listing takes names longer than 260 UTF-8 bytes (runtime/platform/win/dirent.h, issue #121). MinGW's own
 * readdir ends a UTF-8 program there. Made and removed in the folder given as the argument. No game files. */
#include <dirent.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(int argc, char **argv) {
    assert(argc == 2);
    assert(sizeof(((struct dirent *)0)->d_name) == 768);  /* (ours, not MinGW's 260) */
    assert(!opendir("no such folder"));
    wchar_t dir[MAX_PATH], full[1200], name[256];
    MultiByteToWideChar(CP_UTF8, 0, argv[1], -1, dir, MAX_PATH);
    CreateDirectoryW(dir, NULL);
    assert(GetFullPathNameW(dir, MAX_PATH, dir, NULL));
    for (int i = 0; i < 200; i++) name[i] = 0x5B57;  /* 200 letters, 600 bytes */
    name[200] = 0;
    swprintf(full, 1200, L"\\\\?\\%ls\\%ls", dir, name);
    HANDLE h = CreateFileW(full, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    assert(h != INVALID_HANDLE_VALUE);
    CloseHandle(h);
    /* (its length as Windows has it: 600 bytes. Under Wine on Linux the file system cuts it to 255) */
    WIN32_FIND_DATAW fd;
    wchar_t any[MAX_PATH + 8];
    swprintf(any, MAX_PATH + 8, L"%ls\\*\u5B57*", dir);
    HANDLE f = FindFirstFileW(any, &fd);
    assert(f != INVALID_HANDLE_VALUE);
    FindClose(f);
    const int want = WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, NULL, 0, NULL, NULL) - 1;
    assert(want == 600 || want == 255);
    DIR *d = opendir(argv[1]);
    assert(d);
    for (int pass = 0; pass < 2; pass++) {
        int longest = 0, n = 0;
        struct dirent *e;
        while ((e = readdir(d))) {
            const int l = (int)strlen(e->d_name);
            if (l > longest) longest = l;
            n++;
        }
        assert(n == 3 && longest == want);  /* ., .. and the file, its name whole */
        rewinddir(d);
    }
    assert(!closedir(d));
    DeleteFileW(full);
    RemoveDirectoryW(dir);
    puts("win dirent: ok");
    return 0;
}
