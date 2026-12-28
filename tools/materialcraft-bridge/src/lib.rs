//! FM Engine <-> MaterialCraft bridge.
//!
//! MaterialCraft (https://github.com/storytold/materialcraft, MIT OR Apache-2.0) is a pure-Rust
//! node-based material authoring tool. This crate links its headless engine (the same
//! `materialcraft-engine` crate its desktop, web and CLI apps drive) and exposes it to FM Engine:
//!
//! * wasm32: `wasm-bindgen` exports (`fmc_*`) loaded by `web-preview/js/materialcraft-bridge.js`.
//! * native: a C ABI (`fm_materialcraft_*`, see `include/fm_materialcraft.h`) linked into the C++
//!   engine as a static library.
//!
//! Every request goes through MaterialCraft's own command table (`commands::execute_request`), so
//! the node catalog, parameters, cooking and file formats are MaterialCraft's, unmodified.
//!
//! Binary results use one container ("FMB1"): `b"FMB1" | u32 LE json length | JSON | payload`.
//! The JSON always has `ok` and, on success, `entries: [{.., offset, length}]` (payload-relative).

use std::cell::RefCell;

use materialcraft_engine::core::NodeId;
use materialcraft_engine::{commands, file_cmds, graph_pixels, inspect, material_bake, material_cmds, EngineError, Session};
use serde_json::{json, Value};

/// Bumped whenever a method, parameter or container layout changes incompatibly.
pub const BRIDGE_ABI: u32 = 1;

/// Largest image side the bridge hands out (matches MaterialCraft's own 8192 graph limit).
const MAX_SIDE: u32 = 8192;

thread_local! {
    // One session per thread: the web editor is single-threaded; native callers use one thread.
    static SESSION: RefCell<Option<Session>> = const { RefCell::new(None) };
}

fn with_session<R>(f: impl FnOnce(&mut Session) -> Result<R, String>) -> Result<R, String> {
    SESSION.with(|cell| {
        let mut slot = cell.borrow_mut();
        let session = slot.get_or_insert_with(materialcraft_engine::new_session);
        f(session)
    })
}

fn engine_err(error: EngineError) -> String {
    error.to_string()
}

/// The bridge never touches the host file system: linked files must be embedded in the package.
fn no_file_access(path: &str) -> materialcraft_engine::Result<Vec<u8>> {
    Err(EngineError::Other(format!("`{path}`: the FM bridge has no file access; embed the resource in the package")))
}

fn str_param<'a>(params: &'a Value, key: &str) -> Option<&'a str> {
    params.get(key).and_then(Value::as_str)
}

fn index_param(params: &Value, key: &str) -> Option<usize> {
    params.get(key).and_then(Value::as_u64).and_then(|v| usize::try_from(v).ok())
}

/// Bridge, engine and ABI identification.
pub fn info() -> Value {
    json!({
        "bridgeAbi": BRIDGE_ABI,
        "materialcraft": env!("CARGO_PKG_VERSION"),
        "license": "MIT OR Apache-2.0",
        "source": "https://github.com/storytold/materialcraft",
        "methods": METHODS,
    })
}

pub const METHODS: &[&str] = &[
    "bridge.info",
    "session.new",
    "session.inspect",
    "command.list",
    "command.run",
    "command.batch",
    "library.list",
    "material.cook",
];

fn inspect_session(session: &mut Session, graph: Option<usize>) -> Value {
    session.cook_if_dirty();
    inspect::session(session, graph)
}

fn run_command(session: &mut Session, id: &str, params: &Value) -> Result<Value, String> {
    commands::execute_request(session, id, params).map_err(engine_err)
}

