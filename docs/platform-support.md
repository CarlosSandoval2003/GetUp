# Platform support

What GetUp does with each platform, what the platform itself publishes, and what has really been tried. Read on **2026-12-24**.
Read the pages again before changing a figure or a text: `src/domain/Platforms.cpp` has the figures, `StreamPanel.qml` the texts.

## Status

| Destination | Status | What is proven | What is not |
|---|---|---|---|
| Twitch | Locally proven transport, live platform unverified | The stream reaches a local server and decodes. Every server GetUp lists accepts the TLS connection, with its certificate checked against the roots of this Windows (handshake only, no key sent) | That Twitch takes a stream of GetUp. Its test mode against the real service |
| YouTube | Locally proven transport, live platform unverified | The same, for its two RTMPS servers | That YouTube takes a stream of GetUp, preview and Go live |
| TikTok | Locally proven transport, live platform unverified. Whether the owner's account has RTMP access is unknown | The same media path, with a typed address and key | Everything on the real service |
| Custom RTMP(S) | Verified with MediaMTX and ffmpeg on this computer | RTMP and RTMPS, wrong key, untrusted, expired and wrong-host certificates, dropped and slow connections | Other servers |

No real key has been used and nothing has been sent to a public platform. That needs the owner: their account and key typed in GetUp, and
their permission for each session (PLAN P06-05).

## Direct connection

GetUp connects from the computer to the server of the platform. There is no service in between, paid or not, and no account of GetUp. What it
needs is upload: each destination gets a full stream. Settings, Stream adds them up against the speed that the user enters.

## Twitch

- Key: <https://dashboard.twitch.tv/settings/stream>. Address and key are joined as `rtmp://<server>/app/<key>` ([video broadcast](https://dev.twitch.tv/docs/video-broadcast/)).
- Test: `?bandwidthtest=true` after the key. Twitch says that it turns live viewing off and that [Twitch Inspector](https://inspector.twitch.tv/) shows the result. OBS adds the same text. GetUp repeats what Twitch says; it cannot check it.
- Encryption: the [list of servers](https://dev.twitch.tv/docs/video-broadcast/reference/ingest) has an `rtmps://` address for each one, always the same as the plain one (14 of 14). The OBS module lists only the plain ones. GetUp uses the encrypted ones and never goes back to plain by itself. The way around, if a network breaks TLS, is a custom server with the `rtmp://` address, which shows a warning.
- Figures ([guidelines](https://help.twitch.tv/s/article/broadcasting-guidelines)): H.264, CBR, a keyframe every 2 s; 1080p60 6000 kbps, 1080p30 4500, 720p60 4500, 720p30 3000; AAC sound, 160 kbps at most.
- Streaming elsewhere at the same time ([FAQ](https://help.twitch.tv/s/article/simulcasting-guidelines)): allowed without an exclusivity agreement, if viewers on Twitch do not get a worse picture and are not sent to the other stream. Tools that join the chats are fine for personal use.

## YouTube

- Key: Live Control Room, <https://www.youtube.com/live_dashboard>, which leads to YouTube Studio. The first time, live streaming can take up to 24 hours to be turned on.
- Sending is not being live: YouTube shows a preview and the user presses Go live. With Auto-start on, it goes live when the stream arrives. A stream starts as public for adults and private from 13 to 17 ([settings](https://support.google.com/youtube/answer/9854503)).
- Figures ([encoder settings](https://support.google.com/youtube/answer/2853702)), H.264, least and recommended Mbps: 2160p60 14 / 50, 2160p30 11 / 42, 1440p60 8 / 34, 1440p30 7 / 21, 1080p60 6 / 17, 1080p30 5 / 14, 720p 3 / 8, 480p and 360p 0.4 / 4. AV1 and H.265 have lower ones. CBR, a keyframe every 2 s and never more than 4, AAC at 128 kbps.
- The same 6000 kbps for Twitch and YouTube is the least that YouTube asks for at 1080p60. More for YouTube alone runs into the rule of Twitch above, so GetUp does not offer it while both are ticked.

## TikTok

- The only official page found on streaming from other programs is [Go LIVE with OBS](https://livecenter.tiktok.com/activity/obs_onboarding): check that the account can go LIVE, copy the server address and the key, and set the title, cover, topic and permissions there. Its button is labelled "Available to verified users only".
- It does not say how long a key lasts, nor which size, bitrate or frame rate it takes. GetUp says so and gives no figure.
- GetUp shows these states: needs RTMP access (no address), needs a stream key, needs a new key (TikTok refused it), could not connect (try later), and sending. Only TikTok knows if an account has access.
- No login, scraping or unofficial API.
- Each destination gets the horizontal picture (the size of Settings, Video) or the vertical one (1080x1920), whichever it is set to. What the platforms do with each shape is theirs, and was not tried on a real account.

## Keys with unusual characters

The RTMP library of OBS decodes `%XX` in a key (`%2B` is sent as `+`) and leaves the rest as it is. GetUp keeps that on purpose: platforms give
their keys to be pasted into OBS. The address is sent as it was typed. `verify-stream.py --scenario server` checks both.
