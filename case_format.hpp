// case_format.hpp
// .case archive format v0.1
//
// No compression by design: this format just bundles files together with a
// plain-text manifest. Simpler code, no external dependencies, easy to reason
// about. If per-entry compression is ever wanted later, the "method" field
// below is already reserved for it.
//
// Container layout:
//   [4 bytes]  magic          "CASE"
//   [4 bytes]  header length  (uint32, little-endian, byte count of header text)
//   [N bytes]  header text    (plain text, see below)
//   [rest]     entry data     (concatenated, back to back, per header offsets)
//
// Header text format (plain lines, '\n' separated):
//   CASE
//   0.1
//   <entry_count>
//   <path>|<offset>|<size>|<crc32>|<method>
//   ... (one line per entry)
//   END
//
// Path notation: "folder:sub:file.txt" instead of "folder/sub/file.txt".
// Converts cleanly to/from a real OS relative path.
//
// method: 0 = stored (only mode in v0.1; field reserved for future use)

#pragma once

#include <cstdint>
#include <string>
#include <vector>
#include <stdexcept>

namespace caseformat {

constexpr char MAGIC[4] = {'C', 'A', 'S', 'E'};
constexpr const char* VERSION_STRING = "0.1";

enum class Method : uint8_t {
    Stored = 0   // only mode in v0.1; reserved for future compression support
};

struct Entry {
    std::string case_path;      // e.g. "docs:sub:readme.txt"
    uint64_t offset = 0;        // byte offset of data, relative to start of data section
    uint64_t size = 0;          // byte size of the file
    uint32_t crc32 = 0;
    Method method = Method::Stored;
};

// ---- Path conversion ----

// "docs:sub:file.txt" -> "docs/sub/file.txt"
std::string caseToOsPath(const std::string& case_path);

// "docs/sub/file.txt" -> "docs:sub:file.txt"
std::string osToCasePath(const std::string& os_relative_path);

// Rejects paths that could escape the extraction root (e.g. ".." segments,
// absolute paths, empty segments). Throws std::runtime_error if unsafe.
void validateCasePath(const std::string& case_path);

// ---- Archive operations ----

// Packs everything under source_dir into a .case file at output_path.
void pack(const std::string& source_dir,
          const std::string& output_path);

// Unpacks a .case file into dest_dir (created if missing).
void unpack(const std::string& input_path,
            const std::string& dest_dir);

// Lists entries in a .case file without extracting, for inspection.
std::vector<Entry> list(const std::string& input_path);

} // namespace caseformat
