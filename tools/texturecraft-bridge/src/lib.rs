//! FM Engine <-> TextureCraft bridge.
//!
//! TextureCraft (https://github.com/storytold/texturecraft, MIT OR Apache-2.0) is a pure-Rust
//! layered PBR texture painter. This crate links its headless engine (`texturecraft-engine`, the
//! same crate its desktop, web and CLI apps drive) and exposes it to FM Engine:
//!
//! * wasm32: `wasm-bindgen` exports (`ftc_*`) loaded by `web-preview/js/texturecraft-bridge.js`.
//! * native: a C ABI (`fm_texturecraft_*`, see `include/fm_texturecraft.h`) for the C++ engine.
//!
//! Every edit goes through TextureCraft's own command table (`commands::execute`): layers, fills,
//! masks, smart materials, painting, baking — TextureCraft's behaviour, unmodified.
//!
//! Binary results use the FMB1 container shared with the MaterialCraft bridge:
//! `b"FMB1" | u32 LE json length | JSON {ok, entries: [{.., offset, length}]} | payload`.

use std::cell::RefCell;

use serde_json::{json, Value};
use texturecraft_engine::core::{Channel, MAX_RESOLUTION, MIN_RESOLUTION};
use texturecraft_engine::formats::{Dest, ExportOptions, ExportPreset, FileFormat, MapSpec, SourceRef, VirtualMap};
use texturecraft_engine::{commands, inspect, EngineError, Session};

/// Bumped whenever a method, parameter or container layout changes incompatibly.
pub const BRIDGE_ABI: u32 = 1;

/// Mesh import resolution (TextureCraft's own web default is 1024, desktop 2048).
const MESH_RESOLUTION: u32 = if cfg!(target_arch = "wasm32") { 1024 } else { 2048 };

thread_local! {
    static SESSION: RefCell<Option<Session>> = const { RefCell::new(None) };
}

fn engine_err(error: EngineError) -> String {
    error.to_string()
}

fn with_session<R>(f: impl FnOnce(&mut Session) -> Result<R, String>) -> Result<R, String> {
    SESSION.with(|cell| {
        let mut slot = cell.borrow_mut();
        if slot.is_none() {
            *slot = Some(Session::closed().map_err(engine_err)?);
        }
        f(slot.as_mut().expect("session"))
    })
}

fn install(session: Session) {
    SESSION.with(|cell| *cell.borrow_mut() = Some(session));
}

fn str_param<'a>(params: &'a Value, key: &str) -> Option<&'a str> {
    params.get(key).and_then(Value::as_str)
}

fn resolution(params: &Value, fallback: u32) -> u32 {
    params.get("resolution").and_then(Value::as_u64).map_or(fallback, |v| v.clamp(MIN_RESOLUTION as u64, MAX_RESOLUTION as u64) as u32)
}

pub const METHODS: &[&str] = &["bridge.info", "session.new", "session.inspect", "command.list", "command.run", "command.batch"];

pub fn info() -> Value {
    json!({
        "bridgeAbi": BRIDGE_ABI,
        "texturecraft": env!("CARGO_PKG_VERSION"),
        "license": "MIT OR Apache-2.0",
        "source": "https://github.com/storytold/texturecraft",
        "methods": METHODS,
        "channels": FM_CHANNELS.iter().map(|(name, _)| *name).collect::<Vec<_>>(),
    })
}

fn new_session(params: &Value) -> Result<Session, String> {
    let res = resolution(params, 1024);
    if params.get("sample").and_then(Value::as_bool).unwrap_or(false) {
        let bake = resolution(&json!({"resolution": params.get("bakeResolution").cloned().unwrap_or(json!(res))}), res);
        return texturecraft_engine::sample_session(res, bake).map_err(engine_err);
    }
    use texturecraft_engine::geom::primitives;
    let (mesh, reference) = match str_param(params, "mesh").unwrap_or("plane") {
        "plane" => (primitives::plane(1.0, 1), "builtin:plane"),
        "cube" => (primitives::cube(1.0), "builtin:cube"),
        "sphere" => (primitives::sphere(0.5, 64, 32), "builtin:sphere"),
        "material_ball" => (primitives::material_ball(), "builtin:material_ball"),
        other => return Err(format!("unknown built-in mesh `{other}` (plane, cube, sphere, material_ball)")),
    };
    Session::new_project(str_param(params, "name").unwrap_or("FM Material"), mesh, reference, None, res).map_err(engine_err)
}

