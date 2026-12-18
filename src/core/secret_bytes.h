#pragma once

#include <cstddef>
#include <vector>

namespace vault::core {

// A byte buffer that holds a secret (M14: a credential's password body) and wipes it.
//
// Why a class: a plain std::vector frees its memory without clearing it, so the secret stays in
// RAM until something else happens to overwrite it. SecretBytes overwrites its bytes with zeros
// (sodium_memzero, which the compiler can't optimise away) whenever they are thrown away: in the
// destructor, in clear(), and before a move-assignment replaces them.
//
// It can be moved (the bytes change owner, nothing is copied) but not copied: every copy of a
// secret would be one more place to wipe.
//
// Growing a vector can move its bytes to a bigger block and free the old one *unwiped*, so
// SecretBytes never grows on its own: reserve() the full size first, then only fill it.
class SecretBytes {
public:
    SecretBytes() = default;
    explicit SecretBytes(std::size_t size) : bytes_(size) {}
    ~SecretBytes();

    SecretBytes(const SecretBytes&) = delete;
    SecretBytes& operator=(const SecretBytes&) = delete;
    SecretBytes(SecretBytes&& other) noexcept;
    SecretBytes& operator=(SecretBytes&& other) noexcept;

    // Wipes the bytes, then empties the buffer (the memory is released).
    void clear();

    [[nodiscard]] unsigned char* data() { return bytes_.data(); }
    [[nodiscard]] const unsigned char* data() const { return bytes_.data(); }
    [[nodiscard]] std::size_t size() const { return bytes_.size(); }
    [[nodiscard]] bool empty() const { return bytes_.empty(); }

    // The underlying vector, for code that builds a body in place (record_format.cpp). Callers
    // must reserve() enough first so that it never reallocates; see the class comment.
    [[nodiscard]] std::vector<unsigned char>& buffer() { return bytes_; }
    [[nodiscard]] const std::vector<unsigned char>& buffer() const { return bytes_; }

private:
    std::vector<unsigned char> bytes_;
};

// Wipes every byte of `bytes` (sodium_memzero), then empties it. For plain vectors that briefly
// held secret bytes.
void wipe_bytes(std::vector<unsigned char>& bytes);

}  // namespace vault::core
