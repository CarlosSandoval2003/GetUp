# OBS Studio reference inventory (generated)

Source: `third_party/obs-studio` (pinned tag in docs/progress.md). Regenerate with `python -I scripts/obs-inventory.py`.
Functional inventory only: names of features and controls, not OBS visuals, icons or strings to ship.

## 1. Main menu bar


**File**
- Show Recordings
- Remux Recordings
- Settings
- Show Settings Folder
- Show Profile Folder
- Exit

**Help**
- **Log Files**
  - Show Log Files
  - Upload Current Log File
  - Upload Previous Log File
  - View Current Log
- **Crash Reports**
  - Show Crash Reports
  - Upload Previous Crash Report
- Help Portal
- Visit Website
- Join Discord Server
- (menu: menuLogFiles)
- (menu: menuCrashLogs)
- Check File Integrity
- Check For Updates
- Restart in Safe Mode
- Review App Permissions...
- What's New
- Release Notes
- About

**Edit**
- **Transform**
  - Edit Transform `Ctrl+E`
  - Copy Transform `Ctrl+Shift+C`
  - Paste Transform `Ctrl+Shift+V`
  - Reset Transform `Ctrl+R`
  - Rotate 90 degrees CW
  - Rotate 90 degrees CCW
  - Rotate 180 degrees
  - Flip Horizontal
  - Flip Vertical
  - Fit to screen `Ctrl+F`
  - Stretch to screen `Ctrl+S`
  - Center to screen `Ctrl+D`
  - Center Vertically
  - Center Horizontally
- **Order**
  - Move Up `Ctrl+Up`
  - Move Down `Ctrl+Down`
  - Move to Top `Ctrl+Home`
  - Move to Bottom `Ctrl+End`
- **Preview Scaling**
  - Scale to Window
  - Canvas (%1x%2)
  - Output (%1x%2)
  - Zoom In
  - Zoom Out
  - Reset Zoom
- Undo
- Redo
- Copy `Ctrl+C`
- Paste (Reference) `Ctrl+V`
- Paste (Duplicate)
- Copy Filters
- Paste Filters
- (menu: transformMenu)
- (menu: orderMenu)
- (menu: scalingMenu)
- Lock Preview
- Advanced Audio Properties

**Profile**
- New...
- Duplicate...
- Rename...
- Remove
- Import...
- Export...

**Scene Collection**
- New...
- Duplicate...
- Rename...
- Remove
- Import...
- Export...
- Check for Missing Files
- Reset Base Resolution

**View**
- **Scene List Mode**
  - List
  - Grid
- **Open Multiview**
- Reset UI
- Fullscreen Interface `F11`
- (menu: sceneListModeMenu)
- Dock Toolbars
- Source Toolbar
- Source Icons
- Status Bar
- Stats
- (menu: multiviewProjectorMenu)
- Always On Top

**Tools**
- Auto-Configuration Wizard
- Idian Playground
- Plugin Manager

**Docks**
- Lock Docks
- Full-Height Docks
- Reset Docks

## 2. Docks and main-window panels

- (code dock) `BrowserDock.cpp`
- (code dock) `OBSDock.cpp`
- (code dock) `YouTubeAppDock.cpp`
- (code dock) `YouTubeChatDock.cpp`
- source toolbar: `ApplicationAudioCaptureToolbar`
- source toolbar: `AudioCaptureToolbar`
- source toolbar: `BrowserToolbar`
- source toolbar: `ColorSourceToolbar`
- source toolbar: `ComboSelectToolbar`
- source toolbar: `DeviceCaptureToolbar`
- source toolbar: `DisplayCaptureToolbar`
- source toolbar: `GameCaptureToolbar`
- source toolbar: `ImageSourceToolbar`
- source toolbar: `SourceToolbar`
- source toolbar: `TextSourceToolbar`
- source toolbar: `WindowCaptureToolbar`

## 3. Settings dialog (every page, group and control)


