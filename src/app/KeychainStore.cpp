// SPDX-License-Identifier: GPL-3.0-or-later

#include "KeychainStore.h"

#include <qt6keychain/keychain.h>

#include <QEventLoop>

namespace lmp {
namespace {

constexpr auto kService = "lmp";

template <typename Job>
bool waitFor(Job *job, QString *error)
{
    job->setAutoDelete(false);
    job->setInsecureFallback(false);
    job->setKey(job->key());
    QEventLoop loop;
    QObject::connect(job, &QKeychain::Job::finished, &loop, &QEventLoop::quit);
    job->start();
    loop.exec();
    const bool ok = job->error() == QKeychain::NoError || job->error() == QKeychain::EntryNotFound;
    if (!ok && error) {
        *error = job->error() == QKeychain::NoBackendAvailable
            ? QStringLiteral("No keyring is available. Unlock KWallet or GNOME Keyring and try again.")
            : job->errorString();
    }
    return ok;
}

} // namespace

bool KeychainStore::write(const QString &key, const QString &secret, QString *error)
{
    QKeychain::WritePasswordJob job{QLatin1String(kService)};
    job.setKey(key);
    job.setTextData(secret);
    const bool ok = waitFor(&job, error);
    return ok && job.error() == QKeychain::NoError;
}

QString KeychainStore::read(const QString &key, QString *error) const
{
    QKeychain::ReadPasswordJob job{QLatin1String(kService)};
    job.setKey(key);
    if (!waitFor(&job, error) || job.error() == QKeychain::EntryNotFound) {
        return {};
    }
    return job.textData();
}

bool KeychainStore::remove(const QString &key, QString *error)
{
    QKeychain::DeletePasswordJob job{QLatin1String(kService)};
    job.setKey(key);
    return waitFor(&job, error);
}

} // namespace lmp
