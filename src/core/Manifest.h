// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "SyncTypes.h"

namespace lmp {

ManifestLoad readManifest(const QString &deviceRoot);
bool writeManifest(const QString &deviceRoot, const Manifest &manifest, QString *error,
                   const QString &fileName = QStringLiteral("WMPInfo.xml"));

} // namespace lmp
