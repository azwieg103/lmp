Name:           lmp
Version:        %{lmp_version}
Release:        %{?lmp_release}%{!?lmp_release:ZWIEGNET.1.el10}
Summary:        Linux Media Player
License:        GPL-3.0-or-later
URL:            https://github.com/azwieg103/lmp
Source0:        %{name}-%{version}.tar.gz
BuildRequires:  epel-release
BuildRequires:  libdav1d-devel
BuildRequires:  gcc-c++
BuildRequires:  make
BuildRequires:  cmake
BuildRequires:  pkgconfig
BuildRequires:  qt6-qtbase-devel
BuildRequires:  gstreamer1-devel
BuildRequires:  gstreamer1-plugins-base-devel
BuildRequires:  desktop-file-utils
BuildRequires:  lame
BuildRequires:  /usr/bin/ffmpeg
BuildRequires:  gstreamer1-plugins-base
BuildRequires:  gstreamer1-plugins-good

Requires(pre):  procps-ng
Requires:       logrotate
Requires:       python3
Requires:       udisks2
Requires:       util-linux-core
Requires:       systemd
Requires:       epel-release
Requires:       libdav1d
Requires:       lame
Requires:       /usr/bin/ffmpeg
Requires:       avahi-tools
Requires:       qt6-qtbase
Requires:       qt6-qtbase-gui
Requires:       qt6-qtwayland
Requires:       gstreamer1
Requires:       gstreamer1-plugins-base
Requires:       gstreamer1-plugins-good
Recommends:     gstreamer1-plugins-ugly-free
Recommends:     gstreamer1-plugins-bad-free
Recommends:     cdparanoia
Recommends:     flac
Recommends:     vorbis-tools

%description
Linux Media Player is a Windows Media Player style desktop application for
Enterprise Linux 10. It keeps a music library, plays common audio formats, and
syncs that library to a USB mass-storage device using Windows Media Player's
folder layout and sync relationship.

%prep
%setup -q -n lmp

%build
# Apply the distribution's compiler and linker flags without letting the RPM
# configure helper leak build-only options into installed paths. CMake is
# invoked directly, the same way the GnuCOBOL package invokes configure.
export CFLAGS="%{optflags}"
export CXXFLAGS="%{optflags}"
export LDFLAGS="%{build_ldflags}"
export PKG_CONFIG_PATH="%{_builddir}/lmp/taglib-local/lib64/pkgconfig:%{_builddir}/lmp/taglib-local/lib/pkgconfig:${PKG_CONFIG_PATH:-}"
cmake -S vendor/taglib -B taglib-build -DCMAKE_INSTALL_PREFIX="$PWD/taglib-local" -DBUILD_SHARED_LIBS=OFF -DBUILD_TESTING=OFF -DWITH_ZLIB=OFF
cmake --build taglib-build -j"$(nproc)"
cmake --install taglib-build
cmake -S . -B build -G "Unix Makefiles" \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX=%{_prefix} \
    -DCMAKE_INSTALL_LIBDIR=%{_libdir} \
    -DCMAKE_SKIP_INSTALL_RPATH=ON
cmake --build build -j"$(nproc)"

%check
cd build && QT_QPA_PLATFORM=offscreen ctest --verbose --output-on-failure

%install
install -d -m 0700 %{buildroot}/var/log/lmp/users
install -Dm0644 packaging/lmp.logrotate %{buildroot}/etc/logrotate.d/lmp
install -Dm0644 packaging/lmp-log %{buildroot}/usr/libexec/lmp-log
for unit in lmp-log.socket lmp-log.service; do
    install -Dm0644 packaging/$unit %{buildroot}/usr/lib/systemd/system/$unit
done
DESTDIR=%{buildroot} cmake --install build
desktop-file-validate %{buildroot}%{_datadir}/applications/lmp.desktop

%pre
# Refuse pre-planted entries in the formerly group-writable directory.
if [ -L /var/log/lmp ]; then exit 1; fi
if [ -d /var/log/lmp ]; then
    chmod 0700 /var/log/lmp || exit 1
    if [ -L /var/log/lmp/users ] || [ -L /var/log/lmp/main.log ]; then exit 1; fi
    if [ -e /var/log/lmp/users ] && [ "$(stat -c %%u /var/log/lmp/users)" != 0 ]; then exit 1; fi
fi
# Stop old application instances before replacing the executable.
# Match the exact process name across all logged-in users.
if [ "$1" -gt 1 ]; then
    /usr/bin/pkill -TERM -x lmp || :
    for attempt in 1 2 3 4 5 6 7 8 9 10; do
        /usr/bin/pgrep -x lmp >/dev/null || break
        sleep 1
    done
    /usr/bin/pkill -KILL -x lmp || :
