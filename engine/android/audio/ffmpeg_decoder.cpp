#include "ffmpeg_decoder.hpp"
#include <algorithm>
#include <cerrno>
#include <memory>
#include <utility>
#include <vector>
extern "C"
{
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/error.h>
#include <libavutil/mem.h>
#include <libswresample/swresample.h>
}
namespace storm_audio
{
namespace
{
std::string errorText(int code)
{
    char text[AV_ERROR_MAX_STRING_SIZE];
    return av_strerror(code, text, sizeof text) < 0 ? "error " + std::to_string(code) : text;
}
struct PacketDeleter
{
    void operator()(AVPacket *packet) const
    {
        av_packet_free(&packet);
    }
};
struct FrameDeleter
{
    void operator()(AVFrame *frame) const
    {
        av_frame_free(&frame);
    }
};
struct CodecDeleter
{
    void operator()(AVCodecContext *codec) const
    {
        avcodec_free_context(&codec);
    }
};
struct ResamplerDeleter
{
    void operator()(SwrContext *resampler) const
    {
        swr_free(&resampler);
    }
};
// One decoded audio stream of a file read through miniaudio's own byte callbacks.
class Stream
{
  public:
    Stream(ma_read_proc read, ma_seek_proc seek, ma_tell_proc tell, void *source)
        : readBytes(read), seekBytes(seek), tellBytes(tell), source(source)
    {
    }
    ~Stream()
    {
        format.reset(); // before the I/O context it reads through
        if (io)
            av_freep(&io->buffer);
        avio_context_free(&io);
    }
    Stream(const Stream &) = delete;
    Stream &operator=(const Stream &) = delete;
    // Opens the first audio stream; on failure says why the file is not ours.
    bool open(std::string &reason);
    ma_uint32 channelCount() const
    {
        return channels;
    }
    ma_uint32 sampleRate() const
    {
        return rate;
    }
    ma_uint64 frameCount() const
    {
        return length;
    }
    ma_uint64 cursor() const
    {
        return position;
    }
    // Up to `frames` frames into `out`; fewer only at the end of the declared length or on an error.
    ma_result read(float *out, ma_uint64 frames, ma_uint64 &done);
    ma_result seek(ma_uint64 frame);

  private:
    struct FormatDeleter
    {
        void operator()(AVFormatContext *context) const
        {
            avformat_close_input(&context);
        }
    };
    ma_read_proc readBytes;
    ma_seek_proc seekBytes;
    ma_tell_proc tellBytes;
    void *source;
    AVIOContext *io = nullptr;
    std::unique_ptr<AVFormatContext, FormatDeleter> format;
    std::unique_ptr<AVCodecContext, CodecDeleter> codec;
    std::unique_ptr<SwrContext, ResamplerDeleter> resampler;
    std::unique_ptr<AVPacket, PacketDeleter> packet;
    std::unique_ptr<AVFrame, FrameDeleter> frame;
    int index = -1;
    ma_uint32 channels = 0, rate = 0;
    ma_uint64 length = 0;       // frames the container declares
    ma_uint64 position = 0;     // frames handed out (or skipped) so far
    std::vector<float> pending; // decoded, interleaved, not yet handed out: frames [taken, pending.size() / channels)
    ma_uint64 taken = 0;
    bool finished = false; // the decoder has delivered its last frame

