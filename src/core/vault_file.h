#pragma once

#include <vector>

#include "core/crypto.h"
#include "core/secret_bytes.h"
#include "core/storage.h"

// The encrypted vault file (M15): crypto.h on top of storage.h. The crypto module itself knows
// nothing about the database; these few functions move its results in and out of the tables.
//
// Every body is encrypted on its own (crypto::encrypt_blob) with the vault key, bound to its
// record id and to its table (Slot::Record for records.body, Slot::Secret for secrets.body).
// Bodies passed in are already padded (record_format.h); bodies passed out are the padded
// plaintext, ready for record::decode_*.
//
// Errors: crypto::Status. A database failure is ErrorCode::Storage, with the storage::ErrorCode
// in storage_code(); nothing here ever puts data into a message.
//
// Nothing is wired into the app yet: M16 builds setup and unlock on these.
namespace vault::core::vault_file {

// Reads the KDF settings and the wrapped vault key from the header. BadParameters if they are
// missing (a vault without keys) or out of bounds (crypto::validate_kdf_params), so a hostile
// file is refused before Argon2id runs.
[[nodiscard]] crypto::Status read_key_header(storage::Database& db, crypto::KdfParams& params,
                                             crypto::Bytes& wrapped);
// Writes them (the format version already there is kept). Used when creating a vault and when
// changing the master password.
[[nodiscard]] crypto::Status write_key_header(storage::Database& db, const crypto::KdfParams& params,
                                              const crypto::Bytes& wrapped);

// The recovery key's settings and wrapped vault key (R6). `present` is false (and Ok) if the vault
// has no recovery key. BadParameters if the row is there but out of bounds.
[[nodiscard]] crypto::Status read_recovery(storage::Database& db, bool& present, crypto::KdfParams& params,
                                           crypto::Bytes& wrapped);
// Adds or replaces it. (Removing it is storage::Database::delete_recovery.)
[[nodiscard]] crypto::Status write_recovery(storage::Database& db, const crypto::KdfParams& params,
                                            const crypto::Bytes& wrapped);

// Encrypts a padded body and stores it as record `id` (added or replaced).
[[nodiscard]] crypto::Status put_record(storage::Database& db, const crypto::SecureKey& vault_key,
                                        const storage::RecordId& id, const storage::Bytes& padded_body);
// Every record, decrypted (each body is the padded plaintext). If any record fails to decrypt,
// the whole load fails (Damaged) and `out` is left empty, with every body decrypted so far wiped.
[[nodiscard]] crypto::Status load_records(storage::Database& db, const crypto::SecureKey& vault_key,
                                          std::vector<storage::StoredRecord>& out);

// Encrypts a padded password body (record::encode_password) and stores it as the secret of `id`.
[[nodiscard]] crypto::Status put_secret(storage::Database& db, const crypto::SecureKey& vault_key,
                                        const storage::RecordId& id, const SecretBytes& padded_body);
// Reads and decrypts the secret of `id` into `out` (wiped first; empty on failure).
[[nodiscard]] crypto::Status get_secret(storage::Database& db, const crypto::SecureKey& vault_key,
                                        const storage::RecordId& id, SecretBytes& out);

}  // namespace vault::core::vault_file