fi

%post
systemctl daemon-reload >/dev/null 2>&1 || :
systemctl enable --now lmp-log.socket >/dev/null 2>&1 || :
systemctl try-restart lmp-log.service >/dev/null 2>&1 || :
touch --no-create %{_datadir}/icons/hicolor || :
gtk-update-icon-cache -q %{_datadir}/icons/hicolor || :
update-desktop-database %{_datadir}/applications || :

%preun
if [ "$1" = 0 ]; then
    systemctl disable --now lmp-log.socket >/dev/null 2>&1 || :
    systemctl stop lmp-log.service >/dev/null 2>&1 || :
fi

%postun
touch --no-create %{_datadir}/icons/hicolor || :
gtk-update-icon-cache -q %{_datadir}/icons/hicolor || :
update-desktop-database %{_datadir}/applications || :

%posttrans
touch --no-create %{_datadir}/icons/hicolor || :
gtk-update-icon-cache -q %{_datadir}/icons/hicolor || :
update-desktop-database %{_datadir}/applications || :

%files
%attr(0700,root,root) %dir /var/log/lmp
%attr(0700,root,root) %dir /var/log/lmp/users
%config(noreplace) /etc/logrotate.d/lmp
/usr/libexec/lmp-log
/usr/lib/systemd/system/lmp-log.*
%license LICENSE
%doc README.md
%{_bindir}/lmp
%{_mandir}/man1/lmp.1*
%{_datadir}/applications/lmp.desktop
%{_datadir}/icons/hicolor/scalable/apps/com.zwiegnet.lmp.svg
%{_datadir}/icons/hicolor/16x16/apps/com.zwiegnet.lmp.png
%{_datadir}/icons/hicolor/22x22/apps/com.zwiegnet.lmp.png
%{_datadir}/icons/hicolor/24x24/apps/com.zwiegnet.lmp.png
%{_datadir}/icons/hicolor/32x32/apps/com.zwiegnet.lmp.png
%{_datadir}/icons/hicolor/48x48/apps/com.zwiegnet.lmp.png
%{_datadir}/icons/hicolor/64x64/apps/com.zwiegnet.lmp.png
%{_datadir}/icons/hicolor/128x128/apps/com.zwiegnet.lmp.png
%{_datadir}/icons/hicolor/256x256/apps/com.zwiegnet.lmp.png
%{_datadir}/icons/hicolor/512x512/apps/com.zwiegnet.lmp.png
%{_prefix}/lib/firewalld/services/lmp.xml
%{_datadir}/metainfo/lmp.metainfo.xml

%changelog
* Fri Jan 01 2027 Zwiegnet <programming@zwiegnet.com> - 1.2.39-1
- Add USB reformat-and-resync recovery, bound sync flush waits, and keep replaced tracks until space is confirmed.

* Wed Dec 09 2026 Zwiegnet <programming@zwiegnet.com> - 1.2.29-1
- Stop all running LMP instances before RPM upgrades.

* Sun Dec 06 2026 Zwiegnet <programming@zwiegnet.com> - 1.2.24-1
- Reserve 1% of device capacity, capped at 1 GB, and enforce it before staging sync writes.

* Sun Dec 06 2026 Zwiegnet <programming@zwiegnet.com> - 1.2.23-1
- Add Force Rebuild and retry manifest saves against the same mounted device.

* Sun Dec 06 2026 Zwiegnet <programming@zwiegnet.com> - 1.2.22-1
- Fall back to local manifest backups and report device file errors.

* Sun Dec 06 2026 Zwiegnet <programming@zwiegnet.com> - 1.2.21-1
- Report recovery progress and avoid repeatedly reading library music during manifest rebuild.

* Sun Dec 06 2026 Zwiegnet <programming@zwiegnet.com> - 1.2.20-1
- Show device sync and manifest rebuild status and retry sync after successful recovery.

* Sun Dec 06 2026 Zwiegnet <programming@zwiegnet.com> - 1.2.19-1
- Recover sync relationships from device contents and complete the Buick 2013 MP3 profile.
- Add incremental media browsing, device filters, and DLNA video and Chromecast Play To.

* Sat Dec 05 2026 Zwiegnet <programming@zwiegnet.com> - 1.2.13-1
- Expose per-device entire music library sync in Set Up Sync while retaining playlist priority.

* Sat Dec 05 2026 Zwiegnet <programming@zwiegnet.com> - 1.2.11-1
- Require EPEL and dav1d runtime; report missing codecs and clear stale movie artwork.

