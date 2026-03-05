#include "port/resources.h"
#include "port/paths.h"

#include <SDL3/SDL.h>

static bool file_exists(const char* path) {
    SDL_PathInfo path_info;
    SDL_GetPathInfo(path, &path_info);
    return path_info.type == SDL_PATHTYPE_FILE;
}

static bool check_if_file_present(const char* filename) {
    char* file_path = Resources_GetPath(filename);
    bool result = file_exists(file_path);
    SDL_free(file_path);
    return result;
}

// No longer needed - GTK launcher handles resource setup before SDL init

char* Resources_GetPath(const char* file_path) {
    const char* base = Paths_GetPrefPath();
    char* full_path = NULL;

    if (file_path == NULL) {
        SDL_asprintf(&full_path, "%sresources/", base);
    } else {
        SDL_asprintf(&full_path, "%sresources/%s", base, file_path);
    }

    return full_path;
}

bool Resources_CheckIfPresent() {
    const bool afs_present = check_if_file_present("SF33RD.AFS");
    return afs_present;
}

bool Resources_RunResourceCopyingFlow() {
    // This function is no longer used as we now use GTK launcher
    // The launcher handles resource copying before SDL is initialized
    return true;
}
