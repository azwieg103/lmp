# USB diagnostics in 1.2.34

Device discovery listens to UDisks2 events and polls every 30 seconds. DISCOVERY reports cumulative requests, cache hits, subprocess attempts and milliseconds. Sync checks the live Linux mount ID independently. A remount requires a new selection. Validation uses openat2 on EL10. It checks destination presence and records output sizes for new copies, including conversions. Older converted files have no recorded output length. It cannot detect arbitrary same-length corruption.

The RPM enables lmp-log.socket. The log writer uses kernel credentials and root-only directories. Administrators can inspect /var/log/lmp/main.log and /var/log/lmp/users/USERNAME.log. Legacy UID logs remain in place. If the socket is unavailable or full, messages go to stderr. Check systemctl status lmp-log.socket and journalctl -u lmp-log.service. Logrotate checks daily and at 50 MiB whenever invoked. Rotations use rename and delayed gzip. The writer reopens on each message. Run logrotate more frequently for tighter size control.

The Sync pane's Sync Log view reads the current user's log when it is readable, plus LMP's own user-writable log, and hides DISCOVERY heartbeat lines so SYNC results and errors stay visible. DRM-encrypted WMA/ASF files are reported as a single track error instead of a GStreamer traceback.

## Physical checks

With SELinux enforcing, check ls -lZ /var/log/lmp and ausearch -m AVC -ts recent after launching as two desktop users. Check discovery counters over an idle minute and reconnect the same stick. Time a full-library repeat and a small incremental sync. Cancel during validation and conversion, then restart and verify journal recovery, playlists, artwork and playback order. Use expendable media for removal tests. Substitute a different volume at the same mount point and verify no files were written to it. Hold a terminal open on the drive, reject the force prompt, then close it and retry normal eject. Confirm every partition is unmounted before unplugging.
