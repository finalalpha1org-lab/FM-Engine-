/* FM Engine <-> TextureCraft bridge (C ABI).
 *
 * TextureCraft (https://github.com/storytold/texturecraft) is MIT OR Apache-2.0.
 * Built by `tools/build-craft-bridge.sh texturecraft native` into libfm_texturecraft_bridge.a.
 *
 * Threading: the bridge keeps one TextureCraft session per calling thread.
 * Strings returned as char* are JSON: {"ok":true,"result":...} or {"ok":false,"error":"..."};
 * free them with fm_texturecraft_string_free.
 * Buffers use the FMB1 container: "FMB1" | u32 LE json length | JSON | payload; the JSON has
 * "ok" and "entries":[{..., "offset", "length"}] (payload-relative). Free with
 * fm_texturecraft_buffer_free.
 */
#ifndef FM_TEXTURECRAFT_H
#define FM_TEXTURECRAFT_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FM_TEXTURECRAFT_ABI 1u

typedef struct FtcBuffer {
    uint8_t* data;
    size_t len;
} FtcBuffer;

uint32_t fm_texturecraft_abi(void);

/* method: bridge.info | session.new {sample?, mesh?: plane|cube|sphere|material_ball, resolution?} |
 *         session.inspect | command.list | command.run {id, params} | command.batch {steps} */
char* fm_texturecraft_call(const char* method, const char* params_json);
/* .tcraft project, mesh (glb/gltf/fbx/obj/...), .mcmat/.mcraft/.tcmat smart material, image */
char* fm_texturecraft_open(const char* name, const uint8_t* bytes, size_t len);

FtcBuffer fm_texturecraft_save(void);                                   /* .tcraft            */
FtcBuffer fm_texturecraft_texture_maps(uint32_t set, uint32_t size);    /* raw RGBA8 per FM channel */
FtcBuffer fm_texturecraft_export(uint32_t set, const char* params_json); /* encoded files      */

void fm_texturecraft_string_free(char* text);
void fm_texturecraft_buffer_free(FtcBuffer buffer);

#ifdef __cplusplus
}
#endif

#endif /* FM_TEXTURECRAFT_H */
