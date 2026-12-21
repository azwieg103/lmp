#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
WORK="$ROOT/work"
RPMBUILD="$ROOT/rpmbuild"
DIST="$ROOT/dist"

for cmd in g++ make cmake pkg-config rpmbuild tar; do
  command -v "$cmd" >/dev/null 2>&1 || {
    echo "ERROR: required build command not found: $cmd" >&2
    exit 1
  }
done

VERSION="$(tr -d '[:space:]' < "$ROOT/VERSION")"
if [[ ! "$VERSION" =~ ^[0-9]+(\.[0-9]+)*$ ]]; then
  echo "ERROR: VERSION must be a dotted numeric version, got '$VERSION'." >&2
  exit 1
fi

RPM_RELEASE="${RPM_RELEASE:-ZWIEGNET.1.el10}"
if [[ ! "$RPM_RELEASE" =~ ^ZWIEGNET\.[1-9][0-9]*\.el10$ ]]; then
  echo "ERROR: invalid RPM_RELEASE '$RPM_RELEASE' (expected ZWIEGNET.N.el10)." >&2
  exit 1
fi

rm -rf "$WORK" "$RPMBUILD" "$DIST"
mkdir -p "$WORK" "$RPMBUILD/BUILD" "$RPMBUILD/BUILDROOT" \
  "$RPMBUILD/RPMS" "$RPMBUILD/SOURCES" "$RPMBUILD/SPECS" \
  "$RPMBUILD/SRPMS" "$DIST"

echo "Upstream version: $VERSION"
echo "RPM version-release: $VERSION-$RPM_RELEASE"

# The repository is the source. Pack it as lmp-<version>.tar.gz with a single
# top-level lmp/ directory, excluding build trees and version control.
tar -C "$ROOT" -czf "$RPMBUILD/SOURCES/lmp-$VERSION.tar.gz" \
  --exclude-vcs \
  --exclude dist \
  --exclude rpmbuild \
  --exclude work \
  --exclude build \
  --transform 's,^\./,lmp/,' \
  .

rpmbuild -ba "$ROOT/packaging/lmp.spec" \
  --define "_topdir $RPMBUILD" \
  --define "lmp_version $VERSION" \
  --define "lmp_release $RPM_RELEASE"

find "$RPMBUILD/RPMS" -type f -name '*.rpm' -exec cp -v {} "$DIST/" \;
find "$RPMBUILD/SRPMS" -type f -name '*.src.rpm' -exec cp -v {} "$DIST/" \;

echo
echo "RPM build complete:"
find "$DIST" -maxdepth 1 -type f -printf '%f\n' | sort

# Integration checks are confined to the disposable Actions container.
if [[ "${GITHUB_ACTIONS:-}" == true && $EUID == 0 && -f /.dockerenv ]]; then
  binary=$(find "$DIST" -name 'lmp-[0-9]*.el10.x86_64.rpm' -print -quit)
  previous=lmp-1.2.33-ZWIEGNET.20.el10
  legacy="$WORK/$previous.x86_64.rpm"
  curl -fsSL --retry 3 "https://github.com/azwieg103/lmp/releases/download/$previous/$previous.x86_64.rpm" -o "$legacy"
  echo "2ee9e9460f7e79ac5c3aedd5396e9bc5c387aa3b08b8ab290ef36a3bf68bb3d8  $legacy" | sha256sum -c -
  dnf -y --setopt=install_weak_deps=False install "$legacy"
  printf 'legacy\n' >/var/log/lmp/lmp-123.log
  dnf -y --setopt=install_weak_deps=False install "$binary"
  test "$(rpm -q --qf '%{VERSION}-%{RELEASE}' lmp)" = "$VERSION-$RPM_RELEASE"
  test "$(stat -c '%a:%U' /var/log/lmp/users)" = 700:root
  test "$(stat -c '%a:%U' /var/log/lmp)" = 700:root
  grep -qx legacy /var/log/lmp/lmp-123.log
  python3 tests/check_logs.py
fi
