# MP3 Parser — ID3 implementation roadmap

A practical companion to the ID3v2 diagrams, based on the actual repository at
`/home/cdr/pgm/MP3_PARSER` (inspected December 25, 2026). Work through the milestones in order; you
do not need to memorize the ID3 specification or implement every frame decoder first.

## 1. What is required, and what can wait?

| Level                  | Implement                                                                                                             | Why                                                                                                                      |
| ---------------------- | --------------------------------------------------------------------------------------------------------------------- | ------------------------------------------------------------------------------------------------------------------------ |
| First                  | ID3v2.3 plain-tag parsing, ID3v1 detection, MPEG bounds                                                               | Every supplied v2 fixture is v2.3.0 with zero tag flags. These helpers unblock reader, codec, trim and overlay.          |
| Next                   | Frame traversal and readable title, artist, album, year, comment; bounded fallback for other frames                   | README requires `-s` and `-t` (including `TIT2`, `TPE1`, `TALB`, `TYER`/`TDRC`, `COMM`).                                 |
| Next                   | ID3v2.4 frame sizes and version-sensitive optional structures; padding                                                | README explicitly distinguishes v2.3 big-endian frame sizes from v2.4 syncsafe sizes; real tags need correct boundaries. |
| Robustness extension   | Unicode, tag/frame unsynchronisation, group fields, data length indicators; reject or safely skip unsupported content | Needed for broader format compatibility, but not exercised by current v2 fixtures.                                       |
| Optional compatibility | ID3v2.2; full support for uncommon/binary frame payloads; CRC verification, linked pictures, multiple/appended tags   | Not explicitly required by this README or demonstrated by the tests.                                                     |

**Do not implement an MP3 audio decoder or encoder.** `mp3_codec.c` is provided. The README
restricts your own implementation to C library facilities. You do not need to write zlib or decrypt
metadata; recognize unsupported format flags and do not decode opaque bytes as strings. Full support
for all versions/features is a larger project than the assignment's core scope.

## 2. The mental model to keep beside your editor

```text
                 file offsets (half-open intervals)
0                   audio_start              audio_end           file_size
|-------- ID3v2 -------|------- MPEG audio ------|---- ID3v1? --------|
| H 10 | body S | F?  |                         | 128 bytes if TAG  |
       |---------|
       extended header? + ID3 frames + padding?

Inside every ID3 frame:
   [ fixed header ][ optional format fields ][ frame-specific data ]
                   |------------ N declared bytes ----------------|
```

- The tag size `S` describes the stored body, excluding the fixed header and any v2.4 footer. A
  footer adds 10 bytes; footer and padding are mutually exclusive.
- Frame size `N` excludes the fixed frame header. It includes any format-specific prefix within the
  body.
- v2.2 and v2.3 tag-level unsync can change offsets: calculate the physical tag boundary before
  unstuffing and parse the logical body separately.
- Treat a known frame as a **length-delimited byte array**, not a string. The ID selects the payload
  grammar. Only a decoded metadata value becomes a C string.

| Version | Tag header size | Frame ID | Frame size field           | Fixed frame header | Text encodings |
| ------- | --------------: | -------: | -------------------------- | -----------------: | -------------- |
| 2.2     |              10 |  3 bytes | 3-byte unsigned big-endian |                  6 | 00, 01         |
| 2.3     |              10 |  4 bytes | 4-byte unsigned big-endian |                 10 | 00, 01         |
| 2.4     |              10 |  4 bytes | 4-byte syncsafe            |                 10 | 00, 01, 02, 03 |

The **tag's** size is always four-byte syncsafe. For 128 decimal, ordinary four-byte BE is
`00 00 00 80`, whereas syncsafe is `00 00 01 00`. If you test sizes smaller than 128 only, the
encodings look identical.

## 3. Repository map and dependencies