    static int readPacket(void *opaque, uint8_t *buffer, int size);
    static int64_t seekPacket(void *opaque, int64_t offset, int whence);
    ma_uint64 pendingFrames() const
    {
        return pending.size() / channels - taken;
    }
    ma_result refill();
    ma_result advance(float *out, ma_uint64 frames, ma_uint64 &done);
    ma_result rewind();
};
int Stream::readPacket(void *opaque, uint8_t *buffer, int size)
{
    auto *self = static_cast<Stream *>(opaque);
    size_t got = 0;
    const ma_result result = self->readBytes(self->source, buffer, size_t(size), &got);
    if (got > 0)
        return int(got);
    return result == MA_SUCCESS || result == MA_AT_END ? AVERROR_EOF : AVERROR(EIO);
}
int64_t Stream::seekPacket(void *opaque, int64_t offset, int whence)
{
    auto *self = static_cast<Stream *>(opaque);
    ma_seek_origin origin;
    switch (whence & ~AVSEEK_FORCE)
    {
    case SEEK_SET:
        origin = ma_seek_origin_start;
        break;
    case SEEK_CUR:
        origin = ma_seek_origin_current;
        break;
    case SEEK_END:
        origin = ma_seek_origin_end;
        break;
    default: // AVSEEK_SIZE: FFmpeg finds the size by seeking to the end
        return AVERROR(ENOSYS);
    }
    ma_int64 cursor = 0;
    if (self->seekBytes(self->source, offset, origin) != MA_SUCCESS ||
        self->tellBytes(self->source, &cursor) != MA_SUCCESS)
        return AVERROR(EIO);
    return cursor;
}
bool Stream::open(std::string &reason)
{
    constexpr int ioBuffer = 32 * 1024;
    auto *buffer = static_cast<uint8_t *>(av_malloc(ioBuffer));
    if (buffer)
        io = avio_alloc_context(buffer, ioBuffer, 0, this, &Stream::readPacket, nullptr, &Stream::seekPacket);
    AVFormatContext *context = avformat_alloc_context();
    if (!io || !context)
    {
        if (!io)
            av_free(buffer);
        avformat_free_context(context);
        reason = "FFmpeg: out of memory";
        return false;
    }
    context->pb = io;
    int result = avformat_open_input(&context, nullptr, nullptr, nullptr); // frees the context on failure
    if (result < 0)
    {
        reason = "FFmpeg does not open the file as audio: " + errorText(result);
        return false;
    }
    format.reset(context);
    if ((result = avformat_find_stream_info(context, nullptr)) < 0)
    {
        reason = std::string("FFmpeg cannot read the streams of the ") + context->iformat->name +
                 " file: " + errorText(result);
        return false;
    }
    index = av_find_best_stream(context, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
    if (index < 0)
    {
        reason = std::string("the ") + context->iformat->name + " file has no audio stream";
        return false;
    }
    AVStream *stream = context->streams[index];
    for (unsigned i = 0; i < context->nb_streams; ++i)
        if (int(i) != index)
            context->streams[i]->discard = AVDISCARD_ALL;
    const AVCodecID id = stream->codecpar->codec_id;
    const AVCodec *decoder = avcodec_find_decoder(id);
    if (!decoder)
    {
        reason = std::string("audio codec ") + avcodec_get_name(id) + " in the " + context->iformat->name +
                 " file has no decoder in this FFmpeg build";
        return false;
    }
    codec.reset(avcodec_alloc_context3(decoder));
    if (!codec)
    {
        reason = "FFmpeg: out of memory";
        return false;
    }
    if ((result = avcodec_parameters_to_context(codec.get(), stream->codecpar)) < 0 ||
        (result = avcodec_open2(codec.get(), decoder, nullptr)) < 0)
    {
        reason = std::string("cannot open the ") + decoder->name + " decoder: " + errorText(result);
        return false;
    }
    const AVChannelLayout &layout = codec->ch_layout;
    if (layout.nb_channels < 1 || layout.nb_channels > MA_MAX_CHANNELS || codec->sample_rate < 1)
    {
        reason = std::string(decoder->name) + " audio with " + std::to_string(layout.nb_channels) + " channels at " +
                 std::to_string(codec->sample_rate) + " Hz";
        return false;
    }
    channels = ma_uint32(layout.nb_channels);
    rate = ma_uint32(codec->sample_rate);
    // The length the container declares, in frames of the stream's own rate.
    int64_t duration = stream->duration;
    AVRational base = stream->time_base;
    if (duration <= 0)
    {
        duration = context->duration;
        base = AV_TIME_BASE_Q;
    }
    if (duration <= 0)
    {
        reason = std::string("the ") + context->iformat->name + " file does not give the length of its " +
                 decoder->name + " audio";
        return false;
    }
    length = ma_uint64(av_rescale_q_rnd(duration, base, AVRational{1, int(rate)}, AV_ROUND_NEAR_INF));
    // Same layout and rate in and out: the resampler only converts the sample format to interleaved float, and holds
    // no samples back.
    SwrContext *converter = nullptr;
    if ((result = swr_alloc_set_opts2(&converter, &layout, AV_SAMPLE_FMT_FLT, int(rate), &layout, codec->sample_fmt,
                                      int(rate), 0, nullptr)) < 0)
    {
        reason = "FFmpeg: out of memory";
        return false;
    }
    resampler.reset(converter);
    if ((result = swr_init(converter)) < 0)
    {
        reason = std::string("cannot convert ") + decoder->name + " audio to float: " + errorText(result);
        return false;
    }
    packet.reset(av_packet_alloc());
    frame.reset(av_frame_alloc());
    if (!packet || !frame)
    {
        reason = "FFmpeg: out of memory";
        return false;
    }
    return true;
}
// Decodes until at least one frame is waiting or the decoder has delivered its last.
ma_result Stream::refill()
{
    while (pendingFrames() == 0 && !finished)
    {
        pending.clear();
        taken = 0;
        int result = avcodec_receive_frame(codec.get(), frame.get());
        if (result == AVERROR(EAGAIN))
        {
            result = av_read_frame(format.get(), packet.get());
            if (result == AVERROR_EOF)
                result = avcodec_send_packet(codec.get(), nullptr); // drains the decoder
            else if (result >= 0)
            {
                result = packet->stream_index == index ? avcodec_send_packet(codec.get(), packet.get()) : 0;
                av_packet_unref(packet.get());
            }
            if (result < 0)
                return MA_INVALID_FILE;
            continue;
        }
        if (result == AVERROR_EOF)
        {
            finished = true;
            break;
        }
        if (result < 0)
            return MA_INVALID_FILE;
        const int count = frame->nb_samples;
        pending.resize(size_t(count) * channels);
        auto *out = reinterpret_cast<uint8_t *>(pending.data());
        const int converted =
            swr_convert(resampler.get(), &out, count, const_cast<const uint8_t **>(frame->extended_data), count);
        av_frame_unref(frame.get());
        if (converted < 0)
            return MA_INVALID_FILE;
        pending.resize(size_t(converted) * channels);
    }
    return MA_SUCCESS;
}
// Hands out (out != nullptr) or skips `frames` frames of the declared length. A decoder that ended early is padded
// with silence.
ma_result Stream::advance(float *out, ma_uint64 frames, ma_uint64 &done)
{
    done = 0;
    frames = std::min(frames, length - position);
    while (done < frames)
    {
        const ma_result result = refill();
        if (result != MA_SUCCESS)
        {
            position += done;
            return result;
        }
        const bool silence = pendingFrames() == 0;
        const ma_uint64 count = silence ? frames - done : std::min(frames - done, pendingFrames());
        if (out)
        {
            float *target = out + done * channels;
            if (silence)
                std::fill_n(target, count * channels, 0.0f);
            else
                std::copy_n(pending.data() + taken * channels, count * channels, target);
        }
        taken += silence ? 0 : count;
        done += count;
    }
    position += done;
    return MA_SUCCESS;
}
ma_result Stream::read(float *out, ma_uint64 frames, ma_uint64 &done)
{
    const ma_result result = advance(out, frames, done);
    return result == MA_SUCCESS && done == 0 && frames > 0 ? MA_AT_END : result;
}
ma_result Stream::rewind()
{
    const AVStream *stream = format->streams[index];
    if (av_seek_frame(format.get(), index, stream->start_time != AV_NOPTS_VALUE ? stream->start_time : 0,
                      AVSEEK_FLAG_BACKWARD) < 0)
        return MA_BAD_SEEK;
    avcodec_flush_buffers(codec.get());
    pending.clear();
    taken = 0;
    finished = false;
    position = 0;
    return MA_SUCCESS;
}
ma_result Stream::seek(ma_uint64 frame)
{
    if (frame > length)
        return MA_BAD_SEEK;
    if (frame < position)
    {
        const ma_result result = rewind();
        if (result != MA_SUCCESS)
            return result;
    }
    ma_uint64 skipped = 0;
    return advance(nullptr, frame - position, skipped);
}
// The miniaudio side: the data source handed out for a stream.
struct Source
{
    ma_data_source_base base;
    Stream *stream;
};
Stream &streamOf(ma_data_source *source)
{
    return *reinterpret_cast<Source *>(source)->stream;
}
ma_result onRead(ma_data_source *source, void *out, ma_uint64 frames, ma_uint64 *done)
{
    return streamOf(source).read(static_cast<float *>(out), frames, *done);
}
ma_result onSeek(ma_data_source *source, ma_uint64 frame)
{
    return streamOf(source).seek(frame);
}
ma_result onGetDataFormat(ma_data_source *source, ma_format *format, ma_uint32 *channels, ma_uint32 *rate,
                          ma_channel *map, size_t mapCapacity)
{
    const Stream &stream = streamOf(source);
    *format = ma_format_f32;
    *channels = stream.channelCount();
    *rate = stream.sampleRate();
    if (map)
        ma_channel_map_init_standard(ma_standard_channel_map_default, map, mapCapacity, stream.channelCount());
    return MA_SUCCESS;
}
ma_result onGetCursor(ma_data_source *source, ma_uint64 *cursor)
{
    *cursor = streamOf(source).cursor();
    return MA_SUCCESS;
}
ma_result onGetLength(ma_data_source *source, ma_uint64 *length)
{
    *length = streamOf(source).frameCount();
    return MA_SUCCESS;
}
const ma_data_source_vtable sourceVTable{&onRead, &onSeek, &onGetDataFormat, &onGetCursor, &onGetLength, nullptr, 0};
ma_result onInit(void *refusal, ma_read_proc read, ma_seek_proc seek, ma_tell_proc tell, void *file,
                 const ma_decoding_backend_config *, const ma_allocation_callbacks *allocation,
                 ma_data_source **backend)
{
    auto stream = std::make_unique<Stream>(read, seek, tell, file);
    std::string reason;
    if (!stream->open(reason))
    {
        if (refusal)
            static_cast<FfmpegRefusal *>(refusal)->reason = std::move(reason);
        return MA_NO_BACKEND;
    }
    auto *source = static_cast<Source *>(ma_malloc(sizeof(Source), allocation));
    if (!source)
        return MA_OUT_OF_MEMORY;
    auto config = ma_data_source_config_init();
    config.vtable = &sourceVTable;
    const ma_result result = ma_data_source_init(&config, &source->base);
    if (result != MA_SUCCESS)
    {
        ma_free(source, allocation);
        return result;
    }
    source->stream = stream.release();
    *backend = &source->base;
    return MA_SUCCESS;
}
void onUninit(void *, ma_data_source *backend, const ma_allocation_callbacks *allocation)
{
    auto *source = reinterpret_cast<Source *>(backend);
    ma_data_source_uninit(&source->base);
    delete source->stream;
    ma_free(source, allocation);
}
// onInitFile and onInitMemory stay empty: the file's bytes come through the decoder's own callbacks.
ma_decoding_backend_vtable backendVTable{&onInit, nullptr, nullptr, nullptr, &onUninit};
} // namespace
ma_decoding_backend_vtable *ffmpegDecodingBackend()
{
    return &backendVTable;
}
} // namespace storm_audio
