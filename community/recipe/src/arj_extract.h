/* ARJ extraction entry points used by the native Recipe PAPP. */
#pragma once

#include <stddef.h>
#include <stdint.h>
#include "native/recipe_services.h"

typedef struct {
  const char *entry_name;
  const char *target_path;
} recipe_arj_mapping_t;

typedef void (*recipe_arj_progress_fn)(void *context, uint64_t done,
                                       uint64_t total);

/* Extracts only explicitly mapped archive members. Existing targets are never overwritten; their size and CRC
 * must match the named member to count as installed. Returns 0 only when every mapping exists or was already
 * present and every newly extracted member passed its ARJ CRC check. */
int recipe_arj_extract(const recipe_services_t *services, const char *archive_path,
                       const recipe_arj_mapping_t *mappings, size_t mapping_count,
                       recipe_arj_progress_fn progress, void *progress_context,
                       char *error, size_t error_capacity);
