# HTTP filesystem POST transactions (FuseX)

The existing `http_engine` and `https_engine` accept write-open file handles.
Read-only opens retain the existing GET downloader. This implementation is in
FuseX/libfusex; cartridge firmware has not been changed to match it yet.

Open a path with `XFS_O_WRONLY` or `XFS_O_RDWR`. Write HTTP header lines, a blank
line, then the body. Each section can span any number of writes. LF and CRLF
separators are accepted. Body bytes are binary and never transformed:

```
Content-Type: application/x-www-form-urlencoded
Accept: application/json

csrf_token=percent-encoded-value
```

The caller encodes form or JSON data. Missing Content-Type is allowed; no type
is guessed. Host, Content-Length and Connection are generated automatically.
Caller-supplied Host, Content-Length, Transfer-Encoding, Connection and Expect
are rejected. Header names and values are validated before sending; folded
headers and control characters are invalid.

## Lifetime and results

- Open and write accumulate the request without POSTing.
- First read (including zero-length read) sends and waits. The successful
  response is retained in a bounded buffer; reads return bytes, then zero at EOF.
- Explicit close before reading sends, waits for the response and discards its
  body. Closing after reading never sends again. Repeated close is harmless.
- Writing after sending or seeking a POST handle returns `XFS_ERR_INVAL`.
- Invalid, oversized and failed requests are terminal. Close never retries,
  even if the server might have received a failed request. No redirected POSTs.
- Free/unmount discards an unsent request without sending it.

At the XFS engine/register boundary HTTP 300–599 returns negative status
(e.g. -404, -503). Transport failure is `XFS_ERR_IO`, invalid input is
`XFS_ERR_INVAL`, and overflow is `XFS_ERR_FBIG`. Existing Z80 VFS wrappers retain
their error conventions; no new Z80 ABI is introduced.

Limits per handle: 8 KiB headers, 64 caller headers, 256 KiB request body,
256 KiB retained response. Close without reading does not retain response data.
The existing bounded socket backend provides three-second connect/TLS and
send/receive timeouts. DNS retains its platform behaviour. These are not an
end-to-end transaction deadline.

Origin mounts accept HEAD `/` returning 400/401/404, as signed-file CDNs commonly
have no public root page. Missing non-root prefixes remain errors. Existing
403/405 acceptance also applies when the HTTP client returns them as errors.

## Verification

From the repository root, with native libfusex built:

```
make -C itch-resource test-http-filesystem
```

Covers HTTP/HTTPS, split headers, binary bodies, read/close commit, zero-length
reads, cancellation, EOF, chunked responses, malformed headers, limits, HTTP
errors, silent peers, no replay and no redirects.

Optional live fixture:

```
DYLD_FRAMEWORK_PATH="$PWD/fuse/fusepb/build/Development/FuseX.app/Contents/Frameworks" \
  python3 tests/resource-engines/itch_filesystem.py
```

Uses mounted HTTPS, stock `cp`, `xpath`, `json`, and generic `zip` to obtain
Helltank's free download, extract its TAP, and check its known hash. It never
invokes an `itch` engine. This native integration harness is not the replacement
Z80 UI.

## Rate limits (FuseX)

GET open/read and POST read/close preserve HTTP 429 as `-429` at the native
filesystem boundary. Directory-index fetches and non-root mount probes do so as
well. No network layer automatically retries a failed request or replays POST.
A root mount is a URL namespace: its home page may return 429 while individual
files remain available. That root probe is accepted; the subsequent file request
still returns `-429` if that file is rate limited.

The existing ENGINECALL result is a signed byte, so it cannot carry `-429`.
Stock `xpath`, `json`, `cp`, `image` and `zip` return `ENGINE_FS_RATE_LIMIT` (`-8`)
for that condition, preserving their other error codes. This does not enlarge or
change the register layout. Existing Z80 libc wrappers may still normalize native
filesystem failures; the itch TAP receives the explicit condition via ENGINECALL.

The itch app displays HTTP 429 and suppresses requests for 60 seconds, then
120, 240 and at most 480 seconds after further rate-limit responses. Retrying is
user-triggered, not automatic, and existing host mounts are reused. Response
headers (including Retry-After) are not yet exposed by this ABI; these delays are
an application fallback, not a server-provided interval.

Tests: `tests/resource-engines/http_filesystem.py` covers HTTP and HTTPS GET,
POST, mount/index errors, each engine's signed-byte mapping and no automatic
replay. `aitest/itch_rate_limit.py` boots the real TAP against a local HTTPS
fixture, verifies suppressed early retries and increasing delays using emulated
Spectrum frames, then verifies successful game-page rendering after recovery.

## Long OPEN paths and explicit URLs

The wire OPEN flag `XFS_OPEN_LONG_PATH` (`0x8000`) enables a 508-byte NUL-terminated
path buffer. The first 128 bytes retain their existing offset; flags and mode stay
at offsets 128 and 130, and `path_tail[380]` follows at offset 132. Older OPEN
requests are unchanged. Unterminated paths fail with `XFS_ERR_NAMETOOLONG` before
allocating a handle. This extension is currently implemented in FuseX; the TAP
uses the existing XFS register interface directly. The ROM libc's short-path
OPEN entry point is unchanged.

HTTP and HTTPS mounts accept explicit absolute URLs with the same scheme as the
mount. They preserve path/query bytes, including signed query values, instead of
normalizing them as local paths. An HTTPS mount cannot use an HTTP URL. Local
mounts retain normal local path handling. The native register tests exercise
paths crossing the 128-byte boundary, signed queries exceeding 300 bytes and
unterminated inputs. No site-specific behavior is implemented in this extension.

## Interrupted-connection regression

HTTP sockets disable SIGPIPE per socket on macOS/BSD (`SO_NOSIGPIPE`), and plain
HTTP/TLS writes use `MSG_NOSIGNAL` where available. TLS sockets also configure the
per-socket protection when wrapping an existing descriptor. A shutdown followed
by TLS close-notify must return a normal socket error, not terminate FuseX.
No process-wide signal disposition is changed.

`tests/resource-engines/http_sigpipe.py` runs isolated clients with SIGPIPE set to
its default disposition. Python normally ignores it, which concealed the desktop
crash in earlier tests. Before the fix, HTTP abort/write and TLS abort/write or
abort/close exited with signal 13; all now survive. The download fixture includes
1.6 MB of incompressible data to exercise streaming beyond the 256 KiB ring.
