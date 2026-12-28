#pragma once
/* A recipe may map real CD track numbers to a port's required filenames. */
#include <stdbool.h>
bool recipe_audio_mapping_valid(const char *source, const char *target);
const char *recipe_audio_run_map(const char *const *source,
                                 const char *const *target, unsigned count);
