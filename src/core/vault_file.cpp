#include "core/vault_file.h"

#include <algorithm>
#include <optional>
#include <type_traits>
#include <utility>

#include "core/record_format.h"

namespace vault::core::vault_file {

using crypto::ErrorCode;
using crypto::Status;

// The pieces fit together: crypto's sizes and storage's caps agree.
static_assert(std::is_same_v<crypto::RecordId, storage::RecordId>);
static_assert(crypto::kMaxPlaintextSize >= record::kMaxBodySize);
static_assert(crypto::kMaxBlobSize <= storage::kMaxBlobSize);
static_assert(crypto::kWrappedKeySize <= storage::kMaxHeaderBlobSize);
static_assert(crypto::kSaltSize <= storage::kMaxHeaderBlobSize);

namespace {

// A storage failure as a crypto::Status: same (data-free) message, the storage code kept.
Status from_storage(const storage::Status& status) {
    return Status(ErrorCode::Storage, status.message(), static_cast<int>(status.code()));
}

Status missing_keys() {
    return Status(ErrorCode::BadParameters, "The vault file's key settings are missing or damaged");
}

}  // namespace

Status read_key_header(storage::Database& db, crypto::KdfParams& params, crypto::Bytes& wrapped) {
    storage::Header header;
    if (storage::Status status = db.read_header(header); !status.ok()) {
        return from_storage(status);
    }
    if (!header.kdf_algorithm || !header.kdf_ops_limit || !header.kdf_mem_limit || !header.kdf_salt ||
        !header.wrapped_key || header.kdf_salt->size() != crypto::kSaltSize) {
        return missing_keys();
    }
    crypto::KdfParams read;
    read.algorithm = *header.kdf_algorithm;
    read.ops_limit = *header.kdf_ops_limit;
    read.mem_limit = *header.kdf_mem_limit;
    std::copy(header.kdf_salt->begin(), header.kdf_salt->end(), read.salt.begin());
    if (Status status = crypto::validate_kdf_params(read); !status.ok()) {
        return status;
    }
    // The wrapped key's size and contents are checked by unwrapping, which reports every problem
    // as WrongPasswordOrDamaged.
    params = read;
    wrapped = std::move(*header.wrapped_key);
    return Status();
}

Status write_key_header(storage::Database& db, const crypto::KdfParams& params, const crypto::Bytes& wrapped) {
    if (Status status = crypto::validate_kdf_params(params); !status.ok()) {
        return status;
    }
    if (wrapped.size() != crypto::kWrappedKeySize) {
        return Status(ErrorCode::Invalid, "A wrapped key has the wrong size");
    }
    storage::Header header;
    if (storage::Status status = db.read_header(header); !status.ok()) {
        return from_storage(status);
    }
    header.kdf_algorithm = params.algorithm;
    header.kdf_ops_limit = params.ops_limit;
    header.kdf_mem_limit = params.mem_limit;
    header.kdf_salt = storage::Bytes(params.salt.begin(), params.salt.end());
    header.wrapped_key = wrapped;
    if (storage::Status status = db.write_header(header); !status.ok()) {
        return from_storage(status);
    }
    return Status();
}

Status read_recovery(storage::Database& db, bool& present, crypto::KdfParams& params, crypto::Bytes& wrapped) {
    present = false;
    std::optional<storage::RecoveryWrap> row;
    if (storage::Status status = db.read_recovery(row); !status.ok()) {
        return from_storage(status);
    }
    if (!row) {
        return Status();
    }
    if (row->kdf_salt.size() != crypto::kSaltSize) {
        return missing_keys();
    }
    crypto::KdfParams read;
    read.algorithm = row->kdf_algorithm;
    read.ops_limit = row->kdf_ops_limit;
    read.mem_limit = row->kdf_mem_limit;
    std::copy(row->kdf_salt.begin(), row->kdf_salt.end(), read.salt.begin());
    if (Status status = crypto::validate_kdf_params(read); !status.ok()) {
        return status;
    }
    present = true;
    params = read;
    wrapped = std::move(row->wrapped_key);
    return Status();
}

Status write_recovery(storage::Database& db, const crypto::KdfParams& params, const crypto::Bytes& wrapped) {
    if (Status status = crypto::validate_kdf_params(params); !status.ok()) {
        return status;
    }
    if (wrapped.size() != crypto::kWrappedKeySize) {
        return Status(ErrorCode::Invalid, "A wrapped key has the wrong size");
    }
    storage::RecoveryWrap row;
    row.kdf_algorithm = params.algorithm;
    row.kdf_ops_limit = params.ops_limit;
    row.kdf_mem_limit = params.mem_limit;
    row.kdf_salt = storage::Bytes(params.salt.begin(), params.salt.end());
    row.wrapped_key = wrapped;
    if (storage::Status status = db.write_recovery(row); !status.ok()) {
        return from_storage(status);
    }
    return Status();
}

Status put_record(storage::Database& db, const crypto::SecureKey& vault_key, const storage::RecordId& id,
                  const storage::Bytes& padded_body) {
    crypto::Bytes blob;
    if (Status status =
            crypto::encrypt_blob(vault_key, crypto::Slot::Record, id, padded_body.data(), padded_body.size(), blob);
        !status.ok()) {
        return status;
    }
    if (storage::Status status = db.put_record(id, blob); !status.ok()) {
        return from_storage(status);
    }
    return Status();
}

Status load_records(storage::Database& db, const crypto::SecureKey& vault_key,
                    std::vector<storage::StoredRecord>& out) {
    out.clear();
    std::vector<storage::StoredRecord> stored;
    if (storage::Status status = db.load_records(stored); !status.ok()) {
        return from_storage(status);
    }
    std::vector<storage::StoredRecord> decrypted;
    decrypted.reserve(stored.size());
    for (const storage::StoredRecord& record : stored) {
        storage::StoredRecord plain;
        plain.id = record.id;
        if (Status status = crypto::decrypt_blob(vault_key, crypto::Slot::Record, record.id, record.body, plain.body);
            !status.ok()) {
            for (storage::StoredRecord& done : decrypted) {
                wipe_bytes(done.body);
            }
            return status;
        }
        decrypted.push_back(std::move(plain));
    }
    out = std::move(decrypted);
    return Status();
}

Status put_secret(storage::Database& db, const crypto::SecureKey& vault_key, const storage::RecordId& id,
                  const SecretBytes& padded_body) {
    // storage::put_secret takes a SecretBytes; the blob is ciphertext, but keeping one type for
    // the secrets table is simpler than a second overload.
    SecretBytes blob;
    if (Status status = crypto::encrypt_blob(vault_key, crypto::Slot::Secret, id, padded_body.data(),
                                             padded_body.size(), blob.buffer());
        !status.ok()) {
        return status;
    }
    if (storage::Status status = db.put_secret(id, blob); !status.ok()) {
        return from_storage(status);
    }
    return Status();
}

Status get_secret(storage::Database& db, const crypto::SecureKey& vault_key, const storage::RecordId& id,
                  SecretBytes& out) {
    out.clear();
    SecretBytes blob;
    if (storage::Status status = db.get_secret(id, blob); !status.ok()) {
        return from_storage(status);
    }
    return crypto::decrypt_secret(vault_key, crypto::Slot::Secret, id, blob.data(), blob.size(), out);
}

}  // namespace vault::core::vault_file
