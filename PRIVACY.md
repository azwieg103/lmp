# Linux Media Player privacy policy

Linux Media Player (LMP) is a desktop app that runs on your own computer. It has no telemetry, analytics, ads, or accounts of its own. The maintainer (ZWIEGNET) never receives your data, because LMP has no servers.

## Google sign-in (optional)

If you choose **Sign in with Google**, LMP uses Google OAuth to request only these permissions:

- `openid` and `email`, to show which account is signed in.
- `https://www.googleapis.com/auth/youtube.readonly`, to read the YouTube playlists you choose and copy them into this library.

Sync is one way, from YouTube into LMP. LMP does not create, edit, or delete anything on YouTube, and it does not search YouTube for your local songs. A copied playlist is a list of YouTube links (title, channel, duration, thumbnail, and video ID). Playing one of those links uses the official YouTube player inside the window. The video is not downloaded.

Your Google data goes directly between your computer and Google's APIs. LMP never sends it to anyone else. The refresh token is stored in your system keyring (KWallet or GNOME Keyring). Sign out in Options, then Google Account, removes it. You can also revoke access at any time at https://myaccount.google.com/permissions.

A saved sign-in from an older release, which could change YouTube playlists or open Google Photos, is dropped. LMP asks you to sign in once so the new read-only permission is the only one stored.

LMP's use of information received from Google APIs adheres to the [Google API Services User Data Policy](https://developers.google.com/terms/api-services-user-data-policy), including the Limited Use requirements.

## Other network lookups

To fill in tags and cover art, LMP may query MusicBrainz, AcoustID, the Cover Art Archive, and Wikipedia with track metadata or audio fingerprints. Everything else (your library, playlists, and settings) stays on your computer.

## Contact

Questions: open an issue at https://github.com/azwieg103/lmp/issues or visit https://zwiegnet.com.
