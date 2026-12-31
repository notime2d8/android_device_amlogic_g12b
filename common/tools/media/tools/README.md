# Codec test programs

They run with `app_process`, without installing an app. Build both into one jar: compile
with `javac -source 17 -target 17` against the SDK's `android.jar`, convert with `d8`,
and push the result to `/data/local/tmp/probe.jar`.

## DecodeProbe

Compares a hardware decoder with a software one, and checks timestamps and end of stream.

```bash
CLASSPATH=/data/local/tmp/probe.jar app_process / org.max3pro.validation.DecodeProbe \
  /data/local/tmp/avc.mp4 c2.v4l2.avc.decoder c2.android.avc.decoder 120 3
```

Arguments: file, decoder, reference decoder, maximum input samples (0 = all), repeats,
and optionally a seek time in microseconds. Other commands: `list FILE`, and
`generate FILE MIME WIDTH HEIGHT COUNT` to make a test file with the software encoder.

It prints `DECODE_PASS`, or `DECODE_DONE ... mismatchedFrames=N`. It compares sample
points, not every pixel.

## EncodeProbe

Encodes coloured blocks from a Surface, decodes them in software and checks the colours.

```bash
CLASSPATH=/data/local/tmp/probe.jar app_process / org.max3pro.validation.EncodeProbe \
  c2.v4l2.avc.encoder 1920 1080 30
```

It needs `debug.stagefright.c2inputsurface=-1`, which `device-common.mk` sets. At 30 fps,
N frames should give N/30 key frames, rounded up.