fn dispatch(method: &str, params: &Value) -> Result<Value, String> {
    match method {
        "bridge.info" => Ok(info()),
        "session.new" => {
            let sample = params.get("sample").and_then(Value::as_bool).unwrap_or(false);
            let session = if sample { materialcraft_engine::sample_session() } else { materialcraft_engine::new_session() };
            SESSION.with(|cell| *cell.borrow_mut() = Some(session));
            with_session(|s| Ok(inspect_session(s, None)))
        }
        "session.inspect" => with_session(|s| Ok(inspect_session(s, index_param(params, "graph")))),
        "command.list" => with_session(|s| Ok(commands::list(s, str_param(params, "filter")))),
        "library.list" => with_session(|s| run_command(s, "library.list", params)),
        "command.run" => {
            let id = str_param(params, "id").ok_or_else(|| "`id` is required".to_string())?.to_string();
            let command_params = params.get("params").cloned().unwrap_or(Value::Null);
            with_session(|s| run_command(s, &id, &command_params))
        }
        "command.batch" => {
            let steps = params.get("steps").and_then(Value::as_array).ok_or_else(|| "`steps` must be a list of {id, params?}".to_string())?.clone();
            with_session(|s| {
                let mut results = Vec::new();
                for (index, step) in steps.iter().enumerate() {
                    let id = str_param(step, "id").unwrap_or_default();
                    match run_command(s, id, &step.get("params").cloned().unwrap_or(Value::Null)) {
                        Ok(value) => results.push(value),
                        Err(error) => {
                            return Ok(json!({"completed": results.len(), "results": results, "failed": {"index": index, "id": id, "error": error}}));
                        }
                    }
                }
                Ok(json!({"completed": results.len(), "results": results, "failed": null}))
            })
        }
        "material.cook" => with_session(|s| {
            s.cook_if_dirty();
            material_bake::cook(s, params, no_file_access).map_err(engine_err)
        }),
        other => Err(format!("unknown method `{other}` (see bridge.info.methods)")),
    }
}

/// JSON request -> JSON reply `{ok: true, result}` or `{ok: false, error}`.
pub fn call(method: &str, params_json: &str) -> String {
    let params = if params_json.trim().is_empty() {
        Value::Null
    } else {
        match serde_json::from_str::<Value>(params_json) {
            Ok(value) => value,
            Err(error) => return json!({"ok": false, "error": format!("params are not JSON: {error}")}).to_string(),
        }
    };
    reply(dispatch(method, &params))
}

fn reply(result: Result<Value, String>) -> String {
    match result {
        Ok(result) => json!({"ok": true, "result": result}).to_string(),
        Err(error) => json!({"ok": false, "error": error}).to_string(),
    }
}

/// Open an `.mcraft` / `.sbs` / `.mcmat` package from memory (the name's extension selects the
/// format) into a fresh session. FM edits one MaterialCraft document at a time, and a fresh
/// session guarantees the given bytes are loaded (MaterialCraft re-activates an already open
/// document of the same name instead of reading it again). `open_bytes_scoped` with a reader that
/// always declines keeps the bridge off the host file system (`open_bytes` would read linked
/// files next to `name` on native targets); linked resources must be embedded in the package.
pub fn open(name: &str, bytes: &[u8]) -> String {
    let mut session = materialcraft_engine::new_session();
    let result = file_cmds::open_bytes_scoped(&mut session, bytes, name, &|_| None).map_err(engine_err);
    reply(result.and_then(|()| {
        SESSION.with(|cell| *cell.borrow_mut() = Some(session));
        with_session(|s| Ok(inspect_session(s, None)))
    }))
}

// ---- binary container ----------------------------------------------------------------------

struct Pack {
    entries: Vec<Value>,
    payload: Vec<u8>,
}

impl Pack {
    fn new() -> Pack {
        Pack { entries: Vec::new(), payload: Vec::new() }
    }

    fn push(&mut self, mut entry: Value, bytes: &[u8]) {
        entry["offset"] = json!(self.payload.len());
        entry["length"] = json!(bytes.len());
        self.payload.extend_from_slice(bytes);
        self.entries.push(entry);
    }

    fn finish(self, extra: Value) -> Vec<u8> {
        let mut header = json!({"ok": true, "entries": self.entries});
        if let Value::Object(map) = extra {
            for (key, value) in map {
                header[key] = value;
            }
        }
        frame(&header, &self.payload)
    }
}

fn frame(header: &Value, payload: &[u8]) -> Vec<u8> {
    let text = header.to_string();
    let mut out = Vec::with_capacity(8 + text.len() + payload.len());
    out.extend_from_slice(b"FMB1");
    out.extend_from_slice(&(text.len() as u32).to_le_bytes());
    out.extend_from_slice(text.as_bytes());
    out.extend_from_slice(payload);
    out
}

