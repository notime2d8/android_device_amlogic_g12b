package org.max3pro.validation;

import android.graphics.Rect;
import android.media.Image;
import android.media.MediaCodec;
import android.media.MediaCodecInfo;
import android.media.MediaCodecList;
import android.media.MediaExtractor;
import android.media.MediaFormat;
import android.media.MediaMuxer;

import java.nio.ByteBuffer;
import java.util.LinkedHashMap;
import java.util.Map;

/** Decode-only device probe. Compare hardware output to a software decoder of the same input. */
public final class DecodeProbe {
    static final class Picture {
        final int width, height;
        final int[] samples;

        Picture(Image image) {
            if (image == null) throw new IllegalStateException("Decoder returned no Image");
            Rect crop = image.getCropRect();
            width = crop.width();
            height = crop.height();
            samples = new int[3 * 32 * 18];
            Image.Plane[] planes = image.getPlanes();
            int n = 0;
            for (int p = 0; p < 3; p++) {
                int div = p == 0 ? 1 : 2;
                int w = width / div, h = height / div;
                ByteBuffer data = planes[p].getBuffer();
                for (int gy = 0; gy < 18; gy++) {
                    int y = crop.top / div + Math.min(h - 1, (2 * gy + 1) * h / 36);
                    for (int gx = 0; gx < 32; gx++) {
                        int x = crop.left / div + Math.min(w - 1, (2 * gx + 1) * w / 64);
                        samples[n++] = data.get(y * planes[p].getRowStride()
                                + x * planes[p].getPixelStride()) & 255;
                    }
                }
            }
        }

        void compare(Picture reference, long pts) {
            if (width != reference.width || height != reference.height) {
                throw new IllegalStateException("Crop mismatch at " + pts + ": " + width + "x"
                        + height + " expected " + reference.width + "x" + reference.height);
            }
            int bad = 0, max = 0;
            for (int n = 0; n < samples.length; n++) {
                int diff = Math.abs(samples[n] - reference.samples[n]);
                max = Math.max(max, diff);
                if (diff > 3) bad++;
            }
            // Independent decoder rounding can differ slightly; wrong/stale pictures cannot pass.
            if (bad > samples.length / 200 || max > 12) {
                throw new IllegalStateException("Pixel mismatch pts=" + pts + " bad=" + bad
                        + "/" + samples.length + " maxDifference=" + max);
            }
        }
    }

