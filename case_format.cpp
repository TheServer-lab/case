#include "case_format.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <cstring>
#include <iostream>
#include <array>

namespace fs = std::filesystem;

namespace caseformat {

// ---------------- Path conversion ----------------

std::string caseToOsPath(const std::string& case_path) {
    std::string out = case_path;
    for (char& c : out) {
        if (c == ':') c = '/';
    }
    return out;
}

std::string osToCasePath(const std::string& os_relative_path) {
    std::string out = os_relative_path;
    for (char& c : out) {
        if (c == '\\') c = '/'; // normalize windows-style input too
    }
    for (char& c : out) {
        if (c == '/') c = ':';
    }
    return out;
}

void validateCasePath(const std::string& case_path) {
    if (case_path.empty()) {
        throw std::runtime_error("case path is empty");
    }
    if (case_path.front() == ':') {
        throw std::runtime_error("case path must not be absolute: " + case_path);
    }
    std::stringstream ss(case_path);
    std::string segment;
    while (std::getline(ss, segment, ':')) {
        if (segment.empty()) {
            throw std::runtime_error("case path has empty segment: " + case_path);
        }
        if (segment == "..") {
            throw std::runtime_error("case path attempts traversal: " + case_path);
        }
    }
}

// ---------------- CRC32 (standalone, no external dependency) ----------------
// Standard CRC-32 (IEEE 802.3), same polynomial zlib uses, computed here
// directly so the format has zero external library dependencies.

static const std::array<uint32_t, 256>& crc32Table() {
    static const std::array<uint32_t, 256> table = [] {
        std::array<uint32_t, 256> t{};
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) {
                c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            }
            t[i] = c;
        }
        return t;
    }();
    return table;
}

static uint32_t crc32Bytes(const std::vector<uint8_t>& data) {
    const auto& table = crc32Table();
    uint32_t crc = 0xFFFFFFFFu;
    for (uint8_t byte : data) {
        crc = table[(crc ^ byte) & 0xFF] ^ (crc >> 8);
    }
    return crc ^ 0xFFFFFFFFu;
}

// ---------------- Helpers ----------------

static std::vector<uint8_t> readFile(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    if (!f) throw std::runtime_error("cannot open file: " + p.string());
    f.seekg(0, std::ios::end);
    std::streamsize size = f.tellg();
    f.seekg(0, std::ios::beg);
    std::vector<uint8_t> buf(static_cast<size_t>(size));
    if (size > 0 && !f.read(reinterpret_cast<char*>(buf.data()), size)) {
        throw std::runtime_error("failed reading file: " + p.string());
    }
    return buf;
}

static void writeU32LE(std::ostream& os, uint32_t v) {
    uint8_t b[4] = {
        static_cast<uint8_t>(v & 0xFF),
        static_cast<uint8_t>((v >> 8) & 0xFF),
        static_cast<uint8_t>((v >> 16) & 0xFF),
        static_cast<uint8_t>((v >> 24) & 0xFF)
    };
    os.write(reinterpret_cast<char*>(b), 4);
}

static uint32_t readU32LE(std::istream& is) {
    uint8_t b[4];
    is.read(reinterpret_cast<char*>(b), 4);
    if (!is) throw std::runtime_error("truncated archive: could not read length field");
    return static_cast<uint32_t>(b[0]) |
           (static_cast<uint32_t>(b[1]) << 8) |
           (static_cast<uint32_t>(b[2]) << 16) |
           (static_cast<uint32_t>(b[3]) << 24);
}

// ---------------- pack() ----------------

void pack(const std::string& source_dir, const std::string& output_path) {
    fs::path root(source_dir);
    if (!fs::exists(root) || !fs::is_directory(root)) {
        throw std::runtime_error("source_dir does not exist or is not a directory: " + source_dir);
    }

    std::vector<fs::path> files;
    for (auto& entry : fs::recursive_directory_iterator(root)) {
        if (entry.is_regular_file()) {
            files.push_back(entry.path());
        }
    }
    std::sort(files.begin(), files.end());

    std::vector<Entry> entries;
    std::vector<std::vector<uint8_t>> payloads;
    uint64_t running_offset = 0;

    for (auto& fpath : files) {
        std::string rel = fs::relative(fpath, root).generic_string();
        std::string case_path = osToCasePath(rel);
        validateCasePath(case_path);

        std::vector<uint8_t> raw = readFile(fpath);

        Entry e;
        e.case_path = case_path;
        e.size = raw.size();
        e.crc32 = crc32Bytes(raw);
        e.method = Method::Stored;
        e.offset = running_offset;
        running_offset += e.size;

        entries.push_back(e);
        payloads.push_back(std::move(raw));
    }

    std::ostringstream header;
    header << "CASE\n";
    header << VERSION_STRING << "\n";
    header << entries.size() << "\n";
    for (auto& e : entries) {
        header << e.case_path << "|"
               << e.offset << "|"
               << e.size << "|"
               << e.crc32 << "|"
               << static_cast<int>(e.method) << "\n";
    }
    header << "END\n";

    std::string header_str = header.str();

    std::ofstream out(output_path, std::ios::binary | std::ios::trunc);
    if (!out) throw std::runtime_error("cannot open output for writing: " + output_path);

    out.write(MAGIC, 4);
    writeU32LE(out, static_cast<uint32_t>(header_str.size()));
    out.write(header_str.data(), static_cast<std::streamsize>(header_str.size()));

    for (auto& payload : payloads) {
        if (!payload.empty()) {
            out.write(reinterpret_cast<const char*>(payload.data()),
                       static_cast<std::streamsize>(payload.size()));
        }
    }

    if (!out) throw std::runtime_error("write failure while creating archive: " + output_path);
}

