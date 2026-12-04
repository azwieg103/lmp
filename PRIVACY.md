# Linux Media Player privacy policy

Linux Media Player (LMP) is a desktop app that runs on your own computer. It has no telemetry, analytics, ads, or accounts of its own. The maintainer (ZWIEGNET) never receives your data, because LMP has no servers.

## Google sign-in (optional)

If you choose **Sign in with Google**, LMP uses Google OAuth to request only these permissions:

- `openid` and `email`, to show which account is signed in.
- `https://www.googleapis.com/auth/youtube`, to read your YouTube playlists and add or remove playlist items, so they stay in sync with your local playlists.
- `https://www.googleapis.com/auth/photospicker.mediaitems.readonly`, to show photos and videos you pick in the Google Photos Picker.

Your Google data goes directly between your computer and Google's APIs. LMP never sends it to anyone else. Photos and videos are streamed on demand. LMP does not download or copy them. The refresh token is stored in your system keyring (KWallet or GNOME Keyring). Sign out in Options, then Google Account, removes it. You can also revoke access at any time at https://myaccount.google.com/permissions.

LMP's use of information received from Google APIs adheres to the [Google API Services User Data Policy](https://developers.google.com/terms/api-services-user-data-policy), including the Limited Use requirements.

## Other network lookups

To fill in tags and cover art, LMP may query MusicBrainz, AcoustID, the Cover Art Archive, and Wikipedia with track metadata or audio fingerprints. Everything else (your library, playlists, and settings) stays on your computer.

## Contact

Questions: open an issue at https://github.com/azwieg103/lmp/issues or visit https://zwiegnet.com.
