#!/bin/bash
# Bundle + minify src/main.js and three.js (npm, locked) into one JS file with bun, then pack with histos.
set -e
cd "$(dirname "$0")"
bun install --frozen-lockfile
bun build src/main.js --minify --format=iife --target=browser --outfile=three_test.bundle.js
ls -l three_test.bundle.js
histos histos.yaml -o three_test.html
ls -l three_test.html
