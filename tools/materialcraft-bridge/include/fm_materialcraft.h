/* FM Engine <-> MaterialCraft bridge (C ABI).
 *
 * MaterialCraft (https://github.com/storytold/materialcraft) is MIT OR Apache-2.0.
 * Built by tools/build-materialcraft-bridge.sh into libfm_materialcraft_bridge.a.
 *
 * Threading: the bridge keeps one MaterialCraft session per calling thread.
 * Strings returned as char* are JSON: {"ok":true,"result":...} or {"ok":false,"error":"..."};
 * free them with fm_materialcraft_string_free.
 * Buffers use the FMB1 container: "FMB1" | u32 LE json length | JSON | payload; the JSON has
 * "ok" and "entries":[{..., "offset", "length"}] (payload-relative). Free with
 * fm_materialcraft_buffer_free.
 */
#ifndef FM_MATERIALCRAFT_H
#define FM_MATERIALCRAFT_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FM_MATERIALCRAFT_ABI 1u

typedef struct FmcBuffer {
    uint8_t* data;
    size_t len;
} FmcBuffer;

uint32_t fm_materialcraft_abi(void);

/* method: bridge.info | session.new | session.inspect | command.list | command.run |
 *         command.batch | library.list | material.cook */
char* fm_materialcraft_call(const char* method, const char* params_json);
char* fm_materialcraft_open(const char* name, const uint8_t* bytes, size_t len);

FmcBuffer fm_materialcraft_save(const char* name);            /* .mcraft archive          */
FmcBuffer fm_materialcraft_material(int32_t graph);            /* .mcmat (graph < 0: open) */
FmcBuffer fm_materialcraft_node_image(uint64_t node, uint32_t port, uint32_t size);
FmcBuffer fm_materialcraft_material_maps(uint32_t size);       /* raw RGBA8 per channel    */
FmcBuffer fm_materialcraft_export(const char* params_json);    /* encoded files (png, ...) */

void fm_materialcraft_string_free(char* text);
void fm_materialcraft_buffer_free(FmcBuffer buffer);

#ifdef __cplusplus
}
#endif

#endif /* FM_MATERIALCRAFT_H */
