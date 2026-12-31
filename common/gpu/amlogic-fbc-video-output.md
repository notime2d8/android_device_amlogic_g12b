# Amlogic compressed video output (not implemented)

Notes from reading the source; nothing here was built or run.

The HEVC and VP9 decoders can output Amlogic's compressed format (FBC) instead of NV12.
That would save about half of the picture memory and some bandwidth, and keep 10-bit
colour. H.264 and MPEG decoding can't use it.

The kernel has the formats, and VD1 and VD2 can show them on VIU1. Still missing:

- VP9 doesn't register its frame header with the display (`codec_vp9.c`).
- A header is freed with the decoder session, even while its frame is on screen.
- The header table has 32 entries, shared by all sessions.
- The picture has not been checked against NV12 output.
- Codec2 and gralloc don't know the format.

The main problem is that the GPU can't read it. Whenever a video isn't on a video plane
(screenshots, recording, animations, a second display), the picture would be black.
NV12 has to stay the default.
