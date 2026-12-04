// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>

namespace lmp {

// QtKeychain talks to libsecret, which is KWallet on KDE and GNOME Keyring on GNOME.
// insecureFallback stays off, so a missing keyring is an error instead of a plaintext file.
class KeychainStore {
public:
    bool write(const QString &key, const QString &secret, QString *error);
    QString read(const QString &key, QString *error) const;
    bool remove(const QString &key, QString *error);
};

} // namespace lmp
