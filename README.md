# Linux Media Player

Linux Media Player (LMP) is a desktop music player for AlmaLinux 10 and the rest of the Enterprise Linux 10 family. The window follows the Windows Media Player 11/12 library: a classic menu bar, a navigation pane, a track list, Play / Burn / Sync tabs, and a playback bar. The part that has to match Windows Media Player is USB sync: the on-device folders, the playlist files, and the rule that a later sync copies only what changed and removes what is no longer in the sync set.

**No warranty or support is provided.** Packages from this repository are supplied as-is.

Current source version: **1.2.39** (AlmaLinux / Enterprise Linux 10, KDE or GNOME, Wayland or X11). Install the binary RPM from [GitHub Releases](https://github.com/azwieg103/lmp/releases/latest) after enabling EPEL.

![Linux Media Player library](docs/lmp-library.png)

The application icon is the Zwiegnet arch from [zwiegnet.com](https://zwiegnet.com). The path geometry is the one in `azwieg103/zwiegnet` `img/zwiegnet.svg`, which matches `img/zwiegnet-bimi.svg`. The arches are the pixels from `img/zwiegnet.jpg`, recolored in place: black becomes dark navy `#071833` and green becomes theme blue `#5aa2f2`, on the glossy blue tile. The shapes are not redrawn. The header, window icon, and About box use that icon. The widget style is Fusion plus that stylesheet, so GNOME and KDE Plasma look the same. `Icon=com.zwiegnet.lmp` in the desktop file points at the hicolor PNG and SVG installed by the RPM. The name is not `lmp`, so a Plasma icon cache that still has the old green tile under that name is not used.

The volume slider runs from 0 to 200 percent (100, 125, 150, or 200 in Options). Up to 100 percent the gain is the same linear level as before; above that it rises on a cubic curve and a soft limiter keeps the peaks down. A video chosen in Videos, or any file whose stream has picture (`n-video` greater than 0), plays in the center. The center switches to that picture even if it was showing album art. Full screen is F11, F, or a double-click. Transport, including the 10-second skip buttons, works for video. The right pane shows a still from the video. Frames are copied from a GStreamer appsink into the Qt window, so Wayland and X11 do not need a video window handle. Visualization choices stay available for audio and are turned off while a video is showing.

EPEL 10 is required. Runtime dependencies are intended to resolve from BaseOS, AppStream, Extras and EPEL only. LMP registers its own GStreamer AV1 decoder backed by dav1d from EPEL; the library alone would not register a decoder.

## Changelog

- **1.2.39** — Manifest recovery can reformat an eligible USB stick and resync, sync flush no longer hangs at 99%, and a nearly-full replace no longer deletes a track before confirming space.
- **1.2.38** — Startup scans stop on symlink loops, DLNA suffix ranges return the last bytes, idle media-server sockets close, and `--play` exits when the file ends.
- **1.2.37** — Discovery no longer writes a 30-second heartbeat to `/var/log/lmp`. SYNC and MANIFEST lines are recorded in `main.log`, and overlapping discovery timers are coalesced.
- **1.2.36** — USB sync continues on a nearly full drive by replacing tracks in place, Sync Log records failed or unfinished runs, and stale manifest paths are removed.
- **1.2.35** — Sync Log in the Sync pane, concise DRM/WMA transcode errors, 96 kbps recompression of higher-bitrate device copies, and live USB free-space reporting.
- **1.2.34** — Mount-aware sync validation, shared UDisks2 discovery, confirmed force unmount and [rotating system and user logs](docs/usb-diagnostics.md).

- **1.2.31** — Correct false filename collisions involving manifest-owned paths and recovery naming. Existing duplicate cleanup remains pending.
- **1.2.30** — Native streaming audio analysis and reuse of eligible compressed device files during metadata refresh.
- **1.2.29** — Stop old LMP processes during RPM upgrades.
- **1.2.27–1.2.28** — Audio level analysis and explicit ID3 user-text frames.
- **1.2.26** — Compatibility Report dialog and CSV export.
- **1.2.25** — Global ID3v2.3 cleanup, duration tags, exact source deduplication and configurable compression.

- **1.2.24** — Reserve 1% of device capacity, capped at 1 GB, for manifest recovery.

- **1.2.23** — Force a fresh sync manifest from device contents and retry failed saves without repeating the scan.

- **1.2.22** — Back up manifests before matching tracks, fall back to local storage, and show the file error when recovery is blocked.

- **1.2.21** — Show manifest rebuild progress, reuse library checksums during recovery, and check for cancellation during file reads.

- **1.2.20** — Show sync and manifest rebuild activity separately and offer to rebuild and retry a blocked sync.

- **1.2.19** — Separate Buick IntelliLink profiles, default MP3 conversion, device manifest recovery, persistent media indexing, and music and video Play To.

- **1.2.10** — Video with a picture stream is drawn in the center instead of the album-art panel, with a thumbnail in Now Playing. The 10-second skip buttons fit their labels.
- **1.2.9** — Volume to 200 percent with a soft limiter, and library video in the center with full-screen transport.
- **1.2.8** — Fixed three-pane layout: navigation tree, center visualization or list, Now Playing on the right. Current logo in About and notifications.
- **1.2.7** — Transport, seek bubble, and playlist create/delete/dedupe in the Now Playing pane.
- **1.2.6** — Now Playing pane while the library fills the center.
- **1.2.0** — DLNA streaming, CD ripping, Pictures and Videos, album info, header search.

On a Wayland session the package requires `qt6-qtwayland`, so the window is a native Wayland client instead of an XWayland window. On X11 it uses the Xcb platform plugin that comes with Qt. Video frames, when a file has any, are copied out of a GStreamer appsink and painted in Now Playing. `xvimagesink`, `waylandsink`, `glimagesink`, and other windowed sinks are not used. Audio tries PipeWire, then PulseAudio, then ALSA. The spectrum visualizer is optional: if that element is missing, playback continues. A tray icon is shown when the desktop offers one (Plasma does; GNOME often does not). Track changes also send a FreeDesktop notification, which both GNOME and KDE display. These Wayland and X11 sessions were checked with an offscreen and Xvfb build; a full GNOME or Plasma login is still the place to confirm the live compositor.

![Now Playing](docs/lmp-now-playing.png)

![Sync](docs/lmp-sync.png)

![Options](docs/lmp-options.png)

## Toolkit

LMP uses **Qt 6 Widgets**, **GStreamer 1**, **TagLib**, and **SQLite**.

For AlmaLinux 10, build and install dependencies come from BaseOS, AppStream, Extras and EPEL. The RPM build compiles the pinned TagLib 2.0.2 source.

| Piece | Package | Role |
| --- | --- | --- |
| Qt 6 Widgets, SQL, Concurrent | `qt6-qtbase`, `qt6-qtbase-gui`, `qt6-qtwayland`, `qt6-qtbase-devel` | Classic menu bar, panes, the SQLite driver, and a native Wayland window |
| GStreamer | `gstreamer1`, `gstreamer1-plugins-base`, `gstreamer1-plugins-good` | Playback. Base covers WAV, FLAC, and Ogg Vorbis. Good includes the mpg123 MP3 decoder |
| TagLib 2.0.2 | Built into the RPM | Artist, album, album artist, genre, year, track, disc, and embedded art |
| LAME | `lame` from EPEL | CBR MP3 encoder for sync and CD ripping |
| Avahi | `avahi-tools` | Chromecast discovery over mDNS |
| SQLite | through Qt's `QSQLITE` driver | Library database |

GTK 4 would also be packaged, but a Windows Media Player style menu bar, tree, and table is a closer fit for Qt Widgets than for a libadwaita layout. Qt Multimedia is not required; playback talks to GStreamer `playbin` directly, which is the plugin set already used by the EL desktop. Now Playing does not attach glimagesink, xvimagesink, or a Qt video sink. If that window cannot be created, or the stream errors, LMP logs the failure and keeps the album-art visualizer on screen.

WMA containers can be demuxed with `gstreamer1-plugins-ugly-free` (`asfdemux`). AAC (M4A) and WMA audio decoding need a decoder element such as one from `gstreamer1-plugins-bad-free` or a GStreamer libav plugin, when that package is available. Check with `gst-inspect-1.0 mpg123audiodec`, `avdec_aac`, or `avdec_wmav2`.

## Features

- Music categories open as lists. **View → Music category thumbnails** adds alphabetical tiles for Artist, Album and Genre. Open a tile to see its songs. Right-click songs, album or category thumbnails, or queue entries to add them to a playlist. You can also drop selected songs on a saved playlist in the navigation pane and choose where to insert them.
- The header search box sits at the top right, next to the view title, on every view. Typing filters the current view immediately: Music, Artist, Album, Genre, a playlist, Pictures, Videos, a device, Now Playing, and the Burn, Sync, or Rip list that is open. Choose **Library** in the box beside it to search the whole music library. Ctrl+F focuses the box.
- Pictures and Videos sit in the navigation pane. Pictures reads the XDG Pictures folder (`~/Pictures` unless you choose another). Videos reads the XDG Videos folder and, unless **Include video subfolders** is on, only the top level. Double-click a picture for a viewer and slideshow. Double-click a video to play it in Now Playing. Video frames are drawn into that view with a GStreamer appsink, which does not need an X11 window handle, so it works on a KDE Wayland session. If the frame sink cannot be created, Now Playing stays on the visualizer. Both views reuse a persistent folder index. LMP loads thumbnails as they scroll into view. Neither view deletes or rewrites its files.
- Tags stored: title, artist, album artist, album, genre, year, track number, disc number, duration, and embedded artwork.
- Missing covers can be filled from MusicBrainz and the Cover Art Archive. See below.
- The library is a SQLite database at `$XDG_DATA_HOME/lmp/library.db` (normally `~/.local/share/lmp/library.db`). It is opened from that file on every launch. A scan updates changed files and does not throw the library away. With no folders configured yet, LMP watches `~/Music`, and `/data/Music` when that directory exists.
- The left pane is always the full-height navigation tree. Choosing an artist, album, playlist, or the other library nodes changes only the center. The center is either the visualization (or the video, when the file has picture) or the list: album covers, the track table, playlist editing, or picture and video thumbnails. **View → Visualization**, the Visualization button, or a double-click on the item that is already playing returns to the picture. The right pane always shows what is playing: video or album art, the song, the seek bar, previous/play/stop/next, the queue, and Shuffle, Repeat, and volume. Clicking the seek groove jumps to that time, and a time bubble follows the pointer. Panes do not trade contents. Only splitter widths are restored. Media keys still use the Play menu shortcuts.
- **File → New playlist** (and the + beside Playlists) saves a `.wpl` in `/data/Music/Playlists` when that folder can be created, otherwise `~/Music/Playlists`. That folder is part of the library scan. Rename, drag to reorder, and add or remove tracks, and the file is written again. **Delete playlist** moves only the playlist file to the Trash. **Tools → Find duplicate playlists** and **Remove duplicate entries** do the same. Music files are not deleted.
- Playback controls: play/pause, stop, previous, next, seek, volume, mute, shuffle, and repeat (off, all, one).
- **View → Visualizations** chooses Album art, Bars and Waves, or Alchemy. Bars and Waves is the default. See below.
- Playlists: create, rename, reorder, delete, and add from the library. Import `.wpl`, `.m3u`, `.m3u8`, `.pls`, and `.zpl` (including Windows paths and files found under the music folders). **Tools → Fix playlists** suggests matches and asks, with the desktop folder dialog, where the music lives now. Unresolved rows stay in the playlist. Music files are not deleted.
- USB mass-storage sync, described below. A monitored folder, or the whole library, can be part of a device's sync set and is included again when new files appear.
- Removing a song from the library or a playlist only changes the database. LMP does not delete files on this computer.
- While LMP is open, **Stream → Turn on media streaming** shares the library read-only with DLNA TVs. See below.
- A Burn tab that holds a list. Disc burning itself is not implemented; the list can be exported as M3U.

## Recalculate audio metadata (1.2.32)

Right-click a synchronized device and choose **Recalculate Audio Metadata…**. This optional background job reads managed MP3 files from the existing manifest and updates only the peak and RMS tags, without re-encoding audio or changing the library. Use the sync progress and Cancel controls; do not eject during the operation. Completed files remain updated if cancelled. The operation needs temporary space for one track on the device.

Peak measurement requests native floating-point MP3 decoding and does not clamp amplitudes above 1.0. If the decoder cannot supply the required format, the file is left unchanged and counted as an error. Exact legacy private-frame mathematics remains unverified. Existing synchronized tracks are not forced through another full sync: metadata revision remains 6.

## Windows Media Player comparison and validation

LMP is an independent implementation of a familiar library and removable-media workflow, not a binary-compatible replacement for Windows Media Player (WMP). The comparison below separates observed device output from intended behavior. The reference is a Windows-created USB drive labeled ANDY; DATA is the LMP-created test drive. Measurements were taken in December 2026 using file, ffprobe and FFmpeg astats on AlmaLinux 10.

### Audio and video formats

| Area | WMP reference / behavior | LMP |
| --- | --- | --- |
| Audio playback | MP3, WMA, WAV and other formats depending on Windows version and installed codecs | Library recognizes MP3, FLAC, Ogg/Vorbis, Opus, M4A, AAC, MP4, WMA, ASF and WAV; decoding depends on GStreamer plugins |
| Video containers | WMV/ASF, AVI, MPEG and MP4 among others; support varies by Windows version and codecs | Scans MP4, M4V, MKV, WebM, AVI, MOV, WMV, MPG, MPEG, TS, M2TS, MTS, VOB, DivX, OGV and FLV |
| Video codecs | Version and codec dependent | H.264, HEVC, VP8/VP9, MPEG and legacy codecs require appropriate installed GStreamer decoders; AV1 has an LMP dav1d-backed decoder |
| Video rendering | Native Windows media stack | GStreamer appsink to Qt, including Wayland and X11; local video playback, fullscreen and Now Playing |
| USB sync | Reference drive contains MP3 music | Music only, plus playlist and album-art sidecars; no picture or video library sync |
| Streaming | Play To / DLNA | DLNA, compatible Roku and Chromecast discovery; receiver codec support required |

Container recognition does not guarantee decoding. AV1 playback was confirmed in the local test environment; no exhaustive video codec or WMP video comparison was performed. No claim is made that all AV1 profiles or bit depths are supported.

### USB audio compression

New device settings default to 128 kbps; 96 and 320 kbps and original quality are among the selectable settings. When conversion is required, LAME uses constant bitrate, joint stereo and 44.1 kHz output. Existing MP3s at or below the selected bitrate can be retained without re-encoding; therefore these encoder settings are not a guarantee for every copied file. Original library audio is not modified by USB sync.

The ANDY reference sample used MPEG-1 Layer III, 128 kbps, 44.1 kHz, joint stereo and ID3v2.3. The DATA sample used 96 kbps with the same sample rate, channel mode and tag version. The reference bitrate was reported by file; frame-by-frame CBR validation was not performed.

Approximate audio payload size = duration in seconds × bitrate in kbps × 1000 / 8. Excludes tags, filesystem overhead and encoder padding.

| Bitrate | Four-minute track | Relative to 128 kbps |
| --- | ---: | ---: |
| 96 kbps | 2.88 MB | 25% smaller |
| 128 kbps | 3.84 MB | Reference |
| 192 kbps | 5.76 MB | 50% larger |
| 320 kbps | 9.60 MB | 150% larger |

At equal durations, 96 kbps allows approximately 33.3% more audio than 128 kbps in the same space. Lower bitrates trade fidelity for capacity; repeated lossy encoding should be avoided.

### Metadata and level mathematics

| Field | ANDY reference | DATA / LMP |
| --- | --- | --- |
| ID3 version | 2.3 | 2.3 |
| Basic tags | Title, artist, album, track, genre, year | Same basic fields; album artist and disc information retained when available |
| TLEN | Duration in milliseconds | Duration in milliseconds from TagLib |
| Embedded pictures | None in sampled MP3s | Removed during MP3 tag cleanup; external album artwork retained subject to profile |
| PeakValue / AverageLevel | Four-byte private ID3 frames in sampled tracks | Preserve genuine four-byte frames when audio is not re-encoded; do not fabricate replacement payloads |
| LMP_SAMPLE_PEAK / LMP_RMS_AMPLITUDE | Not part of reference | LMP user-text frames containing measured linear amplitude |

For N decoded PCM samples x[i], sample peak = max(abs(x[i])); RMS = sqrt(sum(x[i]^2)/N). Convert amplitude to dBFS with 20 log10(amplitude), and dBFS to amplitude with 10^(dBFS/20). These are sample measurements, not perceptual loudness (LUFS), ReplayGain or oversampled true peak. Analysis does not apply gain to the music.

Observed 1.2.30 DATA results (five distinct tracks, each appearing twice):

| Track | Stored RMS | FFmpeg RMS dBFS | Stored peak | FFmpeg peak dBFS |
| --- | ---: | ---: | ---: | ---: |
| Heartland | 0.16997081 | -15.392500 | 1.00000000 | +0.494723 |
| Easy Come, Easy Go | 0.13488671 | -17.400614 | 1.00000000 | +0.142971 |
| I'd Like To Have That One Back | 0.10579560 | -19.510646 | 0.97116089 | -0.254061 |
| The Man In Love With You | 0.12166053 | -18.297003 | 0.99996948 | +0.011098 |
| The Big One | 0.16499773 | -15.650403 | 1.00000000 | +1.032283 |

RMS agrees closely with the independent FFmpeg measurements. The observed decoder path appears to limit sample peaks near full scale; FFmpeg's floating-point decode can exceed 1.0 after lossy decoding. The LMP peak field is therefore not equivalent to an unclipped floating-point peak.

Earlier comparison of ten distinct tracks from George Strait's 50 Number Ones [Disc 2] found DATA RMS about 0.38 dB lower on average than ANDY, and sample peak about 0.34 dB lower on average. This is an observation, not proof of a particular encoder gain adjustment. For example, ANDY Heartland had RMS -15.343188 dBFS and peak +0.808487 dBFS, versus DATA -15.392500 and +0.494723.

The ANDY private frame bytes for Heartland were PeakValue a1 7e 00 00 and AverageLevel 7b 1b 00 00 (32417 and 7035 if interpreted as little-endian unsigned integers). Nine of the first ten sampled reference tracks shared the same peak payload despite differing decoded peaks. The average payloads shared a low byte of 0x7b. The exact legacy algorithm, scaling and measurement stage are unknown; LMP's user-text frames are not drop-in equivalents and no head-unit support for them is established.

### Incremental sync, recovery and known regression

LMP uses source identity, size, modification time, destination path, compression settings and MP3 metadata revision to decide whether work is needed. Exact source duplicates are detected with SHA-256 before the capacity budget. Metadata revision 6 enables the current audio-level fields. Version 1.2.30 streams decoded samples through a bounded GStreamer appsink rather than creating a temporary raw PCM file, and can reuse eligible already-compressed device files for metadata-only refresh. A full-library speed benchmark is still needed.

A December test found DATA at 99% usage (29 GiB used, 338 MiB available, 11,698 MP3 files). Numbered duplicates were observed for all five sampled tracks. SHA-256 confirmed that 01 Heartland.mp3 and 01 Heartland (2).mp3 were byte-identical. The onset was reported around 1.2.29, but the introducing commit is not established. Version 1.2.31 corrects manifest-owned path collisions and recovery planning; runtime validation and safe cleanup of existing redundant copies remain outstanding. Do not assume all numbered files are duplicates: distinct recordings may legitimately share a title. Unmanaged files must not be automatically deleted.

Use Sync Log in the Sync pane to review sync activity and per-track errors. Discovery is logged when a device is added, removed, remounted, or when discovery fails. Use Compatibility Report after a completed sync to inspect results and export CSV. Reports are session-local unless exported. The relationship is WMPInfo.xml or .LMPSync.xml, not a file named manifest. For the 2013 Buick Regal IntelliLink profile, 9,500 tracks and 255 files per folder are configurable project defaults, not a certified head-unit limit. Physical indexing and playback testing remain necessary.

Read-only diagnostics (adjust the mount path):

```bash
rpm -q lmp
df -h /run/media/andrew/DATA
ls -la /run/media/andrew/DATA
find /run/media/andrew/DATA -type f -iname '*.mp3' | wc -l
find /run/media/andrew/DATA -type f -iname '* (2).mp3' | wc -l
ffprobe -v quiet -show_entries format_tags -of json "track.mp3"
ffmpeg -nostdin -i "track.mp3" -af astats=metadata=0:reset=0 -f null -
```

Compare two suspected copies with sha256sum or cmp before considering cleanup. A second unchanged sync should copy no music; verify counts, free space, playlist references and elapsed time. No automatic cleanup is claimed for 1.2.31.

## Sync behavior

This is the Windows Media Player 11/12 mass-storage sync model, as documented by Microsoft's synchronization engine (`PercentSpaceReserved`, playlist priority, "Shuffle what syncs") and by the on-device layout WMP writes for a removable drive.

### What matches Windows Media Player

| Behavior | LMP |
| --- | --- |
| Device appears in the navigation pane | Removable and USB/MMC mounts from `lsblk`, with `/proc/mounts` plus `/sys/block/*/removable` as a fallback |
| Manual sync | Drag items to the Sync list and press **Start Sync** |
| Automatic sync | **Set Up Sync** chooses playlists, in priority order, and can start sync when the device connects |
| Audio layout | `Music/<Album Artist>/<Album>/<NN Title>.ext` |
| Album artist fallback | Album artist, then artist, then `Unknown Artist`. Empty album becomes `Unknown Album` |
| Track numbers | Present track numbers are zero-padded to at least two digits (`01 Song.mp3`). A missing track number is omitted (`Song.mp3`) |
| Empty title | Source file name, then `Unknown Title` |
| Invalid file name characters | `\ / : * ? " < > \|` and ASCII controls become `_`. This is the Windows Media Player rule "characters that are not valid in file names are replaced with an underscore" |
| Windows path cleanup | Trailing dots and spaces are removed. `.` and `..` cannot be path components. `CON`, `PRN`, `AUX`, `NUL`, `COM1`–`COM9`, and `LPT1`–`LPT9` gain a trailing `_` so the name is legal on FAT/NTFS |
| Collisions | A second file that wants the same name becomes `01 Song (2).mp3`. Comparison is case-insensitive, as on FAT |
| Playlists on the device | `Playlists/<name>.wpl`, Windows Media Playlist 1.0, with paths relative to that folder (`..\Music\...`) and backslashes |
| Album art | `Folder.jpg` and `AlbumArtSmall.jpg` in the album folder when the track has embedded art and that file name is not already taken by something LMP does not manage |
| Sync relationship | Only files LMP recorded are eligible for deletion. A file copied onto the stick by hand is left alone. If that file already occupies the target name, the synced copy is written beside it as ` (2)` |
| Incremental sync | A managed file is copied again when its source size or modification time changed, when the tag-derived path changed (the old path is then removed), or when the file is missing from the device. Unchanged files are not copied again |
| Removal | A managed file, playlist, or album-art file that is no longer in the sync set is deleted. Empty directories left behind are removed. The device root is not |
| Reserve space | LMP reserves 1% of capacity or 1 GB, whichever is smaller. Set Up Sync shows the reserved amount |
| Priority when the set does not fit | Lower priority number is synced first (the top of the list). Items that do not fit are skipped and later, smaller items can still be copied. Their status is **Will not fit** |
| Shuffle what syncs | When the selection does not fit, membership is a random subset that fills the budget. When it does fit, everything is synced |
| Progress | The Sync list shows **Synchronized to device**, **Removed from device**, **Will not fit**, **Exceeds vehicle limit**, or an error. The progress bar follows completed sync operations. The status bar reports copied, unchanged, removed, skipped, and error counts, and any car-stereo warning |
| PC is the master | Deleting a synced file on the device causes the next sync to copy it again, as long as it is still in the sync set |
| Music compression | New device profiles default to 128 kbps CBR MP3. LMP converts other music formats and reduces higher-bitrate MP3s. Other devices can use a different bitrate or Original quality |
| Media scope | Sync writes music, WPL playlists, and album artwork only. Artwork sidecars are JPEG at quality 75, up to 300 × 300 pixels |

A manual **Start Sync** treats the Sync list as the whole desired set, in list order. One-off rows are labeled **Files you added**. An automatic sync uses only the playlists saved for that device, in the priority set in **Set Up Sync**. A track that appears in more than one of those playlists is stored once and is listed in each playlist file that included it and that fit.

Two drives can sync at the same time. Select a drive in the Sync tab to see its progress, cancel its job, or review its result. Open a drive in Devices to browse its music by artist, album, genre or folder. When adding a track to a playlist, LMP uses the library original if it can identify it. A playlist entry for device-only music requires that drive to be mounted at the same path for playback.

If Start Sync finds a damaged or interrupted manifest, choose **Rebuild and Retry** to repair it and continue with the same selection. To repair the manifest on its own, right-click the drive and choose **Rebuild Sync Manifest**. The Sync pane shows which operation is active and its outcome. LMP backs up the old XML on the drive or in its local data directory before it checks the backup against the files still on the device, and identifies additional tracks that match the library. Unidentified files stay unmanaged. LMP blocks eject for that drive until its sync or repair finishes and its relationship can be read.

The relationship file on the device is `WMPInfo.xml`, or `.LMPSync.xml` when that device's vehicle profile is on. It records the partnership id, each managed relative path, the source size, and the source modification time. The same partnership id is stored in the library database, keyed by the filesystem UUID.

### Deliberate differences

1. **Playlist files are always written.** Windows Media Player's generic USB mass-storage provider often did not copy the `.wpl` onto the stick; people copied the playlist by hand and then found the paths still pointed at the PC. LMP writes `Playlists/<name>.wpl` with paths relative to that folder, which is the layout those workarounds were aiming at and the layout this project requires.
2. **"Shuffle what syncs" only randomizes when the selection does not fit.** Windows Media Player's help text says that with the box checked, every connection removes the previous set and adds a new random one, even when the library would fit. LMP syncs the full set when it fits. When it does not, LMP picks a random subset. Files that remain in the set and have not changed are not copied again.
3. **The relationship is `WMPInfo.xml` on the device.** Windows Media Player keeps the partnership in its own library (`CurrentDatabase_*.wmdb` under the user's Local AppData) and does not publish a portable manifest. LMP writes `WMPInfo.xml` so a later sync can tell its files from files the user copied, including after the library database is new. Adopting a device that already has a different partnership id asks first, because the next sync can delete files that partnership managed.
4. **Mass storage only.** Windows Media Player also syncs MTP phones and players through Windows Portable Devices. LMP sees USB mass-storage mounts. **Tools → Sync to folder** adds a directory as a sync target; Windows Media Player has no equivalent.
5. **Audio transcoding.** LMP uses LAME for optional MP3 conversion during USB sync. It does not implement general-purpose video transcoding or WMA encoding.
6. **UTF-8 names through the Linux mount.** udisks mounts vfat with UTF-8. Windows Media Player writes names through the Windows FAT driver. On a modern stick those names round-trip; a stick mounted with a legacy code page will not.
7. **Hyphens stay.** They are legal in file names. A report of Windows Media Player "removing a hyphen" was the album tag differing from a folder name the user had typed. Characters that are illegal in a Windows file name become `_`.
8. **Path length.** Each component is limited to 127 characters, and the relative path is kept within 240 characters by shortening the file name. That stays inside the traditional 260-character path a FAT device still has to survive on older Windows and car stereos. Windows Media Player itself will use a longer name when the filesystem allows it. The vehicle profile below can shorten names further.
9. **Vehicle profile.** Windows Media Player has no car-stereo layout. A stick it filled often will not index in a head unit. LMP's vehicle profile is an extra mode on top of the same relationship rules, not a different sync engine.

## Vehicle / car stereo compatibility

Many head units fail a Windows Media Player stick with "max index", "too many files", or a silent empty library. The limits that show up in owner manuals and in the units that actually fail are:

| Limit | What fails in the car | What LMP uses |
| --- | --- | --- |
| Files in one folder | 255 is the usual ceiling (Pioneer and a lot of older Ford and Japanese units). A long filename takes more than one FAT directory slot, so the real file count is lower than 255. | **255** per folder. A larger album is split into `Album`, `Album (2)`, and so on. |
| Folders on the volume | 255 and 999 are both common. | **512** on the Typical preset, **255** on Strict, **999** on Large. |
| Tracks on the volume | 255 (very old), **999** (older Honda, Toyota, and cheap units), **2500** (some GM), **9999** (many Kenwood, Alpine, and JVC). | **2500** Typical, **999** Strict, **9999** Large. |
| Folder depth | Often 8. The WMP layout `Music/Artist/Album/file` is only 4 and usually fits. | **8** Typical. Strict uses **3**, which flattens the artist and album into one folder. |
| File name length | The filesystem allows 255. Many radios only display or accept 32 or 64. | **64** Typical, **32** Strict. |
| Filesystem | FAT32 is the one older units read. exFAT and NTFS are a frequent reason a stick that works on the PC is invisible in the car. | LMP does not reformat the drive. Use FAT32 for the car. |
| Non-audio files | Playlists, `Folder.jpg`, `AlbumArtSmall.jpg`, `WMPInfo.xml`, and `desktop.ini` all count toward the index, and some units try to "play" them. | The vehicle profile skips playlists and artwork. The relationship file is `.LMPSync.xml`, and on a FAT filesystem LMP also sets the hidden attribute. |
| Playback order | The radio walks the FAT directory in the order entries were created, not alphabetical order. | Audio files are copied in artist / album / track order, then each folder is rewritten in that order so a FAT directory matches playback. |

Turn it on per device in **Set Up Sync → Vehicle / car stereo compatibility**. The checkbox is off until you enable it, so a phone or a drive you only use on the PC keeps the normal Windows Media Player layout. The Typical, Strict and Large presets fill the limits above; Custom accepts any of them, and **No limit** (0) lifts a single cap. When the selection still does not fit, the extra tracks are not copied. Their sync status is **Exceeds vehicle limit**, and the status bar plus a warning say how many were left off and which cap they hit. That is deliberate: writing the overflow produces a stick the car cannot index.

Right-click a folder under **Library → Folders**, or choose **Tools → Sync entire library**, to put that music in the device's sync set. The same Windows Media Player layout is used, and an enabled vehicle profile still applies its caps. The choice is stored with the device, so a later sync — including the one after a library scan while that device is selected — copies files added to the folder and removes device copies that are no longer in the set. **Stop syncing this folder** or **Stop syncing entire library** takes the music back out of the set. None of these actions delete the files on the computer. **Remove from library** only drops the database row.

The **2013 Buick Regal IntelliLink** preset defaults to 9,500 tracks. The **2017 Buick Regal IntelliLink** preset defaults to 14,500. Both use five path levels, 255 tracks per folder, short names, compressed album art, and cleaned MP3 tags. The 2013 preset defaults to 128 kbps CBR conversion when needed; device compression settings can override that default. Its limits can be adjusted without changing the selected Buick model. LMP reports whether the filesystem metadata verifies FAT32 and reports the source and device music byte totals and net savings. When Linux only identifies a FAT-family filesystem, the report marks the FAT32 variant as unverified. LMP leaves formatting to the operating system.

With the profile off, the relationship file remains `WMPInfo.xml`. With it on, LMP reads either name and writes `.LMPSync.xml`.

## Now Playing

Windows Media Player's Now Playing view is the graphics window: visualizations such as Bars and Waves and Alchemy, or album art when the visualization is turned off. LMP does the same thing in the center of the window.

Choosing something in the navigation tree shows it in the center and leaves playback running. **View → Visualization** opens the graphics window again.

| View → Visualizations | What you see |
| --- | --- |
| Album art | The cover for the current track, centered. This is visualization off. |
| Bars and Waves | Vertical bars and a moving wave. This is the default, in the same role as Windows Media Player's Bars and Waves. |
| Alchemy | Soft blobs that rise with the music, in the role of Alchemy. |

The picture is driven by GStreamer's `spectrum` element from `gstreamer1-plugins-good`, which the package already requires. Each band arrives in decibels and is drawn in the player blue (`#0e3a78`, `#1e6fd4`) with the Zwiegnet green (`#11E365`) on the bar caps and the louder Alchemy blobs. goom and libvisual are not used: goom paints its own palette, and libvisual is not a standard Enterprise Linux 10 package. If `spectrum` is missing, playback continues and Now Playing stays on album art or a quiet field.

The choice is saved as `visualization` in `lmp.conf` (`0` album art, `1` Bars and Waves, `2` Alchemy).

## Media streaming

Windows Media Player's **Stream → Turn on media streaming** and **Play To** publish the library to DLNA renderers. LMP does the same with a small server built on Qt Network, which the package already requires.

gupnp and gupnp-av are a GLib stack. They are not part of the AlmaLinux 10 base or CRB set this RPM is built from, and they would add a second HTTP and SSDP implementation. Qt Network is already linked for album-art downloads, so the server stays inside that stack and only implements the read-only pieces a TV needs: SSDP discovery, a MediaServer device, ContentDirectory browse, ConnectionManager, and HTTP GET of tracks and album art. Actions that create, delete, or import media are rejected. The process never opens a library file for writing.

The server runs only while LMP is open and streaming is turned on. The default name is **Zwiegnet LMP**. **Stream → Allowed devices** allows every address on the local network (private IPv4, link-local, and local IPv6) and refuses public addresses. You can add extra addresses or block some. With streaming enabled, LMP periodically discovers DLNA renderers and Roku ECP receivers over SSDP and Chromecast receivers through Avahi. **Stream → Play To** sends music or the current library video. For another video, right-click its thumbnail and choose **Play To**. Receivers must support the file's codec and container. Chromecast uses its Default Media Receiver. For mDNS discovery, the local Avahi daemon and the network must allow mDNS. A Roku that advertises DLNA renderer control can receive Play To directly. On Roku models that expose Roku Media Player through ECP, LMP can launch it for browsing and playing the shared library on the Roku. Firmware and network-control settings determine whether the Roku exposes remote launch.

TVs find the server by SSDP on UDP 1900 and then fetch media from TCP 50555. The RPM installs a firewalld service named `lmp`:

```bash
sudo firewall-cmd --permanent --add-service=lmp
sudo firewall-cmd --reload
```

The service opens those two ports. Streaming stays off until you turn it on, so installing the package does not publish the library by itself.

## Options and CD ripping

**Tools → Options** is a tabbed window for every preference: player, library, album info, rip music, devices, streaming, appearance, privacy, performance, and an advanced raw editor with import, export, and reset. Settings are stored in `lmp.conf`. Invalid values are refused. LMP never deletes music files on this computer; that checkbox is shown and cannot be turned off.

**Rip** reads an audio CD with `cdparanoia` (AppStream on AlmaLinux 10). MusicBrainz is asked for the disc when online album info is on. You can edit the track list, then rip to FLAC (`flac`), Ogg Vorbis (`oggenc` from `vorbis-tools`), WAV, or MP3 if `lame` is installed. The RPM includes LAME as an EPEL runtime dependency. The file name pattern defaults to `%albumartist%/%album%/%track% %title%`. Ripped files can be added to the library, album art can be fetched, and the disc can be ejected. Those choices are on the Rip Music tab.

Browse containers are All Music, Artist, Album, Genre, and Playlists.

## Album artwork

Windows Media Player's **Find album info** and **Update album info** asked Microsoft's online database for the release and its cover. LMP uses two open services instead:

- [MusicBrainz](https://musicbrainz.org/doc/MusicBrainz_API) to find a release from the album artist and album title.
- The [Cover Art Archive](https://musicbrainz.org/doc/Cover_Art_Archive/API) `front-500` image for that release.

Requests send `LinuxMediaPlayer/<version> ( https://github.com/azwieg103/lmp )` and are paced to one per second, which is MusicBrainz's published limit. The client prefers a release that has a front cover, then an Album (rather than a single), then the higher search score. If the first image is missing it tries up to three matches.

On startup, LMP rescans every monitored folder in the background and then looks up album info for albums that are new or still missing a cover or a year. The same pass compares album title, album artist, artist, track and disc numbers, year, genre, and track titles with MusicBrainz. A match of 90 or higher is written to the library. A match from 55 to 89 is kept in **Tools → Review album info** until you apply or dismiss it. Weaker matches are ignored. **Tools → Update all album info** runs the same pass on demand. The window stays usable. The status bar shows the folder being scanned and, afterward, "Updating album info…". Both the rescan and the album-info lookup are on by default. **Tools → Options** can turn off **Rescan monitored folders when LMP starts** and **Update new or incomplete albums after a scan** separately. With the second box off, startup does not contact the network. **Update all album info** still runs when you choose it.

Right-click an album (or a track) and choose **Find album info** to pick the release, or **Update album art** to accept the best match. **Tools → Update missing album art** queues every album that has no cover. Scanning only reads files. It does not delete them or change their tags. Automatic album info is written to the library and the artwork cache. A year is filled in only when the track had none. Existing artwork is left in place.

Downloaded images are stored in `$XDG_CACHE_HOME/lmp/coverart/<release-id>.jpg` and the library rows point at that file. The cover is shown beside the track list and at the top of the Play tab.

Writing the files:

| When | What is written |
| --- | --- |
| Startup scan, or **Update missing album art** | Cache and the library only. A missing year can be filled from the MusicBrainz release date. Your music files are not changed. |
| **Find album info** or **Update album art** on one album | Cache, the library, and `Folder.jpg` plus `AlbumArtSmall.jpg` in each directory that holds that album's files. Windows Media Player wrote those two names when it applied album info. `AlbumArtSmall.jpg` is a 200-pixel JPEG; WMP's copy was a small thumbnail of the same picture. |
| USB sync | `Folder.jpg` and `AlbumArtSmall.jpg` in the on-device album folder, from whatever art the library has (embedded or downloaded). That is the same pair the sync already wrote. |

Corrected titles, artists, album names, numbers, year, and genre are stored in the library database. The values that were there before the first correction are kept so **Review album info** can revert a track. The music file is rewritten only when **Write corrected tags back to the music file** is checked. That box is off by default. LMP never deletes the file. If `fpcalc` from the `chromaprint` package is installed and an AcoustID client key is set (Options, or `LMP_ACOUSTID_CLIENT`), a fingerprint can raise or lower the confidence. AlmaLinux 10 does not require that package; the MusicBrainz duration match works without it.

## What is not implemented

- Optical disc burning. The Burn tab keeps and exports a list; **Start Burn** says burning is not available.
- MTP / Windows Portable Devices phones and players.
- General-purpose video transcoding and WMA encoding.
- Auto playlists, skins, and the online media guide. Windows Media Player's goom-style plugins are not embedded; Now Playing is drawn by LMP from spectrum data. CD ripping and the Pictures and Videos libraries are included.
- Playback of a format whose GStreamer decoder is not installed. The error from GStreamer is shown in the status bar.

## Build from source

On AlmaLinux 10, enable CRB (TagLib's headers live there) and install the toolchain:

```bash
sudo dnf install dnf-plugins-core
sudo dnf config-manager --set-enabled crb
sudo dnf install gcc-c++ make cmake pkgconf-pkg-config \
  qt6-qtbase-devel gstreamer1-devel gstreamer1-plugins-base-devel \
  gstreamer1-plugins-base gstreamer1-plugins-good taglib-devel
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
QT_QPA_PLATFORM=offscreen ctest --test-dir build --output-on-failure
sudo cmake --install build
```

Runtime packages for playback are `qt6-qtbase`, `qt6-qtbase-gui`, `gstreamer1`, `gstreamer1-plugins-base`, and `gstreamer1-plugins-good`. `udisks2` is used by **Eject**.

A local build on another distribution needs the same libraries (Qt 6.4 or newer, GStreamer 1, TagLib 1.13). The unit tests do not need a display or a sound device.

## RPM build and install

Releases are AlmaLinux 10 RPMs, using the same layout as the GnuCOBOL packages in `azwieg103/gnucobol`: the spec is in `packaging/`, `scripts/build-rpm.sh` drives `rpmbuild`, and `.github/workflows/build-rpm.yml` builds in an `almalinux:10` container. The release field is `ZWIEGNET.N.el10`. A local build uses `ZWIEGNET.1.el10`. The workflow reads published GitHub releases and picks the next `N` for that version. There is no separate upstream snapshot; this repository is the source.

```bash
sudo dnf install gcc-c++ make cmake pkgconf-pkg-config rpm-build \
  qt6-qtbase-devel gstreamer1-devel gstreamer1-plugins-base-devel \
  taglib-devel desktop-file-utils
# taglib-devel is in CRB:
sudo dnf config-manager --set-enabled crb
bash scripts/build-rpm.sh
sudo dnf install dist/lmp-[0-9]*.x86_64.rpm
```

The binary RPM is named:

```text
lmp-<version>-ZWIEGNET.<N>.el10.x86_64.rpm
```

See `VERSION` for the current source version and GitHub Releases for published packages. A new version starts again at `ZWIEGNET.1.el10`; further rebuilds of the same version become `ZWIEGNET.2.el10` and so on, the same way GnuCOBOL's rebuild counter resets when the upstream version changes. The script copies the binary RPM, the source RPM, and any debuginfo packages into `dist/`. After `main` builds and the tests inside the RPM `%check` pass, the workflow publishes only the binary RPM and the source RPM as a GitHub release. Debuginfo and debugsource packages are not attached. Packages are built on AlmaLinux 10 x86_64 for the Enterprise Linux 10 family (AlmaLinux, RHEL, Oracle Linux, Rocky, CentOS Stream). They are not rebuilt on each of those distributions.

The installed files are `/usr/bin/lmp`, `/usr/share/man/man1/lmp.1`, a desktop entry, and a scalable icon.

## Tests

`ctest` runs `lmp-tests`. Coverage is concentrated on sync:

- file-name sanitizing, reserved DOS names, and the `Music/<Album Artist>/<Album>/<NN Title>.ext` layout
- collisions, including a name already occupied by a file LMP does not manage
- WPL text, XML escaping, and UTF-16 M3U import
- first sync, a second sync that copies nothing, a changed source that is copied again, and removal of files that left the sync set
- a deleted on-device file that is copied back
- an unmanaged file that survives a sync which removes everything LMP owns
- a `..` path and a symlink that must not delete anything outside the device
- reserved space, playlist priority, and shuffle fill
- a foreign partnership id that is refused until it is adopted
- a tag change that moves the file to a new album folder and deletes the old one
- SQLite playlists and device settings, WAV tag reading, and `lsblk` / mount parsing
- spectrum levels mapped from decibels onto the Now Playing bars
- removing a library track, playlist row, or watched folder leaves the source file in place
- a folder sync that copies new files on the next sync and still obeys the vehicle track cap
- a scan that leaves source bytes and timestamps alone, and album info that fills only a missing year and a missing cover

## Usage notes

- **File** adds folders, files, and playlists, and imports or exports `.wpl` and `.m3u` / `.m3u8`.
- **Play** is play/pause, stop, next, previous, shuffle, and repeat.
- **Tools → Options** edits watched folders and whether they are rescanned at startup. Folders are also watched while the application is open.
- **Tools → Set up sync** shows the recovery reserve and sets the device name, shuffle, automatic sync, and playlist priority.
- The manual page is `man lmp`.
