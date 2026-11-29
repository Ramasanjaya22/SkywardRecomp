// Runner for tools/test_mods_install.py: install/list/toggle/remove against a synthetic data root (no game files).
#include "mods/mods_install.h"
#include "platform.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static int rm_tree(const char *path) {
    struct stat st;
    if (stat(path, &st)) return 0;
    if (!S_ISDIR(st.st_mode)) return remove(path);
    DIR *d = opendir(path);
    if (!d) return -1;
    int bad = 0;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char child[2048];
        snprintf(child, sizeof child, "%s/%s", path, e->d_name);
        bad |= rm_tree(child);
    }
    closedir(d);
    return bad ? -1 : rmdir(path);
}
bool plat_remove_tree(const char *dir) { return rm_tree(dir) == 0; }

int main(int argc, char **argv) {
    char err[256] = {0};
    if (argc < 3) return 2;
    if (!strcmp(argv[1], "install") && argc == 7) {
        bool ok = mods_install_from_staging(argv[2], argv[3], argv[4], atoi(argv[5]), atoi(argv[6]), err, sizeof err);
        printf("%s", ok ? "OK" : err);
        return ok ? 0 : 1;
    }
    if (!strcmp(argv[1], "list") && argc == 3) {
        ModsInstalledList list = {0};
        mods_installed_load(argv[2], &list);
        for (int i = 0; i < list.n; i++)
            printf("%s|%s|%d|%d|%d|%s\n", list.items[i].name, list.items[i].title, list.items[i].source_id,
                   list.items[i].file_id, list.items[i].type, list.items[i].enabled ? "on" : "off");
        mods_installed_free(&list);
        return 0;
    }
    if (!strcmp(argv[1], "toggle") && argc == 5) {
        bool ok = mods_install_set_enabled(argv[2], argv[3], atoi(argv[4]) != 0, err, sizeof err);
        printf("%s", ok ? "OK" : err);
        return ok ? 0 : 1;
    }
    if (!strcmp(argv[1], "skip") && argc == 3) {
        printf("%s", mods_name_disabled(argv[2]) ? "skip" : "load");
        return 0;
    }
    if (!strcmp(argv[1], "remove") && argc == 4) {
        bool ok = mods_install_remove(argv[2], argv[3], err, sizeof err);
        printf("%s", ok ? "OK" : err);
        return ok ? 0 : 1;
    }
    return 2;
}
