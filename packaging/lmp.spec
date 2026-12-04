%global _missing_build_ids_terminate_build 0
%global __provides_exclude_from ^%{_libdir}/lmp/.*$
# Sonames of the private runtime. Keep this in sync with scripts/bundle-webengine.py.
%global __requires_exclude ^(libabsl_|libaribb24\\.so\\.|libaribcaption\\.so\\.|libcjson\\.so\\.|libcodec2\\.so\\.|libcpuinfo\\.so\\.|libgme\\.so\\.|libhwy\\.so\\.|libilbc\\.so\\.|libaom\\.so\\.|libavcodec\\.so\\.|libavformat\\.so\\.|libavutil\\.so\\.|libbluray\\.so\\.|libdav1d\\.so\\.|libjxl|libmodplug\\.so\\.|libopenmpt\\.so\\.|librist\\.so\\.|libsodium\\.so\\.|libswresample\\.so\\.|libudfread\\.so\\.|libunwind\\.so\\.|libvmaf\\.so\\.|libvpl\\.so\\.|libmbedcrypto\\.so\\.|libopenh264\\.so\\.|libopencore-amr|libpgm-|libQt6Positioning\\.so\\.|libQt6WebChannel\\.so\\.|libQt6WebEngine|librav1e\\.so\\.|libre2\\.so\\.|libsoxr\\.so\\.|libsrt\\.so\\.|libSvtAv1Enc\\.so\\.|libvo-amrwbenc\\.so\\.|libxvidcore\\.so\\.|libzmq\\.so\\.|libzvbi\\.so\\.|libqt6keychain\\.so\\.)

Name:           lmp
Version:        %{lmp_version}
Release:        %{?lmp_release}%{!?lmp_release:ZWIEGNET.1.el10}
Summary:        Linux Media Player
License:        GPL-3.0-or-later AND LGPL-2.1-or-later AND LGPL-3.0-only AND BSD-2-Clause AND BSD-3-Clause AND MIT AND Apache-2.0
URL:            https://github.com/azwieg103/lmp
Source0:        %{name}-%{version}.tar.gz
BuildRequires:  gcc-c++
BuildRequires:  make
BuildRequires:  cmake
BuildRequires:  pkgconfig
BuildRequires:  qt6-qtbase-devel
BuildRequires:  gstreamer1-devel
BuildRequires:  gstreamer1-plugins-base-devel
BuildRequires:  taglib-devel
BuildRequires:  desktop-file-utils
BuildRequires:  qtkeychain-qt6-devel
BuildRequires:  qtkeychain-qt6
BuildRequires:  qt6-qtwebengine-devel
BuildRequires:  qt6-qtwebengine
BuildRequires:  python3
BuildRequires:  patchelf
BuildRequires:  cpio
BuildRequires:  binutils

Requires:       qt6-qtbase
Requires:       qt6-qtbase-gui
Requires:       qt6-qtwayland
Requires:       libsecret
Requires:       taglib
Requires:       gstreamer1
Requires:       gstreamer1-plugins-base
Requires:       gstreamer1-plugins-good
Recommends:     gstreamer1-plugins-ugly-free
Recommends:     gstreamer1-plugins-bad-free
Recommends:     udisks2
Recommends:     cdparanoia
Recommends:     flac
Recommends:     vorbis-tools

%description
Linux Media Player is a classic-style desktop music and video player for
Enterprise Linux 10. It keeps a music library, plays common audio and video
files, and syncs that library to a USB mass-storage device using album folders
and a sync relationship. YouTube entries play in the window through a private
Qt WebEngine runtime shipped in this package.

%prep
%setup -q -n lmp

%build
# Apply the distribution's compiler and linker flags without letting the RPM
# configure helper leak build-only options into installed paths. CMake is
# invoked directly, the same way the GnuCOBOL package invokes configure.
export CFLAGS="%{optflags}"
export CXXFLAGS="%{optflags}"
export LDFLAGS="%{build_ldflags}"
cmake -S . -B build -G "Unix Makefiles" \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX=%{_prefix} \
    -DCMAKE_INSTALL_LIBDIR=%{_libdir} \
    -DLMP_GOOGLE_CLIENT_ID="%{?lmp_google_client_id}" \
    -DLMP_GOOGLE_CLIENT_SECRET="%{?lmp_google_client_secret}"
cmake --build build -j"$(nproc)"

%check
# rpmbuild runs this as root. The launches below must be allowed to start
# Chromium if a test plays a YouTube entry. The installed player does not
# set these variables.
cd build && QT_QPA_PLATFORM=offscreen \
    QTWEBENGINE_DISABLE_SANDBOX=1 \
    QTWEBENGINE_CHROMIUM_FLAGS=--no-sandbox \
    ctest --output-on-failure

%install
DESTDIR=%{buildroot} cmake --install build
python3 scripts/bundle-webengine.py \
    --dest %{buildroot}%{_libdir}/lmp \
    --license-dest %{buildroot}%{_datadir}/licenses/lmp/third-party \
    --buildroot %{buildroot} \
    --filelist %{_builddir}/lmp/bundle-files.txt \
    --exclude-regex '%{__requires_exclude}' \
    --binary %{buildroot}%{_bindir}/lmp
desktop-file-validate %{buildroot}%{_datadir}/applications/lmp.desktop
cat >> %{_builddir}/lmp/bundle-files.txt <<'EOF'
%%license LICENSE
%%doc README.md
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
EOF

%post
touch --no-create %{_datadir}/icons/hicolor || :
gtk-update-icon-cache -q %{_datadir}/icons/hicolor || :
update-desktop-database %{_datadir}/applications || :

%postun
touch --no-create %{_datadir}/icons/hicolor || :
gtk-update-icon-cache -q %{_datadir}/icons/hicolor || :
update-desktop-database %{_datadir}/applications || :

%posttrans
touch --no-create %{_datadir}/icons/hicolor || :
gtk-update-icon-cache -q %{_datadir}/icons/hicolor || :
update-desktop-database %{_datadir}/applications || :

%files -f %{_builddir}/lmp/bundle-files.txt

%changelog
* Fri Dec 04 2026 Zwiegnet <programming@zwiegnet.com> - 1.4.1-1
- Ship a private Qt WebEngine runtime in the package so YouTube playback does not need EPEL.
- Keep spelling dictionaries out of the package, and leave the browser sandbox on outside the test suite.
* Fri Dec 04 2026 Zwiegnet <programming@zwiegnet.com> - 1.4.0-1
- Copy YouTube playlists into the library, read-only. Local playlists are left alone.
- Play those videos in the window with the official YouTube player, and show the thumbnail beside the title and channel.
- Drop Google Photos and any saved sign-in that could change YouTube or open Photos.
- Start the YouTube player when a video plays, so opening the window does not start it.
* Fri Dec 04 2026 Zwiegnet <programming@zwiegnet.com> - 1.3.1-1
- Sign in with Google from the browser. The package can carry a desktop OAuth client injected at build time.
- Show the playing video in the center and in the Now Playing pane from the same frames.
- Keep the About window wide enough to show its title and text.
* Fri Dec 04 2026 Zwiegnet <programming@zwiegnet.com> - 1.3.0-1
- Sync YouTube playlist membership both ways. Videos stay on YouTube and are not downloaded.
- View Google Photos chosen in the Photos Picker. Pictures and videos are streamed in memory and are not saved.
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
- Import playlists from other computers and repair their paths from a folder the user picks.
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