#### General (`generalPage`)
- **General**
  - [combobox] Language
  - [check] Open stats dialog on startup
  - [check] Hide OBS windows from screen capture
- **Updates**
  - [check] Automatically check for updates on startup
- **Output**
  - [check] Show confirmation dialog when starting streams
  - [check] Show confirmation dialog when stopping streams
  - [check] Show confirmation dialog when stopping recording
  - [check] Automatically record when streaming
  - [check] Keep recording when stream stops
  - [check] Automatically start replay buffer when streaming
  - [check] Keep replay buffer active when stream stops
- **Source Alignment Snapping**
  - [check] Enable
  - [check] Snap Sources to edge of screen
  - [check] Snap Sources to horizontal and vertical center
  - [check] Snap Sources to other sources
- **Projectors**
  - [check] Hide cursor over projectors
  - [check] Make projectors always on top
  - [check] Save projectors on exit
  - [check] Limit one fullscreen projector per screen
- **System Tray**
  - [check] Enable
  - [check] Minimize to system tray when started
  - [check] Always minimize to system tray instead of task bar
- **Preview**
  - [check] Overflow always visible
  - [check] Show overflow even when source is invisible
  - [check] Draw safe areas (EBU R 95)
  - [check] Show pixel alignment guides
  - [check] Hide overflow
- **Importers**
  - [check] Search known locations for scene collections when importing
- **Studio Mode**
  - [check] Transition to scene when double-clicked
  - [check] Enable portrait/vertical layout
  - [check] Show preview/program labels
- **Multiview**
  - [check] Click to switch between scenes
  - [check] Show scene names
  - [check] Draw safe areas (EBU R 95)
  - [combobox] Multiview Layout

#### Appearance (`appearancePage`)
- **Appearance**
  - [combobox] Theme
  - [combobox] Style
  - [button] Classic
  - [button] Compact
  - [button] Normal
  - [button] Comfortable

#### Stream (`streamPage`)
- [combobox] Service
- **Destination**
  - [button] Connect Account (recommended)
  - [button] Use Stream Key
- **Destination**
  - [lineedit] Custom Server
  - [lineedit] Stream Key
  - [button] Show
  - [button] Connect Account (recommended)
  - [button] Disconnect Account
  - [button] Use Stream Key (advanced)
  - [check] Use authentication
  - [lineedit] Username
  - [lineedit] Password
  - [button] Show
- **Multitrack Video**
  - [check] Enable %1
  - [check] Auto
  - [check] Auto
  - [check] Enable stream dump to FLV (uses simple recording file settings)
  - [check] Enable Config Override
- **Simulcast**
- **Advanced Options**
  - [combobox] Twitch Chat Add-Ons
  - [check] Enable Bandwidth Test Mode
  - [check] Ignore streaming service setting recommendations

#### Output (`outputPage`)
- [combobox] Output Mode
- **Streaming**
  - [combobox] Audio Bitrate
  - [combobox] Encoder Preset
  - [check] Enable Custom Encoder Settings (Advanced)
  - [lineedit] Custom Encoder Settings
  - [combobox] Audio Encoder
- **Recording**
  - [lineedit] Recording Path
  - [button] Browse
  - [check] Generate File Name without Space
  - [combobox] Recording Quality
  - [combobox] Recording Format
  - [combobox] Video Encoder
  - [combobox] Audio Encoder
  - [check] 1
  - [check] 2
  - [check] 3
  - [check] 4
  - [check] 5
  - [check] 6
  - [radio] 1
  - [radio] 2
  - [radio] 3
  - [radio] 4
  - [radio] 5
  - [radio] 6
  - [lineedit] Custom Muxer Settings
- **Replay Buffer**
- **Streaming Settings**
  - [radio] 1
  - [radio] 2
  - [radio] 3
  - [radio] 4
  - [radio] 5
  - [radio] 6
  - [check] 1
  - [check] 2
  - [check] 3
  - [check] 4
  - [check] 5
  - [check] 6
