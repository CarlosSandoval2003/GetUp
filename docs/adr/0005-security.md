# ADR-0005: What GetUp trusts, and what it leaves alone

Status: accepted (P10-03)
Date: 2026-12-25

## Context
PLAN.md 9.2 has the threats: a planted DLL, a leaked key, a server that pretends to be another one, a broadcast that nobody asked for, network traffic that nobody was told about, and broken files. This is what was measured on the real program, and what was decided.

## Decisions
1. **GetUp connects to nobody by itself.** Two modules of OBS asked `obsproject.com` for newer lists at every start (seen in the TCP table of Windows). OBS is built with `-DENABLE_SERVICE_UPDATES=OFF -DCOMPAT_URL=`, options of its own CMake files, so there is no patch. The lists are the ones of each version of GetUp. The log has one line that says that the update of `win-capture` failed: it is an address without a host, and nothing leaves the computer. `verify-package.py` starts the program and fails if it connects to anyone; against the package of before, it does.
2. **Libraries come from GetUp's folder, from Windows and from Qt,** never from `PATH` or the current folder (`SetDefaultDllDirectories`, as the window of OBS does).
3. **A crash report goes without the memory** (`WER_FAULT_REPORTING_FLAG_NOHEAP`). Windows sends them to Microsoft if the user lets it, and the stream keys are in the memory. GetUp writes no dumps and sends nothing.
4. **The secret filter of the log is written by hand.** `std::regex` threw an exception with a word of 4000 letters, in a thread of the engine, which ends the program. The new one also takes the token after `Bearer`, and passwords with an `@` inside.
5. **Only the Go live button starts a stream.** No shortcut, schedule or start-up does. The options of the self-test that stream take only `127.0.0.1`.
6. **What others compiled is recorded** in `runtime-manifest.json` with a hash, and `verify-package.py` compares it. Also that every program and library has ASLR and DEP.
7. **The address of a network camera with a password** stays in the scene file, because the source reads it from there. GetUp says so when it is typed.
8. **Mbed TLS 3.6.8 and SRT 1.5.7 take the place of the ones of `obs-deps`,** because the newest bundle still has the old ones. `cmake/deps` builds them from the official sources, which it checks by their SHA-256, with the options of `obs-deps`, and installs them over the ones of the bundle before OBS is built. They must not be in a folder of their own: OBS then takes the headers of the old Mbed TLS and the library of the new one, which it did on the first try, without a warning. OBS had gone back from SRT 1.5.4 to 1.5.2 because media sources stopped working, so the test `stream_srt` plays one. When a new bundle brings these versions or later ones, `cmake/deps` goes.

## Known flaws in what GetUp carries, looked up on 2026-12-25
| Part | State | Does it reach GetUp? |
|---|---|---|
| Mbed TLS 3.6.4 (streams with RTMPS) | CVE-2026-115490 and CVE-2026-49300, high; corrected in 3.6.8 | **It did; now 3.6.8 (decision 8).** Somebody in the middle of the network could pretend to be the platform and see the stream key |
| SRT 1.5.2 | CVE-2026-55869, critical, and CVE-2026-55868; corrected in 1.5.6, and completed in 1.5.7 | **It did, with a media source** that is given a `srt://` address; now 1.5.7 (decision 8). It could close GetUp |
| curl 8.12.1 | 67 published | Not at start any more (decision 1). The two modules still carry it for services that GetUp does not offer |
| FFmpeg 8.1.2 | Newest of 8.1. 9.0 lists others that 8.1.2 does not | With a broken or malicious video file. It waits for the bundle of OBS |
| Qt 6.10.3 | CVE-2026-13326 (NFC), 105946 (NTLM sign-in), 105923 (VectorImage), 105925 and 19248 (XML), 107472 (old text codecs) | No: GetUp makes no connections with Qt, and the other modules are not in the package |

`obs-deps` 2026-10-23 is the newest bundle and still has the old versions of the first two, and so does OBS 33.0.3.

## Consequences
- A new service or a change in the servers of a platform arrives with a new version of GetUp and not before.
- The file that captures games is in `C:\ProgramData\obs-studio-hook`, where any user of the PC can write. It is how OBS works, and GetUp shares it. On a PC with several users that do not trust each other, that is a risk.
- A program that runs as the same Windows user can read what GetUp can, the keys included. DPAPI does not protect from that, and GetUp does not say that it does.
- None of the libraries has Control Flow Guard, as in the build of OBS.
- Look the table up again before each release.