fn dispatch(method: &str, params: &Value) -> Result<Value, String> {
    match method {
        "bridge.info" => Ok(info()),
        "session.new" => {
            install(new_session(params)?);
            with_session(|s| Ok(inspect::session(s)))
        }
        "session.inspect" => with_session(|s| Ok(inspect::session(s))),
        "command.list" => with_session(|s| Ok(commands::list(s, str_param(params, "filter")))),
        "command.run" => {
            let id = str_param(params, "id").ok_or_else(|| "`id` is required".to_string())?.to_string();
            let command_params = params.get("params").cloned().unwrap_or_else(|| json!({}));
            with_session(|s| commands::execute(s, &id, &command_params).map_err(engine_err))
        }
        "command.batch" => {
            let steps = params.get("steps").and_then(Value::as_array).ok_or_else(|| "`steps` must be a list of {id, params?}".to_string())?.clone();
            with_session(|s| {
                let mut results = Vec::new();
                for (index, step) in steps.iter().enumerate() {
                    let id = str_param(step, "id").unwrap_or_default();
                    match commands::execute(s, id, &step.get("params").cloned().unwrap_or_else(|| json!({}))) {
                        Ok(value) => results.push(value),
                        Err(error) => return Ok(json!({"completed": results.len(), "results": results, "failed": {"index": index, "id": id, "error": error.to_string()}})),
                    }
                }
                Ok(json!({"completed": results.len(), "results": results, "failed": null}))
            })
        }
        other => Err(format!("unknown method `{other}` (see bridge.info.methods)")),
    }
}

fn reply(result: Result<Value, String>) -> String {
    match result {
        Ok(result) => json!({"ok": true, "result": result}).to_string(),
        Err(error) => json!({"ok": false, "error": error}).to_string(),
    }
}

/// JSON request -> `{ok: true, result}` or `{ok: false, error}`.
pub fn call(method: &str, params_json: &str) -> String {
    let params = if params_json.trim().is_empty() {
        json!({})
    } else {
        match serde_json::from_str::<Value>(params_json) {
            Ok(value) => value,
            Err(error) => return reply(Err(format!("params are not JSON: {error}"))),
        }
    };
    reply(dispatch(method, &params))
}

fn extension(name: &str) -> String {
    name.rsplit_once('.').map(|(_, ext)| ext.to_ascii_lowercase()).unwrap_or_default()
}

const MESH_EXTS: &[&str] = &["gltf", "glb", "fbx", "dae", "usd", "usda", "usdc", "usdz", "abc", "obj", "ply", "stl"];
const IMAGE_EXTS: &[&str] = &["png", "jpg", "jpeg", "tga", "tif", "tiff", "bmp", "webp", "exr", "hdr"];

/// Load a file the way TextureCraft's own web build does: `.tcraft` project → new session; mesh →
/// new project; `.mcmat` / `.mcraft` / `.tcmat` → smart material layer; image → resource.
pub fn open(name: &str, bytes: &[u8]) -> String {
    let ext = extension(name);
    let stem = name.rsplit(['/', '\\']).next().unwrap_or(name).rsplit_once('.').map_or(name, |(s, _)| s).to_string();
    reply((|| {
        if ext == texturecraft_engine::core::PROJECT_EXT {
            install(Session::from_project_bytes(bytes).map_err(engine_err)?);
            return with_session(|s| Ok(json!({"kind": "project", "session": inspect::session(s)})));
        }
        if MESH_EXTS.contains(&ext.as_str()) {
            install(Session::from_mesh_bytes(name, bytes, MESH_RESOLUTION, &stem).map_err(engine_err)?);
            return with_session(|s| Ok(json!({"kind": "mesh", "session": inspect::session(s)})));
        }
        if matches!(ext.as_str(), "mcmat" | "mcraft" | "tcmat") {
            return with_session(|s| {
                if !s.project_open {
                    *s = new_session(&json!({}))?;
                }
                let layer = s.add_smart_material_bytes(bytes).map_err(engine_err)?;
                Ok(json!({"kind": "material", "layer": layer.0, "session": inspect::session(s)}))
            });
        }
        if IMAGE_EXTS.contains(&ext.as_str()) {
            return with_session(|s| {
                let resource = s.import_resource_bytes(name, bytes.to_vec()).map_err(engine_err)?;
                Ok(json!({"kind": "resource", "name": resource}))
            });
        }
        Err(format!("`{name}`: TextureCraft opens .tcraft, meshes, .mcmat/.mcraft/.tcmat materials and images"))
    })())
}