fn packed(result: Result<Vec<u8>, String>) -> Vec<u8> {
    result.unwrap_or_else(|error| frame(&json!({"ok": false, "error": error}), &[]))
}

fn side(size: u32, fallback: u32) -> u32 {
    let size = if size == 0 { fallback } else { size };
    size.clamp(1, MAX_SIDE)
}

/// Save the active package as `.mcraft` (MaterialCraft's self-contained archive).
pub fn save(name: &str) -> Vec<u8> {
    packed(with_session(|s| {
        let name = if file_cmds::is_mcraft(name) { name.to_string() } else { format!("{name}.mcraft") };
        let bytes = file_cmds::save_files_at(s, &name).map_err(engine_err)?.zip().map_err(|e| e.to_string())?;
        let mut pack = Pack::new();
        pack.push(json!({"name": name, "kind": "mcraft"}), &bytes);
        Ok(pack.finish(json!({})))
    }))
}

/// Publish a graph (`None` = the open graph) as a portable `.mcmat` material (TextureCraft reads it).
pub fn material(graph: Option<usize>) -> Vec<u8> {
    packed(with_session(|s| {
        let params = match graph {
            Some(graph) => json!({"graph": graph}),
            None => Value::Null,
        };
        let index = material_cmds::publish_graph(s, &params).map_err(engine_err)?;
        let bytes = material_cmds::material_bytes(s, index).map_err(engine_err)?;
        let name = s.pkg.graphs.get(index).map_or_else(|| "material".to_string(), |g| g.name.clone());
        let mut pack = Pack::new();
        pack.push(json!({"name": format!("{name}.mcmat"), "kind": "mcmat", "graph": index}), &bytes);
        Ok(pack.finish(json!({})))
    }))
}

/// One node output as display RGBA8, resampled to `size` x `size` (0 = cooked size).
pub fn node_image(node: u64, port: u32, size: u32) -> Vec<u8> {
    packed(with_session(|s| {
        s.cook_if_dirty();
        let srgb = s.view2d.srgb;
        let image = s.cooked.image(NodeId(node), port as usize).ok_or_else(|| format!("node {node} port {port} has no cooked image"))?;
        let (w, h) = if size == 0 { (side(image.width(), 256), side(image.height(), 256)) } else { (side(size, 256), side(size, 256)) };
        let resized = if (w, h) == (image.width(), image.height()) { None } else { Some(image.resize(w, h, true)) };
        let rgba = graph_pixels::rgba8(resized.as_ref().unwrap_or(image), srgb);
        let mut pack = Pack::new();
        pack.push(json!({"node": node, "port": port, "width": w, "height": h, "format": "rgba8"}), &rgba);
        Ok(pack.finish(json!({})))
    }))
}

/// Every channel the material assigns (baseColor, normal, roughness, metallic, height,
/// ambientOcclusion, emissive, opacity, ...) as raw stored RGBA8, `size` x `size`.
pub fn material_maps(size: u32) -> Vec<u8> {
    packed(with_session(|s| {
        s.cook_if_dirty();
        let size = side(size, 512);
        let mut pack = Pack::new();
        let mut seen = std::collections::BTreeSet::new();
        let push = |pack: &mut Pack, channel: &str, source: &str, identifier: &str, image: &materialcraft_engine::image::Image| {
            let resized = image.resize(size, size, true);
            // `true`: hand out stored values unchanged (data maps must not be display-converted)
            let rgba = graph_pixels::rgba8(&resized, true);
            pack.push(json!({"channel": channel, "width": size, "height": size, "format": "rgba8", "source": source, "identifier": identifier}), &rgba);
        };
        // 1. The open graph's output nodes by usage: exactly what file.export / .mcmat publish
        //    (a graph needs no 3D-preview assignment for this; the sample graph has none).
        if let Some(graph) = s.pkg.graphs.get(s.graph) {
            for (_, usage, identifier, image) in materialcraft_engine::eval::outputs(graph, &s.cooked) {
                let Some(image) = image else { continue };
                let channel = if usage == "diffuse" { "baseColor" } else { usage };
                if seen.insert(channel.to_string()) {
                    push(&mut pack, channel, "output", &identifier, image);
                }
            }
        }
        // 2. 3D-preview channel assignments that no output covers (they may come from other graphs).
        for (channel, image) in s.material_maps() {
            if seen.insert(channel.to_string()) {
                push(&mut pack, channel, "preview", "", image);
            }
        }
        Ok(pack.finish(json!({})))
    }))
}

