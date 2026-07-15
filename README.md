# .case archive format v0.1

A minimal custom archive format: bundles files together with a plain-text
manifest. No compression by design — the goal is simplicity, not size.
Zero external dependencies (standard library only).

## Build

Requires g++ (C++17). No external libraries.

```
g++ -std=c++17 -O2 -o case_tool case_format.cpp case_tool.cpp
```

## Usage

```
./case_tool pack   <source_dir> <output.case>
./case_tool unpack <input.case> <dest_dir>
./case_tool list   <input.case>
```

## Format

```
[4 bytes]  magic "CASE"
[4 bytes]  header length (uint32 little-endian)
[N bytes]  header text
[rest]     entry data, back to back, uncompressed
```

Header text (plain lines):
```
CASE
0.1
<entry_count>
<path>|<offset>|<size>|<crc32>|<method>
...
END
```

- Paths use `folder:file` notation instead of slashes (e.g. `docs:sub:readme.txt`),
  converted to/from real OS paths automatically.
- `method` is reserved (always 0 = stored in v0.1) so compression could be added
  per-entry later without changing the container shape.
- Per-entry CRC32 (standalone implementation, no zlib) checked on unpack;
  mismatches abort with an error instead of silently writing corrupt data.
- Path traversal (`..`, absolute paths, empty segments) is rejected both when
  reading the header and again when resolving the extraction path.

## Known limitations (things to harden before relying on this)

- No streaming: `pack`/`unpack` load whole files into memory. Fine for small/medium
  files, will be a problem for huge ones — would need chunked read/write.
- No recovery from partial/interrupted writes: if `pack` is killed mid-write, the
  resulting `.case` file is just corrupt, no recovery record like RAR has.
- No symlink handling — only regular files are packed.
- No permissions/ownership metadata preserved.
- No archive-level integrity check (only per-entry CRC) — a corrupted header
  itself isn't checksummed.
- Single-threaded.

Tested: correct round-trip on a nested directory tree (including empty files
and binary data), corruption detection, truncation handling, and path-traversal
rejection — all verified passing.