/// Install a MaterialCraft material cooked by MaterialCraft's own exporter as a smart-material fill
/// layer, without materialcraft-cli. `cooked` is the FMB1 container the MaterialCraft bridge's
/// `export({profile:"maps"})` returns: header {ok, entries[{name, offset, length}], report{maps,
/// material}} + the encoded map files. `source` (the .mcmat bytes, may be empty) is kept with the
/// layer for later re-cooks on a desktop. Mirrors texturecraft link_job: usage -> channel ("diffuse"
/// -> baseColor unless a baseColor map exists), each channel once, CookedMap::decode within the
/// session's link memory budget, then Session::add_cooked_material (one undo step).
pub fn add_cooked_material(cooked: &[u8], source: &[u8]) -> String {
    use std::sync::Arc;
    use texturecraft_engine::link_cmds::{CookedMap, CookedMaterial, MaterialInterface};
    use texturecraft_engine::materials::Place;
    reply((|| {
        if cooked.len() < 8 || &cooked[..4] != b"FMB1" {
            return Err("expected the FMB1 container of MaterialCraft's export (profile maps)".to_string());
        }
        let n = u32::from_le_bytes([cooked[4], cooked[5], cooked[6], cooked[7]]) as usize;
        let header: Value = cooked.get(8..8 + n).ok_or("truncated FMB1 header").and_then(|h| serde_json::from_slice::<Value>(h).map_err(|_| "FMB1 header is not JSON"))?;
        if header["ok"] != json!(true) {
            return Err(format!("MaterialCraft export failed: {}", header["error"].as_str().unwrap_or("unknown error")));
        }
        let payload = &cooked[8 + n..];
        let file = |name: &str| -> Option<&[u8]> {
            let entry = header["entries"].as_array()?.iter().find(|e| e["name"].as_str() == Some(name))?;
            let (off, len) = (entry["offset"].as_u64()? as usize, entry["length"].as_u64()? as usize);
            payload.get(off..off.checked_add(len)?)
        };
        let report = &header["report"];
        let interface: MaterialInterface =
            serde_json::from_value(report["material"].clone()).map_err(|e| format!("export report has no material interface: {e}"))?;
        let entries = report["maps"].as_array().ok_or("export report has no maps (use profile \"maps\")")?;
        let has_base_color = entries.iter().any(|m| m["usage"].as_str() == Some(Channel::BaseColor.id()));
        with_session(|s| {
            if !s.project_open {
                *s = new_session(&json!({}))?;
            }
            let mut budget = s.link_memory_budget();
            let mut maps: Vec<CookedMap> = Vec::new();
            let mut size = 0u32;
            for m in entries.iter().rev() {
                let usage = m["usage"].as_str().unwrap_or("");
                let channel = if usage == "diffuse" { Some(Channel::BaseColor) } else { Channel::ALL.into_iter().find(|c| c.id() == usage) };
                let Some(channel) = channel else { continue };
                if (usage == "diffuse" && has_base_color) || maps.iter().any(|x| x.channel == channel) {
                    continue;
                }
                let name = m["file"].as_str().ok_or("map without a file name")?;
                let dims = m["size"].as_array().and_then(|a| Some([a.first()?.as_u64()? as u32, a.get(1)?.as_u64()? as u32])).ok_or_else(|| format!("{usage} map has no size"))?;
                let bytes = file(name).ok_or_else(|| format!("{name} is listed in the report but not in the container"))?;
                maps.push(CookedMap::decode(channel, bytes.to_vec(), dims, &mut budget).map_err(engine_err)?);
                size = size.max(dims[0]).max(dims[1]);
            }
            if maps.is_empty() {
                return Err("MaterialCraft returned no paintable map usages".to_string());
            }
            let material = CookedMaterial::new(interface, maps, size);
            let layer = s.add_cooked_material(&material, Arc::new(source.to_vec()), "mcmat", Place::Selection).map_err(engine_err)?;
            Ok(json!({"kind": "material", "layer": layer.0, "session": inspect::session(s)}))
        })
    })())
}

// ---- binary container --------------------------------------------------------------------