- **Encoder Settings**
- [combobox] Type
- **Recording Settings**
  - [button] Browse
  - [check] Generate File Name without Space
  - [check] 1
  - [check] 2
  - [check] 3
  - [check] 4
  - [check] 5
  - [check] 6
  - [radio] 1
  - [radio] 2
  - [radio] 3
  - [radio] 4
  - [radio] 5
  - [radio] 6
  - [check] Automatic File Splitting
- **Encoder Settings**
- **FFmpeg Settings**
  - [button] Browse
  - [check] Generate File Name without Space
  - [check] Rescale Output
  - [check] Show all codecs (even if potentially incompatible)
  - [check] 1
  - [check] 2
  - [check] 3
  - [check] 4
  - [check] 5
  - [check] 6
- **Track 1**
  - [combobox] Audio Bitrate
  - [lineedit] Name
- **Track 2**
  - [combobox] Audio Bitrate
  - [lineedit] Name
- **Track 3**
  - [combobox] Audio Bitrate
  - [lineedit] Name
- **Track 4**
  - [combobox] Audio Bitrate
  - [lineedit] Name
- **Track 5**
  - [combobox] Audio Bitrate
  - [lineedit] Name
- **Track 6**
  - [combobox] Audio Bitrate
  - [lineedit] Name
- [check] Enable Replay Buffer

#### Audio (`audioPage`)
- **General**
  - [combobox] Sample Rate
  - [combobox] Channels
- **Global Audio Devices**
  - [combobox] Desktop Audio
  - [combobox] Desktop Audio 2
  - [combobox] Mic/Auxiliary Audio
  - [combobox] Mic/Auxiliary Audio 2
  - [combobox] Mic/Auxiliary Audio 3
  - [combobox] Mic/Auxiliary Audio 4
- **Meters**
  - [combobox] Decay Rate
  - [combobox] Peak Meter Type
- **Advanced**
  - [combobox] Monitoring Device
  - [check] Disable Windows audio ducking
  - [check] Low Latency Audio Buffering Mode (For Decklink/NDI outputs)
- **Hotkeys**

#### Video (`videoPage`)
- **General**
  - [combobox] Base (Canvas) Resolution
  - [combobox] Output (Scaled) Resolution
  - [combobox] Downscale Filter

#### Hotkeys (`hotkeyPage`)

#### Accessibility (`accessPage`)
- **Use Different Colors**
  - [combobox] Color Preset
  - [button] Select color
  - [button] Select color
  - [button] Select color
  - [button] Select color
  - [button] Select color
  - [button] Select color
  - [button] Select color
  - [button] Select color
  - [button] Select color

#### Advanced (`advancedPage`)
- **General**
  - [combobox] Process Priority
  - [check] Show active outputs warning on exit
- **Video**
  - [combobox] Renderer
  - [combobox] Video Adapter
  - [combobox] Color Format
  - [combobox] Color Space
  - [combobox] Color Range
  - [check] Disable macOS V-Sync
  - [check] Reset macOS V-Sync on Exit
- **Recording**
  - [lineedit] Filename Formatting
  - [check] Overwrite if file exists
  - [lineedit] Replay Buffer Filename Prefix
  - [lineedit] Suffix
  - [check] Automatically remux to %1
- **Stream Delay**
  - [check] Preserve cutoff point (increase delay) when reconnecting
  - [check] Enable
- **Automatically Reconnect**
  - [check] Enable
- **Network**
  - [combobox] IP Family
  - [combobox] Bind to IP
  - [check] Enable network optimizations
  - [check] Enable TCP pacing
  - [check] Dynamically change bitrate to manage congestion (Beta)
- **Sources**
  - [check] Enable Browser Source Hardware Acceleration
- **Hotkeys**

## 4. Engine registrations (libobs + plugins)