* Fri Dec 04 2026 Zwiegnet <programming@zwiegnet.com> - 1.2.10-1
- Draw a video in the center when the file has a picture stream, including on Wayland, and keep a thumbnail in the Now Playing pane.
- Install the launcher icon as com.zwiegnet.lmp so KDE does not keep the old green tile cached under the name lmp.
* Fri Dec 04 2026 Zwiegnet <programming@zwiegnet.com> - 1.2.9-1
- Raise the volume slider to 200 percent with a soft limiter, and play library videos in the center.
* Fri Dec 04 2026 Zwiegnet <programming@zwiegnet.com> - 1.2.8-1
- Keep the left pane a full-height navigation tree. The center is the visualization or the list, and the right pane always shows what is playing.
- Use album art in track notifications, and the recolored Zwiegnet logo when a track has no art.
- Show the full current logo in About, and take the version from the build.
* Fri Dec 04 2026 Zwiegnet <programming@zwiegnet.com> - 1.2.7-1
- Move playback into the right Now Playing pane, with click-to-seek and a time bubble.
- Save new playlists as .wpl and move deleted playlists to the Trash without touching songs.
* Fri Dec 04 2026 Zwiegnet <programming@zwiegnet.com> - 1.2.6-1
- Anchor the right Now Playing video at the top and move shuffle, repeat, and volume to that pane.
* Fri Dec 04 2026 Zwiegnet <programming@zwiegnet.com> - 1.2.5-1
- Crop the Zwiegnet arches tight and center them on a smaller header tile.
- Keep the music library across restarts, and start with ~/Music plus /data/Music when that folder exists.
- Import Windows playlists and repair their paths from a folder the user picks.
- Keep Now Playing in the center, with the library and a mini player available beside it.
* Fri Dec 04 2026 Zwiegnet <programming@zwiegnet.com> - 1.2.4-1
- Scan Pictures and the top level of Videos in the background when LMP starts.
* Fri Dec 04 2026 Zwiegnet <programming@zwiegnet.com> - 1.2.3-1
- Add a track and artist info pane under the Play list, and match official-video filenames.
* Fri Dec 04 2026 Zwiegnet <programming@zwiegnet.com> - 1.2.2-1
- Recolor the Zwiegnet raster logo into navy and theme blue on the glossy tile.
- Show a video in Now Playing when the file or a matching video has picture, with a thumbnail grid for Pictures and Videos.
- Make Options and the rest of the chrome readable, and give the volume and seek sliders a visible groove.
* Fri Dec 04 2026 Zwiegnet <programming@zwiegnet.com> - 1.2.1-1
- Play music with playbin's own audio sinks. A visualizer or video error no longer stops or crashes playback.
- Recolor the Zwiegnet arches to dark navy and theme blue.
* Fri Dec 04 2026 Zwiegnet <programming@zwiegnet.com> - 1.2.0-1
- Share the library read-only with DLNA TVs while LMP is open, including Play To.
- Add a tabbed Options window and CD ripping with MusicBrainz disc lookup.
- Update wrong or missing album and track info from MusicBrainz, with a review list and undo.
- Add Pictures and Videos libraries. Videos stay at the top of the folder unless subfolders are enabled.
- Put the Zwiegnet name on the blue arch icon, through 512px and SVG.
- Add a header search box that filters the current view, with a Library scope for the whole collection.
* Fri Dec 04 2026 Zwiegnet <programming@zwiegnet.com> - 1.1.1-1
- Keep Now Playing on the visualizer when a windowed GStreamer video sink cannot be created.
- Draw any video frames with appsink so GNOME and KDE Wayland do not need an X11 window handle.
- Require qt6-qtwayland, force the Fusion style, and install a desktop entry with the Zwiegnet blue icon.
- Recover from a corrupt library database or settings file instead of crashing on the next launch.
* Fri Dec 04 2026 Zwiegnet <programming@zwiegnet.com> - 1.1.0-1
- Look up missing album covers from MusicBrainz and the Cover Art Archive.
- Brand the player with the Zwiegnet logo and a cohesive blue chrome.
- Add a per-device car stereo sync profile so a stick stays inside common head-unit index limits.
- Add a Now Playing visualization view driven by the GStreamer spectrum element.
- Never delete library files on the computer, and sync a whole folder or the library to a device.
- Rescan the library on startup and then fill in missing album info and artwork.
* Fri Dec 04 2026 Zwiegnet <programming@zwiegnet.com> - 1.0.0-1
- Initial Enterprise Linux 10 package.