fn frame(header: &Value, payload: &[u8]) -> Vec<u8> {
    let text = header.to_string();
    let mut out = Vec::with_capacity(8 + text.len() + payload.len());
    out.extend_from_slice(b"FMB1");
    out.extend_from_slice(&(text.len() as u32).to_le_bytes());
    out.extend_from_slice(text.as_bytes());
    out.extend_from_slice(payload);
    out
}

fn packed(result: Result<(Vec<Value>, Vec<u8>, Value), String>) -> Vec<u8> {
    match result {
        Ok((entries, payload, extra)) => {
            let mut header = json!({"ok": true, "entries": entries});
            if let Value::Object(map) = extra {
                for (key, value) in map {
                    header[key] = value;
                }
            }
            frame(&header, &payload)
        }
        Err(error) => frame(&json!({"ok": false, "error": error}), &[]),
    }
}

fn push(entries: &mut Vec<Value>, payload: &mut Vec<u8>, mut entry: Value, bytes: &[u8]) {
    entry["offset"] = json!(payload.len());
    entry["length"] = json!(bytes.len());
    payload.extend_from_slice(bytes);
    entries.push(entry);
}

/// Save the open project as `.tcraft`.
pub fn save() -> Vec<u8> {
    packed(with_session(|s| {
        let bytes = s.to_project_bytes().map_err(engine_err)?;
        let (mut entries, mut payload) = (Vec::new(), Vec::new());
        push(&mut entries, &mut payload, json!({"kind": "tcraft"}), &bytes);
        Ok((entries, payload, json!({})))
    }))
}

/// FM material channels and the TextureCraft sources that fill them (RGB, or L for gray maps).
const FM_CHANNELS: &[(&str, &[(Dest, Src)])] = &[
    ("baseColor", &[(Dest::R, Src::C(Channel::BaseColor, 0)), (Dest::G, Src::C(Channel::BaseColor, 1)), (Dest::B, Src::C(Channel::BaseColor, 2))]),
    ("normal", &[(Dest::R, Src::V(VirtualMap::NormalOpenGl, 0)), (Dest::G, Src::V(VirtualMap::NormalOpenGl, 1)), (Dest::B, Src::V(VirtualMap::NormalOpenGl, 2))]),
    ("roughness", &[(Dest::L, Src::C(Channel::Roughness, 0))]),
    ("metallic", &[(Dest::L, Src::C(Channel::Metallic, 0))]),
    ("height", &[(Dest::L, Src::C(Channel::Height, 0))]),
    ("ambientOcclusion", &[(Dest::L, Src::V(VirtualMap::AoMixed, 0))]),
    ("emissive", &[(Dest::R, Src::C(Channel::Emissive, 0)), (Dest::G, Src::C(Channel::Emissive, 1)), (Dest::B, Src::C(Channel::Emissive, 2))]),
    ("opacity", &[(Dest::L, Src::C(Channel::Opacity, 0))]),
];

#[derive(Clone, Copy)]
enum Src {
    C(Channel, u8),
    V(VirtualMap, u8),
}

impl Src {
    fn source(self) -> SourceRef {
        match self {
            Src::C(channel, component) => SourceRef::Channel { channel, component },
            Src::V(map, component) => SourceRef::Virtual { map, component },
        }
    }
}

const FILE_PREFIX: &str = "fmch_";

fn fm_preset() -> ExportPreset {
    ExportPreset {
        name: "FM Engine channels".into(),
        maps: FM_CHANNELS
            .iter()
            .map(|(name, channels)| MapSpec {
                file: format!("{FILE_PREFIX}{name}"),
                format: FileFormat::Png,
                bit_depth: 8,
                channels: channels.iter().map(|(dest, src)| (*dest, src.source())).collect(),
                inverted: Vec::new(),
            })
            .collect(),
    }
}

