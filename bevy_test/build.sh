#!/bin/bash
# Compile src/*.rs + Bevy to wasm32, generate no-modules JS glue with wasm-bindgen,
# shrink with wasm-opt, then pack with histos (brotli + base64 WASM in one HTML file).
set -e
cd "$(dirname "$0")"
cargo build --release --locked --target wasm32-unknown-unknown
wasm-bindgen --target no-modules --no-typescript --out-dir . --out-name bevy_test \
  target/wasm32-unknown-unknown/release/bevy_test.wasm
# wasm-opt features must cover what rustc emits for wasm32 (bulk memory, sign-ext, etc.).
wasm-opt -Oz --strip-debug --strip-producers --enable-bulk-memory --enable-nontrapping-float-to-int --enable-sign-ext \
  --enable-mutable-globals --enable-reference-types --enable-multivalue \
  bevy_test_bg.wasm -o bevy_test_bg.wasm
ls -l bevy_test_bg.wasm bevy_test.js
histos histos.yaml -o bevy_test.html
ls -l bevy_test.html