**Sources, filters, transitions (`obs_source_info`)** - 70
- `decklink`: `decklink-input`
- `image-source`: `color_source`, `image_source`, `slideshow`
- `libobs`: `audio_line`, `group`, `scene`
- `linux-alsa`: `alsa_input_capture`
- `linux-capture`: `xcomposite_input`, `xshm_input`, `xshm_input_v2`
- `linux-jack`: `jack_output_capture`
- `linux-pipewire`: `pipewire-camera-source`, `pipewire-desktop-capture-source`, `pipewire-screen-capture-source`, `pipewire-window-capture-source`
- `linux-pulseaudio`: `pulse_input_capture`, `pulse_output_capture`
- `linux-v4l2`: `v4l2_input`
- `mac-capture`: `coreaudio_input_capture`, `coreaudio_output_capture`
- `nv-filters`: `nv_background_blur_filter`, `nv_blur_filter`, `nv_greenscreen_filter`, `nvidia_audiofx_filter`
- `obs-browser`: `browser_source`
- `obs-ffmpeg`: `ffmpeg_source`
- `obs-filters`: `async_delay_filter`, `basic_eq_filter`, `chroma_key_filter`, `clut_filter`, `color_filter`, `color_key_filter`, `compressor_filter`, `crop_filter`, `expander_filter`, `gain_filter`, `gpu_delay`, `hdr_tonemap_filter`, `invert_polarity_filter`, `limiter_filter`, `luma_key_filter`, `mask_filter`, `noise_gate_filter`, `noise_suppress_filter`, `scale_filter`, `scroll_filter`, `sdr_on_hdr_filter`, `sharpness_filter`, `upward_compressor_filter`
- `obs-text`: `text_gdiplus`
- `obs-transitions`: `cut_transition`, `fade_to_color_transition`, `fade_transition`, `obs_stinger_transition`, `slide_transition`, `swipe_transition`, `wipe_transition`
- `obs-vst`: `vst_filter`
- `oss-audio`: `oss_input_capture`
- `sndio`: `sndio_output_capture`
- `text-freetype2`: `text_ft2_source`
- `vlc-video`: `vlc_source`
- `win-capture`: `game_capture`, `monitor_capture`, `window_capture`
- `win-dshow`: `dshow_input`
- `win-wasapi`: `wasapi_input_capture`, `wasapi_output_capture`, `wasapi_process_output_capture`

**Encoders** - 45
- `coreaudio-encoder`: `CoreAudio_AAC`
- `obs-ffmpeg`: `av1_ffmpeg_vaapi`, `av1_ffmpeg_vaapi_tex`, `av1_texture_amf`, `ffmpeg_aac`, `ffmpeg_alac`, `ffmpeg_aom_av1`, `ffmpeg_flac`, `ffmpeg_hevc_nvenc`, `ffmpeg_nvenc`, `ffmpeg_openh264`, `ffmpeg_opus`, `ffmpeg_pcm_f32le`, `ffmpeg_pcm_s16le`, `ffmpeg_pcm_s24le`, `ffmpeg_svt_av1`, `ffmpeg_vaapi`, `ffmpeg_vaapi_tex`, `h264_texture_amf`, `h265_texture_amf`, `hevc_ffmpeg_vaapi`, `hevc_ffmpeg_vaapi_tex`
- `obs-libfdk`: `libfdk_aac`
- `obs-nvenc`: `jim_av1_nvenc`, `jim_hevc_nvenc`, `jim_nvenc`, `obs_nvenc_av1_cuda`, `obs_nvenc_av1_soft`, `obs_nvenc_av1_tex`, `obs_nvenc_h264_cuda`, `obs_nvenc_h264_soft`, `obs_nvenc_h264_tex`, `obs_nvenc_hevc_cuda`, `obs_nvenc_hevc_soft`, `obs_nvenc_hevc_tex`
- `obs-qsv11`: `obs_qsv11`, `obs_qsv11_av1`, `obs_qsv11_av1_soft`, `obs_qsv11_hevc`, `obs_qsv11_hevc_soft`, `obs_qsv11_soft`, `obs_qsv11_soft_v2`, `obs_qsv11_v2`
- `obs-x264`: `obs_x264`
- `win-dshow`: `dshow_c985_h264`

