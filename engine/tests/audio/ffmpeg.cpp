// The FFmpeg decoding backend (android/audio/ffmpeg_decoder.cpp): what it opens (WMA in ASF), that it is exact, that
// the built-in decoders do not know it exists, and what it says about what it cannot open. Fixtures: run.py.
#include "service_backend.hpp"
#include <chrono>
#include <cmath>
#include <iostream>
#include <thread>
#include <vector>
using namespace storm_audio;
void require(bool ok, const std::string &message)
{
    if (!ok)
        throw std::runtime_error(message);
}
using Pcm = std::vector<float>;
// A decoder of `path` with the given backends (the FFmpeg one unless told otherwise) at the file's own rate and
// channels.
struct Decoder
{
    ma_decoder decoder{};
    explicit Decoder(const std::string &path, ma_format format = ma_format_f32, ma_uint32 rate = 0)
    {
        auto config = ma_decoder_config_init(format, 0, rate);
        ma_decoding_backend_vtable *custom[] = {ffmpegDecodingBackend()};
        config.ppCustomBackendVTables = custom;
        config.customBackendCount = 1;
        check(ma_decoder_init_file(path.c_str(), &config, &decoder));
    }
    ~Decoder()
    {
        ma_decoder_uninit(&decoder);
    }
    Decoder(const Decoder &) = delete;
    Decoder &operator=(const Decoder &) = delete;
    ma_uint64 length()
    {
        ma_uint64 frames = 0;
        check(ma_decoder_get_length_in_pcm_frames(&decoder, &frames));
        return frames;
    }
};
// Reads `frames` frames (fewer at the end) in chunks of the given sizes, cycling; 16-bit samples as floats.
Pcm readChunked(ma_data_source *source, ma_uint64 frames, ma_uint32 channels, const std::vector<ma_uint64> &sizes)
{
    Pcm pcm;
    ma_format format;
    check(ma_data_source_get_data_format(source, &format, nullptr, nullptr, nullptr, 0));
    require(format == ma_format_f32 || format == ma_format_s16, "sample format");
    std::vector<ma_int16> shorts;
    for (size_t turn = 0; pcm.size() < frames * channels; ++turn)
    {
        const ma_uint64 want = std::min(sizes[turn % sizes.size()], frames - pcm.size() / channels);
        const size_t start = pcm.size();
        pcm.resize(start + want * channels);
        ma_uint64 filled = 0;
        while (filled < want)
        {
            ma_uint64 got = 0;
            float *const to = pcm.data() + start + filled * channels;
            shorts.resize(format == ma_format_s16 ? (want - filled) * channels : 0);
            const ma_result result = ma_data_source_read_pcm_frames(
                source, format == ma_format_s16 ? static_cast<void *>(shorts.data()) : to, want - filled, &got);
            if (format == ma_format_s16)
                std::transform(shorts.begin(), shorts.begin() + got * channels, to,
                               [](ma_int16 x) { return x / 32768.f; });
            filled += got;
            if (result == MA_BUSY) // a stream whose next page is still being decoded
                std::this_thread::sleep_for(std::chrono::microseconds(200));
            else if (result == MA_AT_END || (result == MA_SUCCESS && got == 0))
                break;
            else
                check(result);
        }
        pcm.resize(start + filled * channels);
        if (filled < want)
            break;
    }
    return pcm;
}
Pcm readAll(ma_data_source *source, ma_uint32 channels)
{
    return readChunked(source, ~0ull >> 8, channels, {1000, 4096, 1, 777, 30000});
}
void requireSame(const Pcm &a, const Pcm &b, size_t from, size_t count, const std::string &what)
{
    require(from + count <= a.size() && from + count <= b.size(), what + ": too short");
    for (size_t i = from; i < from + count; ++i)
        require(a[i] == b[i], what + ": differs at sample " + std::to_string(i));
}
// The built-in decoders' view of a fixture, for the reference signal.
Pcm builtin(const std::string &path)
{
    auto config = ma_decoder_config_init(ma_format_f32, 1, 48000);
    ma_decoder decoder;
    check(ma_decoder_init_file(path.c_str(), &config, &decoder));
    Pcm pcm = readAll(&decoder, 1);
    ma_decoder_uninit(&decoder);
    return pcm;
}
// Calls of a backend that refuses everything: whether miniaudio asks custom backends before its own decoders.
struct CountingBackend
{
    int calls = 0;
    static ma_result init(void *user, ma_read_proc, ma_seek_proc, ma_tell_proc, void *,
                          const ma_decoding_backend_config *, const ma_allocation_callbacks *, ma_data_source **)
    {
        ++static_cast<CountingBackend *>(user)->calls;
        return MA_NO_BACKEND;
    }
    static void uninit(void *, ma_data_source *, const ma_allocation_callbacks *)
    {
    }
    ma_decoding_backend_vtable vtable{&init, nullptr, nullptr, nullptr, &uninit};
};
void builtinFirst(const std::string &dir)
{
    for (auto ext : {"wav", "mp3", "ogg"})
    {
        const std::string path = dir + "/tone." + ext;
        CountingBackend counting;
        ma_decoding_backend_vtable *custom[] = {&counting.vtable};
        auto config = ma_decoder_config_init(ma_format_f32, 0, 48000);
        config.ppCustomBackendVTables = custom;
        config.customBackendCount = 1;
        config.pCustomBackendUserData = &counting;
        ma_decoder decoder;
        check(ma_decoder_init_file(path.c_str(), &config, &decoder));
        ma_decoder_uninit(&decoder);
        require(counting.calls == 0, std::string(ext) + ": a custom backend was asked before the built-in decoders");
        // The resource manager reads through its own decoder configuration, to the same effect.
        auto manager = ma_resource_manager_config_init();
        manager.decodedFormat = ma_format_f32;
        manager.decodedSampleRate = 48000;
        manager.ppCustomDecodingBackendVTables = custom;
        manager.customDecodingBackendCount = 1;
        manager.pCustomDecodingBackendUserData = &counting;
        ma_resource_manager resources;
        check(ma_resource_manager_init(&manager, &resources));
        for (ma_uint32 flags :
             {MA_RESOURCE_MANAGER_DATA_SOURCE_FLAG_DECODE, MA_RESOURCE_MANAGER_DATA_SOURCE_FLAG_STREAM})
        {
            ma_resource_manager_data_source source;
            check(ma_resource_manager_data_source_init(
                &resources, path.c_str(), flags | MA_RESOURCE_MANAGER_DATA_SOURCE_FLAG_WAIT_INIT, nullptr, &source));
            ma_resource_manager_data_source_uninit(&source);
        }
        ma_resource_manager_uninit(&resources);
        require(counting.calls == 0, std::string(ext) + ": the resource manager asked a custom backend first");
    }
    // A file none of them opens reaches it.
    CountingBackend counting;
    ma_decoding_backend_vtable *custom[] = {&counting.vtable};
    auto config = ma_decoder_config_init(ma_format_f32, 0, 48000);
    config.ppCustomBackendVTables = custom;
    config.customBackendCount = 1;
    config.pCustomBackendUserData = &counting;
    ma_decoder decoder;
    require(ma_decoder_init_file((dir + "/junk.bin").c_str(), &config, &decoder) != MA_SUCCESS && counting.calls == 1,
            "a file no built-in decoder opens must reach the custom backend once");
}
// The declared length rules: a decoder that has more is cut at it, one that has less is followed by silence. Fixtures:
// tone.wma with the play duration of its header set to 2 s and to 3.5 s (its own is 3 s).
void declaredLength(const std::string &dir, const Pcm &all)
{
    {
        Decoder cut(dir + "/tone_short.wma");
        require(cut.length() == 2 * 48000, "cut length");
        const Pcm pcm = readAll(&cut.decoder, 1);
        require(pcm.size() == 2 * 48000, "frames of a cut stream " + std::to_string(pcm.size()));
        requireSame(pcm, all, 0, pcm.size(), "cut stream");
        check(ma_data_source_set_looping(&cut.decoder, MA_TRUE));
        check(ma_data_source_seek_to_pcm_frame(&cut.decoder, 0));
        const Pcm looped = readChunked(&cut.decoder, 5 * 48000, 1, {4096});
        for (size_t i = 0; i < looped.size(); ++i)
            require(looped[i] == all[i % (2 * 48000)], "cut loop sample " + std::to_string(i));
    }
    Decoder padded(dir + "/tone_long.wma");
    require(padded.length() == 7 * 24000, "padded length");
    const Pcm pcm = readAll(&padded.decoder, 1);
    require(pcm.size() == 7 * 24000, "frames of a padded stream " + std::to_string(pcm.size()));
    requireSame(pcm, all, 0, all.size(), "padded stream");
    for (size_t i = all.size(); i < pcm.size(); ++i)
        require(pcm[i] == 0, "silence after the decoder's end, sample " + std::to_string(i));
}
void decoderIsExact(const std::string &dir)
{
    // Length and channels as the container declares them, at the file's own rate.
    Decoder wma(dir + "/tone.wma");
    require(wma.decoder.outputChannels == 1 && wma.decoder.outputSampleRate == 48000, "wma format");
    const ma_uint64 length = wma.length();
    require(length == 3 * 48000, "wma length " + std::to_string(length));
    {
        Decoder wma441(dir + "/tone441.wma");
        require(wma441.decoder.outputSampleRate == 44100 && wma441.length() == 3 * 44100, "44.1 kHz wma length");
        require(readAll(&wma441.decoder, 1).size() == 3 * 44100, "44.1 kHz wma frames delivered");
    }
    // Reading in any chunking delivers the declared frames, then the end.
    const Pcm all = readAll(&wma.decoder, 1);
    require(all.size() == length, "frames delivered " + std::to_string(all.size()));
    ma_uint64 got = 1;
    float one;
    require(ma_data_source_read_pcm_frames(&wma.decoder, &one, 1, &got) == MA_AT_END && got == 0, "end of data");
    check(ma_data_source_seek_to_pcm_frame(&wma.decoder, 0));
    requireSame(all, readChunked(&wma.decoder, length, 1, {2048}), 0, length, "second pass");
    // The signal is the source tone (the same sine the built-in decoder reads from the wav), at the same time.
    const Pcm tone = builtin(dir + "/tone.wav");
    require(tone.size() == length, "source tone length");
    int bestLag = 0;
    double best = 1e300, energy = 0;
    for (size_t i = 8000; i < 40000; ++i)
        energy += double(tone[i]) * tone[i];
    for (int lag = -2500; lag <= 2500; ++lag)
    {
        double error = 0;
        for (size_t i = 8000; i < 40000; ++i)
            error += std::pow(double(all[i + lag]) - tone[i], 2);
        if (error < best)
            best = error, bestLag = lag;
    }
    // FFmpeg's WMA encoder writes no priming block, and the decoder drops the first block of every WMA stream (the
    // overlap it has no data for): the sound then starts one block (2048 frames) into the source. A file from the
    // Windows encoder carries that block, and starts at the source's first frame.
    require((bestLag == 0 || bestLag == -2048) && best < 0.02 * energy,
            "decoded tone: best lag " + std::to_string(bestLag) + ", error " + std::to_string(best / energy));
    // A seek lands on exactly the sample a sequential read has there: forwards, backwards, to the end.
    for (ma_uint64 frame : {ma_uint64(1), ma_uint64(4095), ma_uint64(100000), ma_uint64(0), ma_uint64(47999),
                            ma_uint64(2048), length - 5, ma_uint64(70000), ma_uint64(70001), ma_uint64(69999)})
    {
        check(ma_data_source_seek_to_pcm_frame(&wma.decoder, frame));
        ma_uint64 cursor = 0;
        check(ma_data_source_get_cursor_in_pcm_frames(&wma.decoder, &cursor));
        require(cursor == frame, "cursor after seek " + std::to_string(frame));
        const Pcm part = readChunked(&wma.decoder, 3000, 1, {997});
        require(part.size() == std::min<ma_uint64>(3000, length - frame), "frames after seek " + std::to_string(frame));
        requireSame(part, Pcm(all.begin() + frame, all.end()), 0, part.size(), "seek " + std::to_string(frame));
    }
    check(ma_data_source_seek_to_pcm_frame(&wma.decoder, length));
    require(ma_data_source_read_pcm_frames(&wma.decoder, &one, 1, &got) == MA_AT_END,
            "read at the end after a seek to it");
    require(ma_data_source_seek_to_pcm_frame(&wma.decoder, length + 1) != MA_SUCCESS, "seek past the end");
    // The loop wraps without a gap or an overlap: every frame is the frame one length before it.
    check(ma_data_source_seek_to_pcm_frame(&wma.decoder, 0));
    check(ma_data_source_set_looping(&wma.decoder, MA_TRUE));
    const Pcm looped = readChunked(&wma.decoder, length * 5 / 2, 1, {4096, 333, 50000});
    require(looped.size() == length * 5 / 2, "looped frames");
    for (size_t i = 0; i < looped.size(); ++i)
        require(looped[i] == all[i % length], "loop sample " + std::to_string(i));
    declaredLength(dir, all);
}
// The resource manager's two ways to read the same file give the decoder's samples.
void resourceManagerIsExact(const std::string &dir)
{
    Decoder wma(dir + "/tone.wma", ma_format_s16, 48000);
    const Pcm all = readAll(&wma.decoder, 1);
    Backend backend(true);
    for (bool stream : {false, true})
    {
        const std::string mode = stream ? "stream: " : "decoded: ";
        ma_resource_manager_data_source source;
        check(ma_resource_manager_data_source_init(
            ma_engine_get_resource_manager(&backend.engine), (dir + "/tone.wma").c_str(),
            (stream ? MA_RESOURCE_MANAGER_DATA_SOURCE_FLAG_STREAM : MA_RESOURCE_MANAGER_DATA_SOURCE_FLAG_DECODE) |
                MA_RESOURCE_MANAGER_DATA_SOURCE_FLAG_WAIT_INIT,
            nullptr, &source));
        ma_uint64 length = 0;
        check(ma_data_source_get_length_in_pcm_frames(&source, &length));
        require(length == all.size(), mode + "length " + std::to_string(length));
        requireSame(readChunked(&source, length, 1, {8192, 123}), all, 0, all.size(), mode + "samples");
        for (ma_uint64 frame : {ma_uint64(5), ma_uint64(60000), ma_uint64(0), length - 1})
        {
            check(ma_data_source_seek_to_pcm_frame(&source, frame));
            const Pcm part = readChunked(&source, 2000, 1, {2000});
            requireSame(part, Pcm(all.begin() + frame, all.end()), 0, part.size(),
                        mode + "seek " + std::to_string(frame));
        }
        check(ma_data_source_seek_to_pcm_frame(&source, 0));
        check(ma_data_source_set_looping(&source, MA_TRUE));
        const Pcm looped = readChunked(&source, length * 2 + 1000, 1, {5000});
        for (size_t i = 0; i < looped.size(); ++i)
            require(looped[i] == all[i % length], mode + "loop sample " + std::to_string(i));
        ma_resource_manager_data_source_uninit(&source);
    }
    // The same through sounds: both modes play, report the length, wrap their loop and can be moved.
    for (bool stream : {false, true})
    {
        Sound sound(backend, (dir + "/tone.wma").c_str(), stream, false);
        ma_uint64 length = 0;
        check(ma_sound_get_length_in_pcm_frames(&sound.sound, &length));
        require(length == all.size(), "sound length");
        ma_sound_set_looping(&sound.sound, MA_TRUE);
        sound.play();
        float pcm[512];
        double energy = 0;
        for (unsigned done = 0; done < length + 2000; done += 256)
        {
            backend.read(pcm, 256);
            for (float x : pcm)
                energy += x * x;
            std::this_thread::sleep_for(std::chrono::microseconds(100));
        }
        require(energy > 1, "silent sound");
        require(sound.cursor() < 4000, "sound cursor wrapped " + std::to_string(sound.cursor()));
        sound.seek(1000);
        require(sound.cursor() == 1000, "sound seek");
    }
}
void refusals(const std::string &dir)
{
    Mixer mixer(true, 2);
    for (bool stream : {false, true})
    {
        Play play;
        play.stream = stream;
        play.loop = true;
        const auto id = mixer.play(dir + "/tone.wma", play);
        const auto &resource = *mixer.find(id)->resource;
        require(resource.frames == 3 * 48000 && resource.rate == 48000 && resource.channels == 1, "mixer resource");
        float pcm[512];
        double energy = 0;
        for (int i = 0; i < 40; ++i)
        {
            mixer.read(pcm, 256);
            for (float x : pcm)
                energy += x * x;
        }
        require(energy > 1, "mixer plays the wma");
        mixer.stop(id);
    }
    auto message = [&](const std::string &file) {
        try
        {
            mixer.play(dir + "/" + file, {});
        }
        catch (const MissingFile &)
        {
            return std::string("missing");
        }
        catch (const std::runtime_error &e)
        {
            return std::string(e.what());
        }
        return std::string("played");
    };
    const auto codec = message("tone.mka");
    require(codec.find("flac") != std::string::npos && codec.find("no decoder") != std::string::npos,
            "an unsupported codec is named: " + codec);
    const auto junk = message("junk.bin");
    require(junk.find("FFmpeg") != std::string::npos && junk.find("miniaudio") != std::string::npos,
            "an unknown file says both refused: " + junk);
    require(message("missing.wma") == "missing", "a missing file stays missing");
}
int main(int argc, char **argv)
try
{
    require(argc == 2, "fixture directory required");
    const std::string dir = argv[1];
    builtinFirst(dir);
    std::cout << "built-in decoders first PASS\n";
    decoderIsExact(dir);
    std::cout << "wma length/samples/seek/loop exact PASS\n";
    resourceManagerIsExact(dir);
    std::cout << "wma through the resource manager (decoded and streamed) PASS\n";
    refusals(dir);
    std::cout << "mixer plays wma, refusals name the cause PASS\n";
    return 0;
}
catch (const std::exception &e)
{
    std::cerr << e.what() << '\n';
    return 1;
}