/// The composited texture set as raw RGBA8 planes, one per FM channel the set has
/// (TextureCraft's own exporter renders them; the bridge decodes the 8-bit PNGs).
pub fn texture_maps(set: u32, size: u32) -> Vec<u8> {
    packed(with_session(|s| {
        if !s.project_open {
            return Err("no TextureCraft project is open".into());
        }
        let mut options = ExportOptions::new(fm_preset());
        if size != 0 {
            options.size = Some(size.clamp(MIN_RESOLUTION, MAX_RESOLUTION).next_power_of_two().min(MAX_RESOLUTION));
        }
        let files = s.export_files(&[set as usize], &options).map_err(engine_err)?;
        let (mut entries, mut payload) = (Vec::new(), Vec::new());
        let mut warnings = Vec::new();
        for file in files {
            let stem = file.name.rsplit_once('.').map_or(file.name.as_str(), |(stem, _)| stem);
            let Some(channel) = FM_CHANNELS.iter().map(|(name, _)| *name).find(|name| stem.ends_with(&format!("{FILE_PREFIX}{name}"))) else { continue };
            let image = image::load_from_memory_with_format(&file.bytes, image::ImageFormat::Png).map_err(|e| format!("{}: {e}", file.name))?.to_rgba8();
            if image.width() != image.height() {
                warnings.push(format!("{channel}: {}x{} is not square; skipped", image.width(), image.height()));
                continue;
            }
            warnings.extend(file.warnings);
            push(&mut entries, &mut payload, json!({"channel": channel, "width": image.width(), "height": image.height(), "format": "rgba8"}), image.as_raw());
        }
        Ok((entries, payload, json!({"warnings": warnings})))
    }))
}

/// TextureCraft's exporter in memory (`preset` name or object, `format`, `size`, `padding`, ...).
pub fn export(set: u32, params_json: &str) -> Vec<u8> {
    packed((|| {
        let params: Value = if params_json.trim().is_empty() { json!({}) } else { serde_json::from_str(params_json).map_err(|e| format!("params are not JSON: {e}"))? };
        with_session(|s| {
            let options = texturecraft_engine::file_cmds::export_options(s, &params, "fm.export").map_err(engine_err)?;
            let files = s.export_files(&[set as usize], &options).map_err(engine_err)?;
            let (mut entries, mut payload) = (Vec::new(), Vec::new());
            for file in files {
                push(&mut entries, &mut payload, json!({"name": file.name, "width": file.width, "height": file.height, "warnings": file.warnings}), &file.bytes);
            }
            Ok((entries, payload, json!({})))
        })
    })())
}

// ---- wasm32 ----------------------------------------------------------------------------------

#[cfg(target_arch = "wasm32")]
mod web {
    use wasm_bindgen::prelude::*;

    #[wasm_bindgen]
    pub fn ftc_abi() -> u32 {
        super::BRIDGE_ABI
    }
    #[wasm_bindgen]
    pub fn ftc_call(method: &str, params_json: &str) -> String {
        super::call(method, params_json)
    }
    #[wasm_bindgen]
    pub fn ftc_open(name: &str, bytes: &[u8]) -> String {
        super::open(name, bytes)
    }
    #[wasm_bindgen]
    pub fn ftc_save() -> Vec<u8> {
        super::save()
    }
    #[wasm_bindgen]
    pub fn ftc_texture_maps(set: u32, size: u32) -> Vec<u8> {
        super::texture_maps(set, size)
    }
    #[wasm_bindgen]
    pub fn ftc_export(set: u32, params_json: &str) -> Vec<u8> {
        super::export(set, params_json)
    }
    #[wasm_bindgen]
    pub fn ftc_add_cooked_material(cooked: &[u8], source: &[u8]) -> String {
        super::add_cooked_material(cooked, source)
    }
}

// ---- native C ABI ----------------------------------------------------------------------------

#[cfg(not(target_arch = "wasm32"))]
mod native {
    use std::ffi::{c_char, CStr, CString};
    use std::ptr;

    #[repr(C)]
    pub struct FtcBuffer {
        pub data: *mut u8,
        pub len: usize,
    }

    fn buffer(bytes: Vec<u8>) -> FtcBuffer {
        let boxed = bytes.into_boxed_slice();
        let len = boxed.len();
        FtcBuffer { data: Box::into_raw(boxed) as *mut u8, len }
    }

    fn string(text: String) -> *mut c_char {
        CString::new(text.replace('\0', " ")).map_or(ptr::null_mut(), CString::into_raw)
    }

    unsafe fn text<'a>(text: *const c_char) -> &'a str {
        if text.is_null() {
            ""
        } else {
            unsafe { CStr::from_ptr(text) }.to_str().unwrap_or("")
        }
    }

    #[unsafe(no_mangle)]
    pub extern "C" fn fm_texturecraft_abi() -> u32 {
        super::BRIDGE_ABI
    }

