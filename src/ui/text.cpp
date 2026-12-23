#include "ui/text.h"

#include "core/vault_session.h"
#include "core/vault_stats.h"

QString timeAgo(std::int64_t then, std::int64_t now) {
    using Unit = vault::core::TimeAgo::Unit;
    const vault::core::TimeAgo ago = vault::core::time_ago_parts(then, now);
    const int n = static_cast<int>(ago.count);
    switch (ago.unit) {
        case Unit::JustNow: return Text::tr("just now");
        case Unit::Minutes: return Text::tr("%n min ago", nullptr, n);
        case Unit::Hours: return Text::tr("%n h ago", nullptr, n);
        case Unit::Yesterday: return Text::tr("yesterday");
        case Unit::Days: return Text::tr("%n day(s) ago", nullptr, n);
        case Unit::Months: return Text::tr("%n month(s) ago", nullptr, n);
        case Unit::Years: return Text::tr("%n year(s) ago", nullptr, n);
    }
    return {};
}

QString errorText(const vault::core::session::Status& status) {
    using Code = vault::core::session::ErrorCode;
    // The core's own message is for developers (and in English): people see these.
    switch (status.code()) {
        case Code::None: return {};
        case Code::FileMissing: return Text::tr("the vault file wasn't found");
        case Code::AlreadyExists: return Text::tr("a file with that name is already there");
        case Code::WrongPasswordOrDamaged: return Text::tr("wrong password, or the file is damaged");
        case Code::Damaged: return Text::tr("the file is damaged or isn't a VAULT file");
        case Code::NewerVersion: return Text::tr("the file was made by a newer version of VAULT");
        case Code::InUse: return Text::tr("the vault file is in use by another program");
        case Code::NotUnlocked: return Text::tr("the vault is locked");
        case Code::AlreadyUnlocked: return Text::tr("a vault is already open");
        case Code::NotFound: return Text::tr("it no longer exists");
        case Code::NoPassword: return Text::tr("there is no password saved");
        case Code::NoRecoveryKey: return Text::tr("this vault has no recovery key");
        case Code::Invalid: return Text::tr("a value is empty, too long or not allowed");
        case Code::OutOfMemory: return Text::tr("not enough memory");
        case Code::StorageFailed: return Text::tr("the disk couldn't be read or written (is it full, or read-only?)");
        case Code::Failed: return Text::tr("something went wrong inside VAULT");
    }
    return Text::tr("something went wrong inside VAULT");
}