**Outputs** - 13
- `decklink`: `decklink_output`
- `obs-ffmpeg`: `ffmpeg_hls_muxer`, `ffmpeg_mpegts_muxer`, `ffmpeg_muxer`, `ffmpeg_output`, `replay_buffer`
- `obs-outputs`: `flv_output`, `mov_output`, `mp4_output`, `null_output`, `rtmp_output`
- `obs-webrtc`: `whip_output`
- `win-dshow`: `virtualcam_output`

**Services (protocols)** - 3
- `obs-webrtc`: `whip_custom`
- `rtmp-services`: `rtmp_common`, `rtmp_custom`

**Streaming service presets (`services.json`)** - 76
Amazon IVS, AngelThump, Aparat, Bilibili Live - RTMP | 哔哩哔哩直播 - RTMP, Bitmovin, Bongacams, Boomstream, BoxCast, Breakers.TV, CAM4, CHZZK, CamSoda, Castr.io, Chaturbate, Dacast, Dolby OptiView Real-time, Enchant.events, EventLive.pro, Eventials, Facebook Live, GoodGame.ru, IRLToolkit, Jio Games, Joystick.TV, KakaoTV, Konduit.live, Kuaishou Live, Lahzenegar - StreamG | لحظه‌نگار - استریمجی, Lightcast.com, Livepeer Studio, Livepush, Lovecast, Luzento.com - RTMP, MasterStream.iR | مستراستریم | ری استریم و استریم همزمان, Mixcloud, Mux, MyFreeCams, MyLive, NFHS Network, Nimo TV, OnlyFans.com, PandaTV | 팬더티비, PhoneLiveStreaming, Picarto, Piczel.tv, PolyStreamer.com, Restream.io, SHOWROOM, SOOP, SermonAudio Cloud, SharePlay.tv, Spoon, Steam, Streamway, Stripchat, Switchboard Live, Sympla, Trovo, Twitch, Twitter, Uscreen, VRCDN - Live, Vaughn Live / iNSTAGIB, Vault - by CommanderRoot, Viloud, Vimeo, Vindral, Whowatch (ふわっち), WpStream, XLoveCam.com, YouTube - HLS, YouTube - RTMPS, api.video, nanoStream Cloud / bintu, niconico (ニコニコ生放送), sheeta

## 5. Hotkeys registered by name

`MediaSource.Play`, `MediaSource.Restart`, `MediaSource.Stop`, `OBSBasic.SelectScene`, `ObsBrowser.Refresh`, `ReplayBuffer`, `SlideShow.NextSlide`, `SlideShow.PlayPause`, `SlideShow.PreviousSlide`, `SlideShow.Restart`, `SlideShow.Stop`, `VLCSource.PlayPause`, `VLCSource.PlaylistNext`, `VLCSource.PlaylistPrev`, `VLCSource.Restart`, `VLCSource.Stop`, `libobs.monitor-on`, `libobs.mute`, `libobs.push-to-mute`, `libobs.push-to-talk`

## 6. Dialogs and windows (frontend forms)

