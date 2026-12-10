# edssdk MTF / histogram (vendored)

This directory contains the edssdk implementation used by the viewer's
`MTF Stretch` button.  It is compiled directly into the application; no
external edssdk checkout, shared library or runtime package is required.

## Source

- Upstream: `edssdk` (private EDS SDK repository)
- Imported commit: `4f0a0c9`
- Files copied verbatim from the SDK:
  - `image/eds_rgb_stretch.c`
  - `image/eds_histogram.c`
  - `include/eds_rgb_stretch.h`
  - `include/eds_histogram.h`

## Local changes

- `include/eds_types.h` is a **minimal shim**, not the SDK's full header.  The
  full header includes camera/ISP/pthread headers that the two copied
  translation units do not use.  The shim contains only the `eds_error_t`
  enum used by the stretch and histogram APIs.  It also keeps the vendored
  code portable to MinGW/Windows without a pthread dependency.
- No algorithm, parameter, bin count or LUT behavior was changed.

## Maintenance

When updating from edssdk, re-copy the four files above and keep this shim in
sync with any new error codes used by those files.  The viewer's
`tests/test_mtf.cpp` compares its output byte-for-byte against a direct call
to the vendored `eds_rgb48_to_rgb24_mtf` API.

## Licensing

These files originate from the internal EDS SDK.  Redistribution outside this
project should follow the SDK's own licensing terms; no separate license is
asserted here.
