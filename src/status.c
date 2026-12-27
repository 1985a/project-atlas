#include <limits.h>
#include <stdio.h>

#include "atlas.h"
#include "status.h"

void state_save_profile(const char *profile)
{
    char path[PATH_MAX], line[160];

    if (!profile || !atlas_safe_name(profile))
        return;
    atlas_mkdirs(atlas_state_dir());
    snprintf(path, sizeof(path), "%s/current-profile", atlas_state_dir());
    snprintf(line, sizeof(line), "%s\n", profile);
    atlas_write_file_atomic(path, line);
}
