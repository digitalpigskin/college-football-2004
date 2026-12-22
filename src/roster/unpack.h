#pragma once
// The files console saves come in, opened to the bytes of the saves inside them (docs/roster-format.md, "Console
// saves"). Every size and offset read from a file is checked: these files come from anywhere.
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace roster {

struct SaveBlob {
    std::string name;  // the save's or file's name in the container, "" for a file that is not one
    std::vector<uint8_t> bytes;
};

// The files inside `file`: a .zip's entries (and saves packed inside those), a .max's files, the files on a whole PS2
// or GameCube memory card. Any other file is returned as it is: .psv, .psu, .gci and the like hold a save's bytes in
// one piece, so its database is found by looking for it. False only for a container that is damaged or not readable.
bool Unpack(const std::vector<uint8_t>& file, std::vector<SaveBlob>& out, std::string& error);

// raw DEFLATE (RFC 1951), and the LZARI coding of .max files; false when the data does not give `size` bytes
bool Inflate(const uint8_t* data, size_t n, size_t size, std::vector<uint8_t>& out);
bool Lzari(const uint8_t* data, size_t n, size_t size, std::vector<uint8_t>& out);

}  // namespace roster