    static Map<Long, Picture> decode(String path, String codec, int limit, long seekUs,
            Map<Long, Picture> reference) throws Exception {
        MediaExtractor extractor = new MediaExtractor();
        MediaCodec decoder = null;
        Map<Long, Picture> output = new LinkedHashMap<>();
        try {
            extractor.setDataSource(path);
            MediaFormat format = null;
            for (int t = 0; t < extractor.getTrackCount(); t++) {
                MediaFormat candidate = extractor.getTrackFormat(t);
                String mime = candidate.getString(MediaFormat.KEY_MIME);
                if (mime != null && mime.startsWith("video/")) {
                    extractor.selectTrack(t);
                    format = candidate;
                    break;
                }
            }
            if (format == null) throw new IllegalArgumentException("No video track");
            if (seekUs > 0) extractor.seekTo(seekUs, MediaExtractor.SEEK_TO_PREVIOUS_SYNC);
            format.setInteger(MediaFormat.KEY_COLOR_FORMAT,
                    MediaCodecInfo.CodecCapabilities.COLOR_FormatYUV420Flexible);
            System.out.println("INPUT codec=" + codec + " limit=" + limit + " seek=" + seekUs
                    + " format=" + format);
            decoder = MediaCodec.createByCodecName(codec);
            decoder.configure(format, null, null, 0);
            decoder.start();
            boolean inputEos = false, outputEos = false;
            int sent = 0, mismatches = 0;
            String firstMismatch = null;
            long started = System.nanoTime(), progress = started;
            MediaCodec.BufferInfo info = new MediaCodec.BufferInfo();
            while (!outputEos) {
                if (System.nanoTime() - progress > 15_000_000_000L
                        || System.nanoTime() - started > 120_000_000_000L) {
                    throw new IllegalStateException("Timeout codec=" + codec + " sent=" + sent
                            + " received=" + output.size() + " inputEos=" + inputEos);
                }
                if (!inputEos) {
                    int index = decoder.dequeueInputBuffer(1000);
                    if (index >= 0) {
                        ByteBuffer buffer = decoder.getInputBuffer(index);
                        int size = limit > 0 && sent >= limit ? -1
                                : extractor.readSampleData(buffer, 0);
                        if (size < 0) {
                            decoder.queueInputBuffer(index, 0, 0, 0,
                                    MediaCodec.BUFFER_FLAG_END_OF_STREAM);
                            inputEos = true;
                        } else {
                            decoder.queueInputBuffer(index, 0, size,
                                    extractor.getSampleTime(), 0);
                            sent++;
                            extractor.advance();
                        }
                        progress = System.nanoTime();
                    }
                }
                int index = decoder.dequeueOutputBuffer(info, 1000);
                if (index == MediaCodec.INFO_OUTPUT_FORMAT_CHANGED) {
                    System.out.println("OUTPUT codec=" + codec + " format="
                            + decoder.getOutputFormat());
                } else if (index >= 0) {
                    try {
                        if (info.size > 0 && (info.flags & MediaCodec.BUFFER_FLAG_CODEC_CONFIG) == 0) {
                            Image image = decoder.getOutputImage(index);
                            Picture picture;
                            try { picture = new Picture(image); }
                            finally { if (image != null) image.close(); }
                            long pts = info.presentationTimeUs;
                            if (output.put(pts, picture) != null) {
                                throw new IllegalStateException("Duplicate output PTS " + pts);
                            }
                            if (reference != null) {
                                Picture expected = reference.get(pts);
                                if (expected == null) throw new IllegalStateException("Unknown PTS " + pts);
                                try { picture.compare(expected, pts); }
                                catch (IllegalStateException mismatch) {
                                    long nearestPts = -1, nearestError = Long.MAX_VALUE;
                                    for (Map.Entry<Long, Picture> entry : reference.entrySet()) {
                                        Picture candidate = entry.getValue();
                                        if (candidate.width != picture.width
                                                || candidate.height != picture.height) continue;
                                        long error = 0;
                                        for (int n = 0; n < picture.samples.length; n++) {
                                            error += Math.abs(picture.samples[n] - candidate.samples[n]);
                                        }
                                        if (error < nearestError) {
                                            nearestError = error;
                                            nearestPts = entry.getKey();
                                        }
                                    }
                                    // Keep decoding: one bad picture must not hide the rest.
                                    if (mismatch.getMessage().startsWith("Crop")) throw mismatch;
                                    if (firstMismatch == null) firstMismatch = mismatch.getMessage();
                                    if (mismatches++ < 8) {
                                        System.out.println("MISMATCH " + mismatch.getMessage()
                                                + " closestReferencePts=" + nearestPts
                                                + " sampleAbsoluteError=" + nearestError);
                                    }
                                }
                            }
                            if (output.size() <= 3 || output.size() % 30 == 0) {
                                System.out.println("FRAME codec=" + codec + " count=" + output.size()
                                        + " pts=" + pts);
                            }
                        }
                        outputEos = (info.flags & MediaCodec.BUFFER_FLAG_END_OF_STREAM) != 0;
                        progress = System.nanoTime();
                    } finally { decoder.releaseOutputBuffer(index, false); }
                }
            }
            if (output.isEmpty() || (reference != null && !output.keySet().equals(reference.keySet()))) {
                throw new IllegalStateException("Missing output codec=" + codec + " frames="
                        + output.size() + " reference=" + (reference == null ? -1 : reference.size()));
            }
            long elapsedMs = Math.max(1, (System.nanoTime() - started) / 1_000_000);
            System.out.println((mismatches == 0 ? "DECODE_PASS" : "DECODE_DONE") + " codec=" + codec
                    + " sent=" + sent + " frames=" + output.size() + " eos=" + outputEos
                    + " elapsedMs=" + elapsedMs + " fps=" + output.size() * 1000L / elapsedMs
                    + " mismatchedFrames=" + mismatches);
            if (mismatches > 0) {
                throw new IllegalStateException(mismatches + " of " + output.size()
                        + " pictures differ; first: " + firstMismatch);
            }
            return output;
        } finally {
            if (decoder != null) decoder.release();
            extractor.release();
        }
    }