```mermaid
flowchart TD
  A[util.c: file buffer and integer decoding] --> B[mp3_id3.c: tag detection and raw audio bounds]
  B --> C[shared ID3 frame walker]
  C --> D[mp3_reader.c: section descriptors -s]
  C --> E[mp3_id3.c: metadata values -t]
  B --> F[mp3_sections.c: MPEG headers -i]
  F --> D
  B --> G[codec / duration / trim / overlay]
  D --> H[main.c: output macros and cleanup]
  E --> H
  F --> H
```

| Source                                                                 | Implement / examine                                                                                                                                                                              |
| ---------------------------------------------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------ |
| `src/util.c`                                                           | `read_u32_be`, `read_u32_syncsafe`, `util_read_file`; `read_exact` declared in `include/util.h` but no definition currently. `util_write_file` is for later editing.                             |
| `src/mp3_id3.c`                                                        | `mp3_has_id3v2`, `mp3_id3v2_total_size`, `mp3_has_id3v1`, `mp3_id3v1_offset`, `mp3_mpeg_audio_start`, `mp3_mpeg_audio_end`, `mp3_extract_metadata`, `mp3_free_metadata`, `mp3_id3v1_genre_name`. |
| `src/mp3_reader.c`                                                     | `mp3_open`, `mp3_summary`, `mp3_extract_frame_header`, `mp3_free_sections`; `mp3_free_section` is declared but currently absent.                                                                 |
| `src/mp3_sections.c`                                                   | MPEG sync, header bitfields and frame sizes. This is separate from the ID3 frame grammar.                                                                                                        |
| `src/main.c`, `include/global.h`                                       | Two-pass argument validation/dispatch per README, exact `PRINT_*` output macros; release owned results. The inspected `main.c` is just a TODO rather than the CLI helpers the README describes.  |
| `src/mp3_codec.c`                                                      | Provided audio implementation; use bounded MPEG bytes only.                                                                                                                                      |
| `tests/test_reader.c`, `test_codec.c`, `test_trim.c`, `test_overlay.c` | Reader tests assert tag presence and metadata; codec uses audio bounds; editing tests compare original prefix/suffix bytes.                                                                      |

The ID3/util/reader/section implementations are currently stubs. No source files were changed in
this review. Treat the internal helper names below as suggestions, not interfaces required by the
assignment.

## 4. Milestone A — find the byte regions

Goal: given a file buffer and its size, know exactly where MPEG starts and ends **without parsing
metadata frames**.

### Concepts to understand

- `uint8_t` represents an unsigned byte; `size_t` holds byte lengths/offsets. Cast to `uint32_t`
  before a left shift that might overflow signed `int`.
- BE stores 8 meaningful bits in each byte. Syncsafe stores 7; check the high bit of each byte is
  zero before decoding.
- Read file size safely; check allocation, short reads and I/O failures. Decide how you handle empty
  files.
- A binary file has no guaranteed terminating zero. Never use `strlen()` to find its length.

### Order of work

- [ ] Implement `read_u32_be`, then `read_u32_syncsafe`. Test both with the same four bytes,
      `00 00 01 00`: 256 vs 128. Their existing return types cannot distinguish a malformed syncsafe
      value from a legitimate zero; validate in the caller or use a checked internal helper.
- [ ] Implement `util_read_file` and, if you use it, `read_exact`; assign out parameters only on
      success and close/free on every error path.
- [ ] Detect `ID3` at offset 0 only after checking at least 3 bytes are accessible. Once detected,
      require the full 10-byte header and validate version byte, revision, reserved flags and
      syncsafe size.
- [ ] Compute tag end using `10 + S + (footer ? 10 : 0)`, checking `S <= size - 10` before adding
      and checking footer availability separately. Validate footer when declared. Unsupported major
      versions or invalid flags must not be parsed as v2.3. Document whether you reject or safely
      skip validly bounded unsupported tags.
- [ ] Detect a trailing ID3v1 tag only if `size >= 128` and `TAG` is at `size - 128`.
- [ ] Derive the raw MPEG range: starts at physical v2 tag end (or zero), ends at ID3v1 start (or
      file size). Reject overlapping bounds. An ID3v2 tag can contain bytes that resemble MPEG sync,
      so do not scan inside it.