/// Encode the graph's outputs (MaterialCraft's own exporter: `format` png|jpg|tga|exr..., `size`,
/// `outputs`, `pattern`) in memory.
pub fn export(params_json: &str) -> Vec<u8> {
    packed((|| {
        let params: Value = if params_json.trim().is_empty() { json!({}) } else { serde_json::from_str(params_json).map_err(|e| format!("params are not JSON: {e}"))? };
        with_session(|s| {
            let (files, report) = material_bake::export(s, &params, no_file_access).map_err(engine_err)?;
            let mut pack = Pack::new();
            for file in &files {
                pack.push(json!({"name": file.file}), &file.bytes);
            }
            Ok(pack.finish(json!({"report": report})))
        })
    })())
}

// ---- wasm32: wasm-bindgen exports -----------------------------------------------------------

#[cfg(target_arch = "wasm32")]
mod web {
    use wasm_bindgen::prelude::*;

    #[wasm_bindgen]
    pub fn fmc_call(method: &str, params_json: &str) -> String {
        super::call(method, params_json)
    }

    #[wasm_bindgen]
    pub fn fmc_open(name: &str, bytes: &[u8]) -> String {
        super::open(name, bytes)
    }

    #[wasm_bindgen]
    pub fn fmc_save(name: &str) -> Vec<u8> {
        super::save(name)
    }

    /// `graph` < 0 = the open graph
    #[wasm_bindgen]
    pub fn fmc_material(graph: i32) -> Vec<u8> {
        super::material(usize::try_from(graph).ok())
    }

    #[wasm_bindgen]
    pub fn fmc_node_image(node: f64, port: u32, size: u32) -> Vec<u8> {
        super::node_image(node.max(0.0) as u64, port, size)
    }

    #[wasm_bindgen]
    pub fn fmc_material_maps(size: u32) -> Vec<u8> {
        super::material_maps(size)
    }

    #[wasm_bindgen]
    pub fn fmc_export(params_json: &str) -> Vec<u8> {
        super::export(params_json)
    }

    #[wasm_bindgen]
    pub fn fmc_abi() -> u32 {
        super::BRIDGE_ABI
    }
}

// ---- native: C ABI for the C++ engine (include/fm_materialcraft.h) -------------------------

#[cfg(not(target_arch = "wasm32"))]
mod native {
    use std::ffi::{c_char, CStr, CString};
    use std::ptr;

    /// Heap bytes owned by the bridge; release with `fm_materialcraft_buffer_free`.
    #[repr(C)]
    pub struct FmcBuffer {
        pub data: *mut u8,
        pub len: usize,
    }

    fn buffer(bytes: Vec<u8>) -> FmcBuffer {
        let boxed = bytes.into_boxed_slice();
        let len = boxed.len();
        FmcBuffer { data: Box::into_raw(boxed) as *mut u8, len }
    }

    fn string(text: String) -> *mut c_char {
        // JSON never contains NUL; replace defensively instead of failing
        CString::new(text.replace('\0', " ")).map_or(ptr::null_mut(), CString::into_raw)
    }

    /// # Safety
    /// `text` must be NULL or a valid NUL-terminated string.
    unsafe fn text<'a>(text: *const c_char) -> &'a str {
        if text.is_null() {
            ""
        } else {
            unsafe { CStr::from_ptr(text) }.to_str().unwrap_or("")
        }
    }

    #[unsafe(no_mangle)]
    pub extern "C" fn fm_materialcraft_abi() -> u32 {
        super::BRIDGE_ABI
    }

    /// # Safety
    /// `method` and `params_json` must be NULL or NUL-terminated UTF-8.
    #[unsafe(no_mangle)]
    pub unsafe extern "C" fn fm_materialcraft_call(method: *const c_char, params_json: *const c_char) -> *mut c_char {
        string(super::call(unsafe { text(method) }, unsafe { text(params_json) }))
    }