- `AutoConfigFinishPage`
- `AutoConfigStartPage`
- `AutoConfigStreamPage`
- `AutoConfigTestPage`
- `AutoConfigVideoPage`
- `ColorSelect` - Form
- `LogUploadDialog` - OBS Studio Log File Upload
- `OBSAbout` - About
- `OBSAdvAudio` - Advanced Audio Properties
- `OBSBasic` - .MainWindow
- `OBSBasicControls`
- `OBSBasicFilters` - Filters
- `OBSBasicInteraction` - Dialog
- `OBSBasicProperties` - Properties
- `OBSBasicSettings` - Settings
- `OBSBasicSourceSelect` - Add Source
- `OBSBasicTransform` - Scene Item Transform
- `OBSBasicVCamConfig` - Virtual Camera
- `OBSExtraBrowsers` - Custom Browser Docks
- `OBSIdianPlayground` - Idian Playground
- `OBSImporter` - Import Scene Collection
- `OBSLogViewer` - Log Viewer
- `OBSMissingFiles` - Missing Files
- `OBSPermissions` - Review App Permissions
- `OBSRemux` - Remux Recordings
- `OBSUpdate` - New update available
- `OBSYoutubeActions` - YouTube Broadcast Setup - Channel: %1
- `PluginManagerWindow` - Plugin Manager
- `StatusBarWidget` - Form

## 7. Frontend tools and plugins (non-engine features)

- `aja`
- `aja-output-ui`
- `coreaudio-encoder`
- `decklink`
- `decklink-captions`
- `decklink-output-ui`
- `frontend-tools`
- `image-source`
- `linux-alsa`
- `linux-capture`
- `linux-jack`
- `linux-pipewire`
- `linux-pulseaudio`
- `linux-v4l2`
- `mac-avcapture`
- `mac-capture`
- `mac-syphon`
- `mac-videotoolbox`
- `mac-virtualcam`
- `nv-filters`
- `obs-browser`
- `obs-ffmpeg`
- `obs-filters`
- `obs-libfdk`
- `obs-nvenc`
- `obs-outputs`
- `obs-qsv11`
- `obs-text`
- `obs-transitions`
- `obs-vst`
- `obs-webrtc`
- `obs-websocket`
- `obs-x264`
- `oss-audio`
- `rtmp-services`
- `sndio`
- `text-freetype2`
- `vlc-video`
- `win-capture`
- `win-dshow`
- `win-wasapi`

Frontend-tools sub-features: scripts (Lua/Python), auto scene switcher, output timer, captions.

## 8. Locale groups (feature surface by string family)

- `Basic.Settings` (377 strings)
- `Basic.MainMenu` (89 strings)
- `YouTube.Actions` (63 strings)
- `Basic.AutoConfig` (59 strings)
- `Basic.Main` (59 strings)
- `Basic.TransformWindow` (40 strings)
- `FilenameFormatting.TT` (28 strings)
- `Basic.AudioMixer` (24 strings)
- `Basic.Stats` (21 strings)
- `EncoderMissing.NVENC` (18 strings)
- `Basic.AdvAudio` (17 strings)
- `Basic.PropertiesWindow` (15 strings)
- `Basic.SourceSelect` (13 strings)
- `Undo.Transform` (11 strings)
- `Basic.StatusBar` (11 strings)
- `MacPermissions.Item` (10 strings)
- `PluginManager.Section` (10 strings)
- `Output.ConnectFail` (7 strings)
- `Basic.Filters` (7 strings)
- `ContextBar.MediaControls` (7 strings)
- `Basic.PropertiesView` (6 strings)
- `Basic.VCam` (6 strings)
- `Projector.Open` (5 strings)
- `BandwidthTest.Region` (5 strings)
- `YouTube.Auth` (5 strings)
- `YouTube.Errors` (5 strings)
- `PluginManager.Status` (5 strings)
- `Projector.Title` (4 strings)
- `Output.RecordError` (4 strings)
- `LogUploadDialog.Labels` (4 strings)
- `LogUploadDialog.Buttons` (4 strings)
- `MultitrackVideo.IncompatibleSettings` (4 strings)
- `PluginFailure.Dialog` (3 strings)
- `Auth.LoadingChannel` (3 strings)
- `Undo.Filters` (3 strings)
- `Undo.Volume` (3 strings)
- `Output.StreamEncodeError` (3 strings)
- `Basic.SystemTray` (3 strings)
- `CrashHandling.Labels` (2 strings)
- `CrashHandling.Buttons` (2 strings)
