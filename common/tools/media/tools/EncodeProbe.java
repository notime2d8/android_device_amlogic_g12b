package org.max3pro.validation;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.media.Image;
import android.media.MediaCodec;
import android.media.MediaCodecInfo;
import android.media.MediaFormat;
import android.view.Surface;

import java.nio.ByteBuffer;
import java.util.ArrayList;

/**
 * Surface-input encoder check: draws RGBA frames of flat colour blocks into the
 * encoder's input surface with a Canvas, decodes the stream with the software
 * decoder and compares the block centres with BT.601 limited-range YUV.
 *
 * RGBA input is what a GLES or Canvas producer gives the encoder, so this is the
 * path that goes through the encoder's RGBA to NV12 conversion (GE2D or libyuv).
 *
 * CLASSPATH=/data/local/tmp/max3-encode-probe.jar app_process / \
 *   org.max3pro.validation.EncodeProbe c2.v4l2.avc.encoder 1920 1080 60
 */
public final class EncodeProbe {
    private static final int BLOCK = 64;
    private static final int TOLERANCE = 10;  // lossy codec, 8 Mbit/s
    private static final long TIMEOUT_US = 20_000;

    private static int[] blockColor(int bx, int by, int frame) {
        return new int[] {
            (bx * 37 + by * 91 + frame * 11 + 20) & 0xff,
            (bx * 113 + by * 29 + frame * 7 + 90) & 0xff,
            (bx * 59 + by * 151 + frame * 5 + 160) & 0xff,
        };
    }

    private static double[] yuv(int[] rgb) {
        double r = rgb[0], g = rgb[1], b = rgb[2];
        return new double[] {
            16 + (65.481 * r + 128.553 * g + 24.966 * b) / 255,
            128 + (-37.797 * r - 74.203 * g + 112.0 * b) / 255,
            128 + (112.0 * r - 93.786 * g - 18.214 * b) / 255,
        };
    }