    /// # Safety
    /// NULL or NUL-terminated UTF-8 strings.
    #[unsafe(no_mangle)]
    pub unsafe extern "C" fn fm_texturecraft_call(method: *const c_char, params_json: *const c_char) -> *mut c_char {
        string(super::call(unsafe { text(method) }, unsafe { text(params_json) }))
    }

    /// # Safety
    /// `name` NUL-terminated; `bytes` valid for `len` bytes (or NULL when `len` is 0).
    #[unsafe(no_mangle)]
    pub unsafe extern "C" fn fm_texturecraft_open(name: *const c_char, bytes: *const u8, len: usize) -> *mut c_char {
        let data: &[u8] = if bytes.is_null() || len == 0 { &[] } else { unsafe { std::slice::from_raw_parts(bytes, len) } };
        string(super::open(unsafe { text(name) }, data))
    }

    #[unsafe(no_mangle)]
    pub extern "C" fn fm_texturecraft_save() -> FtcBuffer {
        buffer(super::save())
    }

    #[unsafe(no_mangle)]
    pub extern "C" fn fm_texturecraft_texture_maps(set: u32, size: u32) -> FtcBuffer {
        buffer(super::texture_maps(set, size))
    }

    /// # Safety
    /// `params_json` NULL or NUL-terminated UTF-8.
    #[unsafe(no_mangle)]
    pub unsafe extern "C" fn fm_texturecraft_export(set: u32, params_json: *const c_char) -> FtcBuffer {
        buffer(super::export(set, unsafe { text(params_json) }))
    }

    /// # Safety
    /// `text` must come from a `fm_texturecraft_*` function returning `char*` (or be NULL).
    #[unsafe(no_mangle)]
    pub unsafe extern "C" fn fm_texturecraft_string_free(text: *mut c_char) {
        if !text.is_null() {
            drop(unsafe { CString::from_raw(text) });
        }
    }

    /// # Safety
    /// `buffer` must come from a `fm_texturecraft_*` function returning `FtcBuffer`.
    #[unsafe(no_mangle)]
    pub unsafe extern "C" fn fm_texturecraft_buffer_free(buffer: FtcBuffer) {
        if !buffer.data.is_null() {
            drop(unsafe { Box::from_raw(ptr::slice_from_raw_parts_mut(buffer.data, buffer.len)) });
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn ok(reply: &str) -> Value {
        let v: Value = serde_json::from_str(reply).expect("reply is JSON");
        assert_eq!(v["ok"], json!(true), "reply: {reply}");
        v["result"].clone()
    }

    fn unpack(bytes: &[u8]) -> (Value, &[u8]) {
        assert_eq!(&bytes[..4], b"FMB1");
        let n = u32::from_le_bytes(bytes[4..8].try_into().unwrap()) as usize;
        (serde_json::from_slice(&bytes[8..8 + n]).unwrap(), &bytes[8 + n..])
    }

    #[test]
    fn plane_project_paints_and_exports_fm_channels() {
        assert_eq!(ok(&call("bridge.info", ""))["bridgeAbi"], json!(BRIDGE_ABI));
        ok(&call("session.new", r#"{"mesh":"plane","resolution":256}"#));
        let commands = ok(&call("command.list", "{}"));
        assert!(commands.as_array().is_some_and(|list| list.len() > 50), "TextureCraft command table");

        let bytes1 = texture_maps(0, 256);
        let (header, payload) = unpack(&bytes1);
        assert_eq!(header["ok"], json!(true), "{header}");
        let entries = header["entries"].as_array().unwrap();
        assert!(entries.iter().any(|e| e["channel"] == json!("baseColor")), "{header}");
        for e in entries {
            assert_eq!(e["length"].as_u64().unwrap(), e["width"].as_u64().unwrap() * e["height"].as_u64().unwrap() * 4);
        }
        assert_eq!(payload.len() as u64, entries.iter().map(|e| e["length"].as_u64().unwrap()).sum::<u64>());

        let bytes2 = save();
        let (header, payload) = unpack(&bytes2);
        assert_eq!(header["ok"], json!(true), "{header}");
        let reopened = ok(&open("t.tcraft", payload));
        assert_eq!(reopened["kind"], json!("project"));

        let bad: Value = serde_json::from_str(&call("command.run", r#"{"id":"no.such.command"}"#)).unwrap();
        assert_eq!(bad["ok"], json!(false));
    }
}