    /// # Safety
    /// `name` NUL-terminated; `bytes` valid for `len` bytes (or NULL when `len` is 0).
    #[unsafe(no_mangle)]
    pub unsafe extern "C" fn fm_materialcraft_open(name: *const c_char, bytes: *const u8, len: usize) -> *mut c_char {
        let data: &[u8] = if bytes.is_null() || len == 0 { &[] } else { unsafe { std::slice::from_raw_parts(bytes, len) } };
        string(super::open(unsafe { text(name) }, data))
    }

    /// # Safety
    /// `name` must be NULL or NUL-terminated UTF-8.
    #[unsafe(no_mangle)]
    pub unsafe extern "C" fn fm_materialcraft_save(name: *const c_char) -> FmcBuffer {
        buffer(super::save(unsafe { text(name) }))
    }

    #[unsafe(no_mangle)]
    pub extern "C" fn fm_materialcraft_material(graph: i32) -> FmcBuffer {
        buffer(super::material(usize::try_from(graph).ok()))
    }

    #[unsafe(no_mangle)]
    pub extern "C" fn fm_materialcraft_node_image(node: u64, port: u32, size: u32) -> FmcBuffer {
        buffer(super::node_image(node, port, size))
    }

    #[unsafe(no_mangle)]
    pub extern "C" fn fm_materialcraft_material_maps(size: u32) -> FmcBuffer {
        buffer(super::material_maps(size))
    }

    /// # Safety
    /// `params_json` must be NULL or NUL-terminated UTF-8.
    #[unsafe(no_mangle)]
    pub unsafe extern "C" fn fm_materialcraft_export(params_json: *const c_char) -> FmcBuffer {
        buffer(super::export(unsafe { text(params_json) }))
    }

    /// # Safety
    /// `text` must come from a `fm_materialcraft_*` function returning `char*` (or be NULL).
    #[unsafe(no_mangle)]
    pub unsafe extern "C" fn fm_materialcraft_string_free(text: *mut c_char) {
        if !text.is_null() {
            drop(unsafe { CString::from_raw(text) });
        }
    }

    /// # Safety
    /// `buffer` must come from a `fm_materialcraft_*` function returning `FmcBuffer`.
    #[unsafe(no_mangle)]
    pub unsafe extern "C" fn fm_materialcraft_buffer_free(buffer: FmcBuffer) {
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
    fn sample_session_cooks_and_exports() {
        let info = ok(&call("bridge.info", ""));
        assert_eq!(info["bridgeAbi"], json!(BRIDGE_ABI));

        let session = ok(&call("session.new", r#"{"sample":true}"#));
        let nodes = session["graph"]["nodes"].as_array().expect("nodes");
        assert!(!nodes.is_empty(), "sample graph has nodes");

        let library = ok(&call("library.list", "{}"));
        assert!(library.to_string().contains("uniform"), "library lists the uniform node");

        let first = nodes[0]["id"].as_u64().unwrap();
        let bytes1 = node_image(first, 0, 32);
        let (header, payload) = unpack(&bytes1);
        if header["ok"] == json!(true) {
            assert_eq!(payload.len(), 32 * 32 * 4);
        }

        // MaterialCraft's "Material outputs" template: maps come from the output nodes by usage.
        ok(&call("command.run", r#"{"id":"file.new","params":{"template":"pbr","size":256,"name":"FM_PBR"}}"#));
        let bytes2 = material_maps(64);
        let (header, payload) = unpack(&bytes2);
        assert_eq!(header["ok"], json!(true), "{header}");
        let channels: Vec<&str> = header["entries"].as_array().unwrap().iter().filter_map(|e| e["channel"].as_str()).collect();
        assert!(channels.contains(&"baseColor") && channels.contains(&"normal"), "pbr template maps: {channels:?}");
        for entry in header["entries"].as_array().unwrap() {
            assert_eq!(entry["length"], json!(64 * 64 * 4));
        }
        assert_eq!(payload.len(), header["entries"].as_array().unwrap().len() * 64 * 64 * 4);

        let bytes3 = save("bridge_test");
        let (header, payload) = unpack(&bytes3);
        assert_eq!(header["ok"], json!(true), "{header}");
        assert!(payload.starts_with(b"PK"), "mcraft is a zip");
        let reopened = open("bridge_test.mcraft", payload);
        ok(&reopened);

        let bad: Value = serde_json::from_str(&call("command.run", r#"{"id":"no.such.command"}"#)).unwrap();
        assert_eq!(bad["ok"], json!(false));
    }
}
