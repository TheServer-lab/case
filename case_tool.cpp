// case_tool.cpp — CLI for the .case archive format
//
// Usage:
//   case_tool pack   <source_dir> <output.case> [--no-compress]
//   case_tool unpack <input.case> <dest_dir>
//   case_tool list   <input.case>

#include "case_format.hpp"

#include <iostream>
#include <string>

static void printUsage() {
    std::cerr << "Usage:\n"
              << "  case_tool pack   <source_dir> <output.case>\n"
              << "  case_tool unpack <input.case> <dest_dir>\n"
              << "  case_tool list   <input.case>\n";
}

int main(int argc, char** argv) {
    if (argc < 2) {
        printUsage();
        return 1;
    }

    std::string cmd = argv[1];

    try {
        if (cmd == "pack") {
            if (argc < 4) { printUsage(); return 1; }
            caseformat::pack(argv[2], argv[3]);
            std::cout << "Packed " << argv[2] << " -> " << argv[3] << "\n";

        } else if (cmd == "unpack") {
            if (argc < 4) { printUsage(); return 1; }
            caseformat::unpack(argv[2], argv[3]);
            std::cout << "Unpacked " << argv[2] << " -> " << argv[3] << "\n";

        } else if (cmd == "list") {
            if (argc < 3) { printUsage(); return 1; }
            auto entries = caseformat::list(argv[2]);
            for (auto& e : entries) {
                std::cout << e.case_path
                          << "  size=" << e.size
                          << " crc32=" << e.crc32
                          << "\n";
            }
            std::cout << entries.size() << " entr" << (entries.size() == 1 ? "y" : "ies") << "\n";

        } else {
            printUsage();
            return 1;
        }
    } catch (const std::exception& ex) {
        std::cerr << "Error: " << ex.what() << "\n";
        return 1;
    }

    return 0;
}
