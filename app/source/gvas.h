/* GVAS (UE4 save-game) cross-platform conversion.
 *
 * PS5, Switch 2 and PC builds of the same Unreal game serialize the same
 * UObject graph, uncompressed and unencrypted. The only platform-specific part
 * is the header in front of the save-game class name (engine version plus the
 * custom-version list, whose GUID *order* differs per build). Converting is
 * therefore a splice:
 *
 *     output = target[0 .. target_marker) + source[source_marker .. end)
 *
 * which is exactly what the verified stellar-blade-save-converter-v2 skill
 * does (build_output in convert_save.py). The marker is searched for, never
 * assumed to sit at 0x485.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define GVAS_ERR_LEN 160

typedef struct {
    size_t source_marker;
    size_t target_marker;
    size_t source_size;
    size_t target_size;
    size_t output_size;
    int custom_versions;          /* -1 when the header could not be parsed */
    bool custom_versions_equal;   /* sets (GUID + version) match */
} GvasReport;

/* Finds `marker` (bytes of the class-name string, e.g. "/Script/SB.SBSaveGame"). */
bool gvas_find_marker(const uint8_t *data, size_t size, const char *marker, size_t *offset);

/* Discovers the save-game class name without being told what to look for: the
 * first "/Script/..." FString whose length prefix matches. Used when pairing two
 * games by hand. */
bool gvas_detect_marker(const uint8_t *data, size_t size, char *out, size_t out_size);

/* True when the buffer starts with "GVAS". */
bool gvas_is_save(const uint8_t *data, size_t size);

/* Slices the platform header of `data`: everything before the class-name
 * length prefix. Returns a malloc'd copy in *out. */
int gvas_header_copy(const uint8_t *data, size_t size, const char *marker,
                     uint8_t **out, size_t *out_size, char *error, size_t error_size);

/* Builds target_header + source_payload. `*out` must be freed by the caller. */
int gvas_convert(const uint8_t *source, size_t source_size,
                 const uint8_t *target, size_t target_size,
                 const char *marker, uint8_t **out, size_t *out_size,
                 GvasReport *report, char *error, size_t error_size);