// ---------------- header parsing (shared by list()/unpack()) ----------------

struct ParsedHeader {
    std::string version;
    std::vector<Entry> entries;
    uint64_t data_section_start = 0;
};

static ParsedHeader parseHeader(std::istream& in) {
    char magic[4];
    in.read(magic, 4);
    if (!in || std::memcmp(magic, MAGIC, 4) != 0) {
        throw std::runtime_error("not a .case file (bad magic)");
    }

    uint32_t header_len = readU32LE(in);
    std::string header_str(header_len, '\0');
    in.read(header_str.data(), header_len);
    if (!in) throw std::runtime_error("truncated archive: header shorter than declared");

    ParsedHeader result;
    result.data_section_start = 4 + 4 + header_len;

    std::istringstream hs(header_str);
    std::string line;

    if (!std::getline(hs, line) || line != "CASE") {
        throw std::runtime_error("malformed header: missing CASE marker");
    }
    if (!std::getline(hs, line)) {
        throw std::runtime_error("malformed header: missing version");
    }
    result.version = line;

    if (!std::getline(hs, line)) {
        throw std::runtime_error("malformed header: missing entry count");
    }
    size_t count = 0;
    try {
        count = static_cast<size_t>(std::stoull(line));
    } catch (...) {
        throw std::runtime_error("malformed header: bad entry count");
    }

    for (size_t i = 0; i < count; ++i) {
        if (!std::getline(hs, line)) {
            throw std::runtime_error("malformed header: fewer entry lines than declared");
        }
        std::vector<std::string> fields;
        std::stringstream fs_(line);
        std::string field;
        while (std::getline(fs_, field, '|')) fields.push_back(field);
        if (fields.size() != 5) {
            throw std::runtime_error("malformed header: bad entry line: " + line);
        }

        Entry e;
        e.case_path = fields[0];
        e.offset = std::stoull(fields[1]);
        e.size = std::stoull(fields[2]);
        e.crc32 = static_cast<uint32_t>(std::stoull(fields[3]));
        e.method = static_cast<Method>(std::stoi(fields[4]));

        validateCasePath(e.case_path);
        result.entries.push_back(e);
    }

    if (!std::getline(hs, line) || line != "END") {
        throw std::runtime_error("malformed header: missing END marker");
    }

    return result;
}

std::vector<Entry> list(const std::string& input_path) {
    std::ifstream in(input_path, std::ios::binary);
    if (!in) throw std::runtime_error("cannot open archive: " + input_path);
    return parseHeader(in).entries;
}

// ---------------- unpack() ----------------

void unpack(const std::string& input_path, const std::string& dest_dir) {
    std::ifstream in(input_path, std::ios::binary);
    if (!in) throw std::runtime_error("cannot open archive: " + input_path);

    ParsedHeader parsed = parseHeader(in);

    fs::path dest_root(dest_dir);
    fs::create_directories(dest_root);
    fs::path canonical_root = fs::weakly_canonical(dest_root);

    for (auto& e : parsed.entries) {
        validateCasePath(e.case_path);
        std::string os_rel = caseToOsPath(e.case_path);
        fs::path out_path = dest_root / os_rel;
        fs::path canonical_out = fs::weakly_canonical(out_path.parent_path());

        auto rel_check = fs::relative(canonical_out, canonical_root);
        if (rel_check.generic_string().rfind("..", 0) == 0) {
            throw std::runtime_error("refusing to extract outside destination: " + e.case_path);
        }

        fs::create_directories(out_path.parent_path());

        std::vector<uint8_t> raw(e.size);
        if (e.size > 0) {
            in.seekg(static_cast<std::streamoff>(parsed.data_section_start + e.offset));
            in.read(reinterpret_cast<char*>(raw.data()),
                     static_cast<std::streamsize>(e.size));
            if (!in) throw std::runtime_error("truncated archive: entry data missing for " + e.case_path);
        }

        if (crc32Bytes(raw) != e.crc32) {
            throw std::runtime_error("CRC mismatch (corrupt archive?): " + e.case_path);
        }

        std::ofstream out(out_path, std::ios::binary | std::ios::trunc);
        if (!out) throw std::runtime_error("cannot write file: " + out_path.string());
        if (!raw.empty()) {
            out.write(reinterpret_cast<const char*>(raw.data()),
                      static_cast<std::streamsize>(raw.size()));
        }
    }
}

} // namespace caseformat
