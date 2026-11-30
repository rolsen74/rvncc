# rVNCc

rVNCc is a VNC client for PowerPC AmigaOS 4 with a ReAction interface.

## Build

On Linux, install GNU Make and put the AmigaOS 4 SDK's `ppc-amigaos-gcc`
cross-compiler on your `PATH`. The build uses Newlib from the SDK.
On AmigaOS 4, the makefile uses the native `gcc`. On Windows, use the SDK's
`gcc` with GNU Make and coreutils on your `PATH`.

```sh
make SYS=AOS4 GUI=RA
```

Both settings are defaults, so `make` builds the same target. The executable
and link map go in `bin/`, and object and dependency files go in `obj/aos4_ra/`.
Run `make clean` to remove those build outputs.

Run `make -f makefile_archive` with `lha` on your `PATH` to build
`rVNCc.lha`. The archive enables Tight JPEG, TightPNG, and VeNCrypt TLS by default.
`JPEG=0` disables JPEG, `PNG=0` disables PNG, and `TLS=0` builds without AmiSSL support.

The default build supports lossless Tight. To accept the JPEG subencoding,
build with `JPEG=1` and provide a PowerPC AmigaOS `libjpeg` with
`jpeg_mem_src`. Use `JPEG_CFLAGS` and `JPEG_LIBS` for paths outside the SDK.
This produces `bin/rVNCc_aos4_ra_jpeg.exe`.

Build with `PNG=1` to enable TightPNG. It uses PowerPC AmigaOS libpng and
zlib. Use `PNG_CFLAGS` and `PNG_LIBS` for headers and libraries outside
the SDK.

The tree follows rVNCd's layout. Client code lives in `src/`, shared headers in
`inc/`, AmigaOS 4 code in `sys_aos4/`, and the ReAction interface in `gui_ra/`.

## Run

Launch `rVNCc` from the archive. Enter a numeric
IPv4 address with an optional port and click **Connect**. The shared-session
checkbox requests sharing from the connected server. rVNCd accepts one
viewer at a time. Run the executable with `--help` to list the shell options.

After a connection drops, choose **Reconnect** to return to the connection
form. Enter a new address or choose **Use Last** to fill in the previous
address. Enter the password again if required.

The VNC handshake has a 30-second receive deadline. Once connected, a partially
received message times out after 15 seconds without data. The client keeps
waiting while an established connection is idle between messages.

## Protocols

rVNCc supports RFB 3.3, 3.7, and 3.8 with classic VNC password authentication
or no authentication. It decodes Raw, CopyRect, RRE, CoRRE, Hextile, TRLE,
Zlib, ZRLE, Tight, and Tight Without Zlib. Zlib, ZRLE, and Tight negotiation
use `z.library`. The archive also decodes TightPNG. The viewer handles
RichCursor, LastRect, DesktopSize, ExtendedDesktopSize, and Bell. The server
controls the screen mode. Framebuffers are limited to 32 MiB of decoded
32-bit pixels, cursors to 1024 × 1024 pixels, and desktop names to 64 KiB.
Use **Send Clipboard** to share the text present when you click the button.
Extended Clipboard uses UTF-8 with compatible servers. Other servers use
classic text. Incoming text is applied to the Amiga clipboard. Text transfers
are limited to 16 MiB.

For certificate-verified VeNCrypt, install AmiSSL v6 on AmigaOS 4.
When building, set `AMISSL_CFLAGS` to the SDK include directory if needed.
In the AmigaOS Shell, set `RVNCC_REQUIRE_TLS` to `1` to use AmiSSL's default
trust store, or set `RVNCC_TLS_CA` to a PEM CA file. Enter the IPv4 address
listed in the server certificate's subject alternative names. These settings
require encrypted RFB 3.8 and prevent fallback to an unencrypted connection.
Use the default archive or a build with `TLS=1` when these settings are enabled.

The viewer draws RichCursor shapes over the remote image. If your server
draws its pointer into the framebuffer, set `RVNCC_SERVER_CURSOR=1` to
hide the local pointer while it is over that image.

## File sharing and audio

For rVNC file sharing, configure an accessible, volume-qualified share directory
and a VNC password on the AmigaOS 4 server. The share lists regular files
from one directory. Use **Shared Files**
to view the directory, **Upload** to pick a local file, or **Download** to
enter a remote filename. Downloads go to `RAM:` unless
`RVNCC_DOWNLOAD_DIR` is set. Transfer progress appears in the viewer.
The shared-files dialog shows a limited preview of large directories.
Use **Toggle Send Audio** and **Toggle Receive Audio** to control each
direction when the server offers live audio control.

To request transfers or start audio on each compatible connection, set
these variables in an AmigaOS Shell and launch rVNCc from that shell.

| Variable | Effect |
| --- | --- |
| `RVNCC_LIST=1` | Print the shared directory's files to the shell. |
| `RVNCC_GET` | Download the named file, for example `report.txt`. |
| `RVNCC_DOWNLOAD_DIR` | Save downloads to this local directory. The default is `RAM:`. |
| `RVNCC_PUT` | Upload this local file to the shared directory using its basename. |
| `RVNCC_AUDIO_RECEIVE=1` | Play the server's audio input locally. |
| `RVNCC_AUDIO_SEND=1` | Send local audio input to the server. |

For example, run `SetEnv RVNCC_GET report.txt` to request one download.
File requests run once per connection, and existing files are preserved.
Clear the variables to stop them from applying to later connections. Use
volume-qualified paths for local file settings. Audio uses `usb2audio.device`
first and falls back to AHI unit 0. The audio
source is the selected input endpoint, such as a microphone, line input,
or hardware loopback. Closing the viewer ends its sessions and stops audio.

These settings use the rVNC extension to RFB 3.8. Use the viewer's file
buttons for native UltraVNC V2 listing, downloads, and uploads when the
peer offers UltraVNC file transfer. The default remote directory is
`C:\\`. Set `RVNCC_ULTRA_DIR` to use a different remote directory.
Local downloads preserve existing files.