The public `size_t` functions do not specify a malformed-tag sentinel. A checked internal parser
that returns status and writes bounds is preferable to silently treating a malformed prefix as
absent; decide/document public wrapper behavior. Return 0 for absent prefix and file size for absent
suffix for the audio-bound helpers, but keep error distinct in internal callers.

### Checkpoint A — verified fixture boundaries

These are decimal **physical byte offsets**, independently read from the current files:

| Fixture           | File size | v2 body S | MPEG starts | MPEG ends (exclusive) |
| ----------------- | --------: | --------: | ----------: | --------------------: |
| `frames_only.mp3` |      3336 |         — |           0 |                  3336 |
| `short_mono.mp3`  |      1668 |         — |           0 |                  1668 |
| `with_id3v2.mp3`  |      3388 |        42 |          52 |                  3388 |
| `full_tags.mp3`   |      3518 |        44 |          54 |                  3390 |
| `Batman.mp3`      |   1437140 |      4598 |        4608 |               1437012 |

The README's walkthrough of `with_id3v2.mp3` is stale: it quotes a 44-byte tag body and audio
offset 54. The actual fixture is 42 and 52. The current `full_tags.mp3` has a 44-byte body instead.

## 5. Milestone B — walk ID3 frames without decoding their contents

Goal: report `ID3H` and each `ID3F` in order. First implement plain v2.3, then reuse structural
logic for v2.4.

Use a single reusable internal walker for `-s` and `-t` so the rules for frame boundaries cannot
drift. It should expose each validated frame ID, physical extent (if known), logical/stored length,
flags and bounded body view. Public `mp3_id3v2_frame_t` contains only `frame_id[5]` and
`char *value`; use an internal descriptor, not a C struct cast over disk bytes.
Padding/ABI/endianness make raw struct overlays unreliable.

```text
cursor = first frame (after optional extended header)
   |
   v
remaining bytes == 0? ------ yes --> finished
   |
   no
   v
starts with a zero? -------- yes --> validate padding and finish
   |
   no
   v
remaining >= fixed frame header? -- no --> malformed
   |
   yes
   v
read ID, size, flags; validate N <= remaining - header_size
   |
   v
record frame; optionally decode content; advance by header_size + N
   +---------------------------------------------------^ repeat
```

- [ ] Select `header_size` and size decoder by major version. For v2.3 body size = 4-byte BE; v2.4 =
      four-byte syncsafe. v2.2 later = three-byte BE, six-byte header.
- [ ] Validate ASCII ID (`A`–`Z`, `0`–`9`) and make a terminated local copy; `char id[5]`
      accommodates both widths.
