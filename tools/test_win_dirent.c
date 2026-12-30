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
    wchar_t given[MAX_PATH], dir[MAX_PATH], full[1200] = L"\\\\?\\", any[MAX_PATH + 8];
    MultiByteToWideChar(CP_UTF8, 0, argv[1], -1, given, MAX_PATH);
    CreateDirectoryW(given, NULL);
    const DWORD n_dir = GetFullPathNameW(given, MAX_PATH, dir, NULL);
    assert(n_dir > 0 && n_dir < MAX_PATH);
    wcscat(full, dir);
    wcscat(full, L"\\");
    size_t at = wcslen(full);
    for (int i = 0; i < 200; i++) full[at++] = 0x5B57;  /* 200 letters, 600 bytes */
    full[at] = 0;
    HANDLE h = CreateFileW(full, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        fprintf(stderr, "no file in %ls: error %lu\n", dir, GetLastError());
        return 1;
    }
    CloseHandle(h);
    /* (its length as Windows has it: 600 bytes. Under Wine on Linux the file system cuts it to 255) */
    WIN32_FIND_DATAW fd;
    wcscpy(any, dir);
    wcscat(any, L"\\*\u5B57*");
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
