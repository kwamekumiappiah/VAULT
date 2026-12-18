#include "core/secret_bytes.h"

#include <sodium.h>

#include <utility>

namespace vault::core {

void wipe_bytes(std::vector<unsigned char>& bytes) {
    // Wipe the whole capacity, not just size(): bytes past the end may still hold an old secret
    // (for example after a resize() that made the vector shorter).
    if (bytes.capacity() > 0) {
        bytes.resize(bytes.capacity());  // never reallocates: the new size equals the capacity
        sodium_memzero(bytes.data(), bytes.size());
    }
    bytes.clear();
    bytes.shrink_to_fit();  // give the (now zeroed) memory back
}

SecretBytes::~SecretBytes() { wipe_bytes(bytes_); }

SecretBytes::SecretBytes(SecretBytes&& other) noexcept : bytes_(std::move(other.bytes_)) {
    // A moved-from vector is "valid but unspecified"; make it plainly empty.
    other.bytes_.clear();
}

SecretBytes& SecretBytes::operator=(SecretBytes&& other) noexcept {
    if (this != &other) {
        wipe_bytes(bytes_);  // our old secret goes away wiped, not just freed
        bytes_ = std::move(other.bytes_);
        other.bytes_.clear();
    }
    return *this;
}

void SecretBytes::clear() { wipe_bytes(bytes_); }

}  // namespace vault::core