    /** Software-generated fixtures isolate decoder correctness from the hardware encoder. */
    static void generate(String path, String mime, int width, int height, int count)
            throws Exception {
        String name = "video/hevc".equals(mime) ? "c2.android.hevc.encoder"
                : "c2.android.avc.encoder";
        MediaCodec encoder = MediaCodec.createByCodecName(name);
        MediaMuxer muxer = new MediaMuxer(path, MediaMuxer.OutputFormat.MUXER_OUTPUT_MPEG_4);
        int track = -1, sent = 0, packets = 0;
        boolean inputEos = false, outputEos = false, muxing = false;
        try {
            MediaFormat format = MediaFormat.createVideoFormat(mime, width, height);
            format.setInteger(MediaFormat.KEY_COLOR_FORMAT,
                    MediaCodecInfo.CodecCapabilities.COLOR_FormatYUV420Flexible);
            format.setInteger(MediaFormat.KEY_BIT_RATE, 4_000_000);
            format.setInteger(MediaFormat.KEY_FRAME_RATE, 30);
            format.setInteger(MediaFormat.KEY_I_FRAME_INTERVAL, 1);
            format.setInteger(MediaFormat.KEY_MAX_B_FRAMES, 0);
            encoder.configure(format, null, null, MediaCodec.CONFIGURE_FLAG_ENCODE);
            encoder.start();
            long deadline = System.nanoTime() + 120_000_000_000L;
            MediaCodec.BufferInfo info = new MediaCodec.BufferInfo();
            while (!outputEos && System.nanoTime() < deadline) {
                if (!inputEos) {
                    int index = encoder.dequeueInputBuffer(1000);
                    if (index >= 0) {
                        if (sent == count) {
                            encoder.queueInputBuffer(index, 0, 0, sent * 33333L,
                                    MediaCodec.BUFFER_FLAG_END_OF_STREAM);
                            inputEos = true;
                        } else {
                            Image image = encoder.getInputImage(index);
                            if (image == null) throw new IllegalStateException("No encoder Image");
                            for (int p = 0; p < 3; p++) {
                                Image.Plane plane = image.getPlanes()[p];
                                ByteBuffer data = plane.getBuffer();
                                int div = p == 0 ? 1 : 2;
                                for (int y = 0; y < height / div; y++) {
                                    for (int x = 0; x < width / div; x++) {
                                        int value = p == 0
                                                ? 24 + (sent * 23 + x / 32 + y / 16) % 200
                                                : 80 + (sent * 11 + p * 37 + x / 32 + y / 32) % 96;
                                        data.put(y * plane.getRowStride()
                                                + x * plane.getPixelStride(), (byte) value);
                                    }
                                }
                            }
                            image.close();
                            encoder.queueInputBuffer(index, 0, width * height * 3 / 2,
                                    sent++ * 33333L, 0);
                        }
                    }
                }
                int index = encoder.dequeueOutputBuffer(info, 1000);
                if (index == MediaCodec.INFO_OUTPUT_FORMAT_CHANGED) {
                    track = muxer.addTrack(encoder.getOutputFormat());
                    muxer.start();
                    muxing = true;
                } else if (index >= 0) {
                    if (info.size > 0 && (info.flags & MediaCodec.BUFFER_FLAG_CODEC_CONFIG) == 0) {
                        if (!muxing) throw new IllegalStateException("Packet before output format");
                        muxer.writeSampleData(track, encoder.getOutputBuffer(index), info);
                        packets++;
                    }
                    outputEos = (info.flags & MediaCodec.BUFFER_FLAG_END_OF_STREAM) != 0;
                    encoder.releaseOutputBuffer(index, false);
                }
            }
            if (!outputEos || packets != count) {
                throw new IllegalStateException("Software fixture failed: sent=" + sent
                        + " packets=" + packets + " eos=" + outputEos);
            }
            System.out.println("GENERATE_PASS codec=" + name + " size=" + width + "x" + height
                    + " frames=" + packets + " path=" + path);
        } finally {
            encoder.release();
            if (muxing) muxer.stop();
            muxer.release();
        }
    }

    public static void main(String[] args) {
        try { run(args); }
        catch (Throwable failure) {
            failure.printStackTrace(System.out);
            System.out.flush();
            System.exit(1);
        }
    }

    static void run(String[] args) throws Exception {
        if (args.length > 0 && "generate".equals(args[0])) {
            generate(args[1], args[2], Integer.parseInt(args[3]), Integer.parseInt(args[4]),
                    Integer.parseInt(args[5]));
            return;
        }
        if (args.length == 0 || "list".equals(args[0])) {
            for (MediaCodecInfo info : new MediaCodecList(MediaCodecList.ALL_CODECS).getCodecInfos()) {
                for (String type : info.getSupportedTypes()) {
                    if (type.startsWith("video/")) {
                        System.out.println("CODEC " + info.getName() + " mime=" + type
                                + " encoder=" + info.isEncoder() + " hardware="
                                + info.isHardwareAccelerated());
                    }
                }
            }
            for (int n = 1; n < args.length; n++) {
                MediaExtractor ex = new MediaExtractor();
                try {
                    ex.setDataSource(args[n]);
                    for (int t = 0; t < ex.getTrackCount(); t++) {
                        System.out.println("TRACK " + args[n] + " " + ex.getTrackFormat(t));
                    }
                } finally { ex.release(); }
            }
            return;
        }
        if (args.length < 5) {
            throw new IllegalArgumentException("FILE HW_CODEC SW_CODEC FRAME_LIMIT REPEATS [SEEK_US]");
        }
        int limit = Integer.parseInt(args[3]), repeats = Integer.parseInt(args[4]);
        long seek = args.length > 5 ? Long.parseLong(args[5]) : 0;
        Map<Long, Picture> reference = decode(args[0], args[2], limit, seek, null);
        for (int n = 0; n < repeats; n++) {
            System.out.println("REPEAT " + n);
            decode(args[0], args[1], limit, seek, reference);
        }
        System.out.println("VERIFY_PASS repeats=" + repeats + " referenceFrames=" + reference.size());
    }
}
