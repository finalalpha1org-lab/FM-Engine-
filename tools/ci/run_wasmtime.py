#!/usr/bin/env python3
"""Run a wasm32-wasi command module under wasmtime (pip install wasmtime) and exit with its status.

    python3 tools/ci/run_wasmtime.py <module.wasm> [args...]

This is a second, independent WebAssembly engine next to Node/V8 (tools/ci/run_wasi.mjs).
Any out-of-bounds memory access traps. Environment variables starting with FM_ are passed
through. No filesystem is exposed.
"""
import os
import sys

from wasmtime import Engine, ExitTrap, Linker, Module, Store, Trap, WasiConfig


def main() -> int:
    if len(sys.argv) < 2:
        print(__doc__, file=sys.stderr)
        return 2
    engine = Engine()
    store = Store(engine)
    cfg = WasiConfig()
    cfg.argv = sys.argv[1:]
    cfg.env = [(k, v) for k, v in os.environ.items() if k.startswith("FM_")]
    cfg.inherit_stdout()
    cfg.inherit_stderr()
    store.set_wasi(cfg)
    linker = Linker(engine)
    linker.define_wasi()
    instance = linker.instantiate(store, Module.from_file(engine, sys.argv[1]))
    try:
        instance.exports(store)["_start"](store)
        return 0
    except ExitTrap as e:
        return e.code
    except Trap as e:
        print(f"[run_wasmtime] wasm trap: {e}", file=sys.stderr)
        return 134


if __name__ == "__main__":
    sys.exit(main())