    public static void main(String[] args) throws Exception {
        if (args.length < 4) {
            System.err.println("usage: EncodeProbe ENCODER WIDTH HEIGHT FRAMES");
            System.exit(2);
        }
        String encoderName = args[0];
        int width = Integer.parseInt(args[1]);
        int height = Integer.parseInt(args[2]);
        int frames = Integer.parseInt(args[3]);

        // The codec follows the encoder: "...hevc..." encoders are checked as HEVC.
        boolean hevc = encoderName.contains("hevc");
        String mime = hevc ? "video/hevc" : "video/avc";
        MediaFormat format = MediaFormat.createVideoFormat(mime, width, height);
        format.setInteger(MediaFormat.KEY_COLOR_FORMAT,
                MediaCodecInfo.CodecCapabilities.COLOR_FormatSurface);
        format.setInteger(MediaFormat.KEY_BIT_RATE, 8_000_000);
        format.setInteger(MediaFormat.KEY_FRAME_RATE, 30);
        format.setInteger(MediaFormat.KEY_I_FRAME_INTERVAL, 1);

        MediaCodec encoder = MediaCodec.createByCodecName(encoderName);
        encoder.configure(format, null, null, MediaCodec.CONFIGURE_FLAG_ENCODE);
        Surface surface = encoder.createInputSurface();
        encoder.start();

        ArrayList<byte[]> packets = new ArrayList<>();
        ArrayList<MediaCodec.BufferInfo> infos = new ArrayList<>();
        MediaFormat encodedFormat = null;
        Paint paint = new Paint();

        long start = System.nanoTime();
        boolean eos = false;
        int drawn = 0;
        while (!eos) {
            if (drawn < frames) {
                Canvas canvas = surface.lockCanvas(null);
                for (int by = 0; by * BLOCK < height; by++) {
                    for (int bx = 0; bx * BLOCK < width; bx++) {
                        int[] rgb = blockColor(bx, by, drawn);
                        paint.setARGB(255, rgb[0], rgb[1], rgb[2]);
                        canvas.drawRect(bx * BLOCK, by * BLOCK, (bx + 1) * BLOCK, (by + 1) * BLOCK,
                                paint);
                    }
                }
                surface.unlockCanvasAndPost(canvas);
                if (++drawn == frames) encoder.signalEndOfInputStream();
            }

            MediaCodec.BufferInfo info = new MediaCodec.BufferInfo();
            int index;
            while ((index = encoder.dequeueOutputBuffer(info, TIMEOUT_US)) != MediaCodec.INFO_TRY_AGAIN_LATER) {
                if (index == MediaCodec.INFO_OUTPUT_FORMAT_CHANGED) {
                    encodedFormat = encoder.getOutputFormat();
                } else if (index >= 0) {
                    ByteBuffer buffer = encoder.getOutputBuffer(index);
                    byte[] data = new byte[info.size];
                    buffer.position(info.offset);
                    buffer.get(data);
                    packets.add(data);
                    infos.add(info);
                    eos = (info.flags & MediaCodec.BUFFER_FLAG_END_OF_STREAM) != 0;
                    encoder.releaseOutputBuffer(index, false);
                    info = new MediaCodec.BufferInfo();
                    if (eos) break;
                }
            }
            if (System.nanoTime() - start > 60_000_000_000L) {
                System.out.println("FAIL: encoder timed out after " + packets.size() + " packets");
                System.exit(1);
            }
        }
        double encodeMs = (System.nanoTime() - start) / 1e6;
        encoder.stop();
        encoder.release();
        surface.release();
        System.out.printf("encoded %d frames in %.0f ms (%.1f ms per frame), %d packets%n", frames,
                encodeMs, encodeMs / frames, packets.size());
        int keyFrames = 0, keyBytes = 0, otherBytes = 0;
        for (int i = 0; i < infos.size(); i++) {
            MediaCodec.BufferInfo bi = infos.get(i);
            if ((bi.flags & MediaCodec.BUFFER_FLAG_CODEC_CONFIG) != 0) continue;
            if ((bi.flags & MediaCodec.BUFFER_FLAG_KEY_FRAME) != 0) {
                keyFrames++;
                keyBytes += bi.size;
            } else {
                otherBytes += bi.size;
            }
        }
        System.out.printf("key frames: %d, key bytes %d, other bytes %d%n", keyFrames, keyBytes,
                otherBytes);
        if (encodedFormat == null) {
            System.out.println("FAIL: no output format");
            System.exit(1);
        }

        // Software decode and compare.
        MediaCodec decoder = MediaCodec.createByCodecName(
                hevc ? "c2.android.hevc.decoder" : "c2.android.avc.decoder");
        encodedFormat.setInteger(MediaFormat.KEY_COLOR_FORMAT,
                MediaCodecInfo.CodecCapabilities.COLOR_FormatYUV420Flexible);
        decoder.configure(encodedFormat, null, null, 0);
        decoder.start();

        int next = 0, decoded = 0, worst = 0;
        long samples = 0, bad = 0;
        StringBuilder badFrames = new StringBuilder();
        boolean inputDone = false, outputDone = false;
        long decodeStart = System.nanoTime();
        while (!outputDone && System.nanoTime() - decodeStart < 60_000_000_000L) {
            if (!inputDone) {
                int in = decoder.dequeueInputBuffer(TIMEOUT_US);
                if (in >= 0) {
                    if (next < packets.size()) {
                        MediaCodec.BufferInfo info = infos.get(next);
                        decoder.getInputBuffer(in).put(packets.get(next));
                        decoder.queueInputBuffer(in, 0, packets.get(next).length,
                                info.presentationTimeUs,
                                info.flags & ~MediaCodec.BUFFER_FLAG_END_OF_STREAM);
                        next++;
                    } else {
                        decoder.queueInputBuffer(in, 0, 0, 0, MediaCodec.BUFFER_FLAG_END_OF_STREAM);
                        inputDone = true;
                    }
                }
            }
            MediaCodec.BufferInfo info = new MediaCodec.BufferInfo();
            int out = decoder.dequeueOutputBuffer(info, TIMEOUT_US);
            if (out < 0) continue;
            if (info.size > 0) {
                long badBefore = bad;
                Image image = decoder.getOutputImage(out);
                Image.Plane[] planes = image.getPlanes();
                for (int by = 0; by * BLOCK + BLOCK <= height; by++) {
                    for (int bx = 0; bx * BLOCK + BLOCK <= width; bx++) {
                        double[] expected = yuv(blockColor(bx, by, decoded));
                        int x = bx * BLOCK + BLOCK / 2, y = by * BLOCK + BLOCK / 2;
                        for (int p = 0; p < 3; p++) {
                            int px = p == 0 ? x : x / 2, py = p == 0 ? y : y / 2;
                            int value = planes[p].getBuffer().get(
                                    py * planes[p].getRowStride() + px * planes[p].getPixelStride())
                                    & 0xff;
                            int error = (int) Math.round(Math.abs(value - expected[p]));
                            worst = Math.max(worst, error);
                            samples++;
                            if (error > TOLERANCE) {
                                if (bad++ < 4) {
                                    System.out.printf(
                                            "  frame %d block %d,%d plane %d: expected %.0f, got %d%n",
                                            decoded, bx, by, p, expected[p], value);
                                }
                            }
                        }
                    }
                }
                image.close();
                if (bad != badBefore) {
                    badFrames.append(' ').append(decoded).append(':').append(bad - badBefore);
                }
                decoded++;
            }
            outputDone = (info.flags & MediaCodec.BUFFER_FLAG_END_OF_STREAM) != 0;
            decoder.releaseOutputBuffer(out, false);
        }
        decoder.stop();
        decoder.release();

        boolean pass = decoded == frames && bad == 0;
        System.out.printf("%s: decoded %d of %d frames, %d of %d samples off by more than %d, worst %d%n",
                pass ? "PASS" : "FAIL", decoded, frames, bad, samples, TOLERANCE, worst);
        if (bad > 0) System.out.println("bad samples per frame (frame:count):" + badFrames);
        System.exit(pass ? 0 : 1);
    }
}