- [ ] Check `remaining >= header_size` first, then `N <= remaining - header_size`. Reject
      zero-length frames as malformed (don't confuse them with zero padding). Do not read a complete
      header from a short padding tail.
- [ ] Skip unfamiliar IDs using their declared sizes, even when you cannot decode their data. Some
      IDs repeat (see Batman's PRIVs).
- [ ] If extended header bit is set, v2.3 advances by `4 + declared_BE_size` (normally 10 or 14
      total); v2.4 advances by declared syncsafe size itself (at least 6). Bound the extent,
      validate known fields/flags as appropriate, and skip CRC verification initially. Padding
      follows all frames.
- [ ] Keep the audio start from A even when there is padding or a footer after the final frame.
- [ ] Use `mp3_summary()` to combine ID3 and MPEG sections; `mp3_parse_frame_header()` needs a
      separately validated four-byte input and computed frame extent. Use known ID3 boundaries, not
      searching for text or sync within the tag.

**Output ambiguity:** README sample `ID3F.length` is the declared body size, while `offset` is the
frame-header offset. This is not the complete frame span. Use that convention for `-s` unless your
assignment clarifies otherwise, and separately add the header size to advance. No supplied test
asserts `ID3F.length`. Reserved optional fields are not extra `ID3F` sections; README only defines
`ID3H`, `ID3F`, `MPEG`, `ID3V1`.

### Checkpoint B — the actual `with_id3v2.mp3` prefix

```text
FILE OFFSET   0           10          20       30          40          52
              | header 10 | TIT2 H 10 | body10 | TPE1 H 10 | body12    | MPEG
                          |--------------- S = 42 -------------------|

Header        49 44 33 03 00 00 00 00 00 2A
TIT2 header   54 49 54 32 00 00 00 0A 00 00
TIT2 body     00 54 65 73 74 20 53 6F 6E 67   (encoding 00, Test Song)
TPE1 header   54 50 45 31 00 00 00 0C 00 00
TPE1 body     00 54 65 73 74 20 41 72 74 69 73 74  (encoding 00, Test Artist)
```

Expected summary prefix: `ID3H offset=0 length=10`; `TIT2 offset=10 length=10`;
`TPE1 offset=30 length=12`; first MPEG offset=52 length=417; eight MPEG frames total. In
`Batman.mp3` there are 16 ID3 frames, the last ends at byte 593 and the remaining 4015 bytes of the
body are zero padding. The next MPEG frame starts at 4608, not 593.

## 6. Milestone C — interpret metadata and manage memory

Goal: implement `mp3_extract_metadata()` and `mp3_free_metadata()`.

### The payloads you need first

```text
TIT2/TPE1/TALB/TYER/TDRC: [encoding:1] [text:remaining]
COMM:                     [encoding:1] [language:3] [description + terminator] [comment:remaining]
TXXX (optional):           [encoding:1] [description + terminator] [value:remaining]
APIC (optional):           [encoding:1] [MIME + 00] [picture type:1] [description + terminator] [image data or linked URL]
PRIV (fallback):           [owner + 00] [binary data]
```

Formatting flags can insert extra bytes _before_ these payloads. Validate/consume those first or
skip unsupported frames. Every ordinary text payload begins with its encoding byte — not with two
mandatory zero bytes. The current fixture title `Test Song` has one `00` byte followed by nine text
bytes, no required NUL at the end.

- [ ] Start with encoding 00 (ISO-8859-1; current fixtures use ASCII subset). Read only the bounded
      remaining body, append a C `\0` to separately allocated output. A simple text frame can end
      without a terminator.
- [ ] Parse `COMM` independently: skip its 3-byte language only after checking length; locate the
      description terminator (encoding-specific), then extract the actual comment. An empty
      description is valid.
- [ ] Add a bounded ASCII fallback to unfamiliar frames as required by README. For binary data avoid
      terminal control characters, huge dumps, or unbounded reads; choose/document a size limit and
      display policy. Unknown binary frames do not necessarily begin with an encoding byte.
      Compressed/encrypted/unknown-format data should be skipped or represented by a clear
      placeholder, not decoded blindly.
- [ ] Grow the `mp3_id3v2_frame_t` array with checked allocation sizes; consider doubling capacity
      instead of reallocating for every frame. Use a temporary pointer for `realloc`.
- [ ] Own each returned `value` separately from the file buffer. Initialize metadata to zero, free
      already-filled values if any subsequent allocation or decode fails, then free the array. Reset
      counts and pointers in `mp3_free_metadata`. Use a temporary metadata object if you prefer to
      publish it only after success.
- [ ] Do not assume every `T...` frame has exactly the ordinary text grammar: `TXXX` differs. Other
      IDs such as `APIC`, `PRIV`, `COMM`, `USLT` have independent structures.

Encoding roadmap: `00` ISO-8859-1 (convert non-ASCII bytes to UTF-8 for proper output); `01` Unicode
with byte-order mark (UCS-2 in older versions, UTF-16 in v2.4); v2.4 adds `02` UTF-16BE without BOM,
`03` UTF-8. Single-byte encodings use `00` as field terminator; two-byte encodings require `00 00`
at a code-unit boundary. Validate odd byte counts, BOM and malformed UTF-16; deal with surrogate
pairs in v2.4. v2.4 text frames can contain multiple NUL-separated values; define a display policy,
not a silent first-value assumption. Avoid implementing full Unicode support before the structural
walker works.

### ID3v1 (required separately)

```text
relative offset  0    3       33      63       93    97      127 128
                 |TAG| title | artist| album  |year |comment|genre|
                 | 3 | 30    | 30    | 30     | 4   | 30    | 1   |
ID3v1.1: comment 28 bytes at 97–124, marker 00 at 125, track at 126.
```

Copy fixed-width fields safely (trim trailing NUL/space padding according to your display policy).
Common v1.1 detection: byte 125 is zero and 126 is nonzero. The header defines `comment[30]`, too
small for a full 30-character v1.0 comment plus NUL. Pick a deliberate fix (expand to 31 if
permitted, or document truncation to 29); do not write past the struct. Implement genre table bounds
and a fallback for unknown codes. Print both tags when both exist.

### Checkpoint C

`tests/test_reader.c` explicitly asserts `full_tags.mp3` has both tags, two v2 frames, first ID
`TIT2` and value `Full Track`, v1 title `Full Track`, v1 artist `Fixture Band`. Ensure the metadata
out object still works after the input buffer is freed.

## 7. Milestone D — broaden format compatibility deliberately

| Feature          | v2.2                         | v2.3                                | v2.4                             | What to implement now                                        |
| ---------------- | ---------------------------- | ----------------------------------- | -------------------------------- | ------------------------------------------------------------ |
| Extended header  | No                           | 4 + BE size                         | Syncsafe size includes itself    | Safely skip after structural validation.                     |
| Footer           | No                           | No                                  | 10-byte `3DI` mirror             | Include in physical prefix; verify mirror, no padding.       |
| Unsync           | Tag-wide                     | Tag-wide                            | Frame body / all-frame indicator | Add after plain parsing; physical vs logical offsets matter. |
| Compression      | Tag flag, unspecified scheme | Frame flag + 4-byte original length | Frame flag, DLI required         | Recognize; skip unsupported transformed content.             |
| Encryption       | No standard frame flags      | Frame flag + 1-byte method          | Frame flag + 1-byte method       | Recognize; skip content.                                     |
| Grouping         | No                           | 1-byte ID                           | 1-byte ID                        | Consume preceding group byte.                                |
| CRC/restrictions | No                           | Optional CRC                        | Optional CRC/restrictions/update | Bound and skip extended header; verification optional.       |

Frame format prefix order: v2.3 compressed length, encryption method, group ID (each conditional);
v2.4 group ID, encryption method, data length indicator (each conditional). These count toward the
declared body size. Status flags do not change reading layout; editing contract in README is to
preserve original tags byte-for-byte.

Unsync is byte stuffing: stored `FF 00 E1` becomes `FF E1`; stored `FF 00 00` becomes `FF 00`.
Reverse once only where declared. v2.2/v2.3: remove inserted bytes from a copy of the tag body
_before_ extended header/frame parsing. Original physical tag end is unchanged; mapping logical
frame boundaries back to file offsets is required for honest `-s` output (or reject that summary
case explicitly). v2.4: isolate stored frame using its syncsafe size, then undo stuffing in that
frame body, then consume format fields; use the stored length for the next file offset. Do not undo
twice when both header and frame indicate unsync. Unknown format flags must not result in guessed
layouts.

Optional v2.2 support: ID mapping `TT2→TIT2`, `TP1→TPE1`, `TAL→TALB`, `TYE→TYER`, `COM→COMM`; actual
IDs should remain in the section output. No frame flags; no extended header or footer. The v2.2 tag
compression bit is not an extended-header bit. No compression scheme was standardized: ignore
unsupported metadata contents while preserving validated file boundaries.

## 8. Tests to write as you go

Use small synthetic byte arrays for metadata grammar tests; no audio needed. Run the supplied reader
suite once the underlying functions are ready. These are **suggested commands** (not executed during
this review):

```sh
make
bin/mp3_tests --filter 'reader/*'
bin/mp3_tests --filter 'sections/*'
bin/mp3 -f tests/data/with_id3v2.mp3 -s -t
bin/mp3 -f tests/data/full_tags.mp3 -s -t
xxd -l 64 tests/data/with_id3v2.mp3
```

The Makefile has `make fixtures`, but the referenced `scripts/create_fixtures.py` is absent in this
checkout. Existing fixtures are sufficient. I did not build or run the test suite; the repository is
read-only in this task's workspace permissions and the functions are TODO stubs.

| Test case                                     | Expected result                                                    |
| --------------------------------------------- | ------------------------------------------------------------------ |
| `ID3` but fewer than 10 bytes                 | Malformed without out-of-bounds reads.                             |
| Tag size high bit set or larger than file     | Reject invalid syncsafe/extent.                                    |
| Header with no v2; v1 only; both tags         | Correct half-open audio bounds.                                    |
| Frame ends exactly at tag body boundary       | Valid; next cursor equals end.                                     |
| Frame exceeds available bytes by 1            | Reject safely.                                                     |
| v2.3 size `00 00 00 80`, v2.4 `00 00 01 00`   | Both denote 128 bytes in respective versions.                      |
| Short zero-padding tail                       | Stop traversal, do not parse a partial header.                     |
| Extended size 6 in v2.3 vs v2.4               | Skip 10 bytes vs 6 bytes.                                          |
| v2.4 footer present                           | Physical prefix length `20 + S`; reject missing/mismatched footer. |
| Unknown frame, then ordinary TIT2             | Fallback/skip and still parse later title.                         |
| Ordinary text without terminal NUL            | Owned, terminated decoded C string.                                |
| COMM empty description                        | Extract only comment after language/terminator.                    |
| UTF-16 with embedded single zero bytes        | Correct terminator width/alignment.                                |
| Group/DLI fields longer than frame body       | Reject/skip without reading outside it.                            |
| Unsync `FF 00 E1` and `FF 00 00`              | Restore original bytes once.                                       |
| Allocation failure during metadata extraction | No leaks/double-free; out state consistent.                        |

## 9. Later project integration

- `-i`: starting from the verified audio range, read MPEG header only if at least 4 bytes remain.
  MPEG frame size is separate from ID3 frame size.
- `-s`: append MPEG sections in file order and final ID3V1 (if present). Decide whether section
  `data` is owned bytes or only a view, and ensure cleanup matches; never free borrowed slices.
- `-l`, `-p`, `-c`, `-m`: decode exactly `[audio_start, audio_end)` using the supplied codec.
  Preserve the original prefix and suffix bytes on editing, not reconstructed tags.
  `tests/test_trim.c` and `tests/test_overlay.c` compare copied tag bytes with `memcmp`. Metadata
  such as length may become stale after editing, but verbatim copying is the project contract.
- `main.c`: only dispatch and output; no library logic there. `PRINT_SECTION_INFO` calls `strcmp`,
  so include `<string.h>` before using it. User-facing output must match `global.h`; errors and
  debug go to stderr.

## Reading references (when you reach a feature)

- [ID3v2.2 specification mirror](https://mutagen-specs.readthedocs.io/en/latest/id3/id3v2.2.html) —
  tag/frame layout, original flags and frame IDs.
- [ID3v2.3 specification](https://id3.org/id3v2.3.0) — sections 3–5, including frame headers,
  extended header, text, comments and unsync.
- [ID3v2.4 structure](https://id3.org/id3v2.4.0-structure) — sections 3, 4, 6.
- [ID3v2.4 frame definitions](https://id3.org/id3v2.4.0-frames) — exact content grammar by ID.

**Next thing to implement today:** Milestone A. Get the fixture-boundary table to match before
writing any text decoder or MPEG reader. Then build the walker for ordinary v2.3. You can do both
without knowing any optional frame payloads.
