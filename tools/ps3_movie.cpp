// Local Windows Media encoder for the two PS3 clips. No media is embedded.
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <io.h>
#include <fcntl.h>
#include <wmsdk.h>
#include <wrl/client.h>
#include <cstdio>
#include <vector>
#include <memory>
#include <stdexcept>
using Microsoft::WRL::ComPtr;
#define CHECK(expr) do { HRESULT hr_ = (expr); if (FAILED(hr_)) { \
    fprintf(stderr, "%s failed (%08lx)\n", #expr, hr_); throw std::runtime_error("Windows Media error"); } } while (0)

std::vector<BYTE> format(IWMMediaProps *props) {
    DWORD size = 0;
    CHECK(props->GetMediaType(nullptr, &size));
    std::vector<BYTE> data(size);
    CHECK(props->GetMediaType(reinterpret_cast<WM_MEDIA_TYPE *>(data.data()), &size));
    return data;
}

int wmain(int argc, wchar_t **argv) try {
    CHECK(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    ComPtr<IWMProfileManager> manager;
    CHECK(WMCreateProfileManager(&manager));
    ComPtr<IWMCodecInfo> codecs;
    CHECK(manager.As(&codecs));
    ComPtr<IWMProfile> profile;
    CHECK(manager->CreateEmptyProfile(WMT_VER_9_0, &profile));
    for (bool video : {false, true}) {
        GUID type = video ? WMMEDIATYPE_Video : WMMEDIATYPE_Audio;
        DWORD count = 0;
        CHECK(codecs->GetCodecInfoCount(type, &count));
        bool found = false;
        for (DWORD i = 0; i < count && !found; ++i) {
            DWORD formats = 0;
            CHECK(codecs->GetCodecFormatCount(type, i, &formats));
            for (DWORD j = 0; j < formats; ++j) {
                ComPtr<IWMStreamConfig> stream;
                CHECK(codecs->GetCodecFormat(type, i, j, &stream));
                ComPtr<IWMMediaProps> props;
                CHECK(stream.As(&props));
                auto buffer = format(props.Get());
                auto media = reinterpret_cast<WM_MEDIA_TYPE *>(buffer.data());
                if (video) {
                    if (media->subtype != WMMEDIASUBTYPE_WMV3 || media->formattype != WMFORMAT_VideoInfo) continue;
                    auto info = reinterpret_cast<WMVIDEOINFOHEADER *>(media->pbFormat);
                    info->bmiHeader.biWidth = 1280;
                    info->bmiHeader.biHeight = 720;
                    info->dwBitRate = 10000000;
                    info->AvgTimePerFrame = 333667;
                    info->rcSource = info->rcTarget = {0, 0, 1280, 720};
                    CHECK(props->SetMediaType(media));
                    CHECK(stream->SetBitrate(info->dwBitRate));
                    ComPtr<IWMVideoMediaProps> videoProps;
                    CHECK(stream.As(&videoProps));
                    CHECK(videoProps->SetMaxKeyFrameSpacing(20000000));
                } else {
                    if (media->subtype != WMMEDIASUBTYPE_WMAudioV8) continue;
                    auto wave = reinterpret_cast<WAVEFORMATEX *>(media->pbFormat);
                    if (wave->nChannels != 2 || wave->nSamplesPerSec != 48000 ||
                        wave->nAvgBytesPerSec != 24000) continue;
                }
                CHECK(stream->SetStreamNumber(video ? 2 : 1));
                wchar_t picture[] = L"Picture", sound[] = L"Sound";
                CHECK(stream->SetStreamName(video ? picture : sound));
                CHECK(stream->SetConnectionName(video ? picture : sound));
                CHECK(profile->AddStream(stream.Get()));
                found = true;
                break;
            }
        }
        if (!found) throw std::runtime_error(video ? "Missing WMV3 encoder" : "Missing WMA stereo encoder");
    }
    ComPtr<IWMWriter> writer;
    CHECK(WMCreateWriter(nullptr, &writer));
    CHECK(writer->SetProfile(profile.Get()));
    DWORD audioIn = 0, videoIn = 0;
    for (DWORD i = 0; i < 2; ++i) {
        ComPtr<IWMInputMediaProps> props;
        CHECK(writer->GetInputProps(i, &props));
        GUID type;
        CHECK(props->GetType(&type));
        const bool video = type == WMMEDIATYPE_Video;
        (video ? videoIn : audioIn) = i;
        DWORD count = 0;
        CHECK(writer->GetInputFormatCount(i, &count));
        bool found = false;
        for (DWORD j = 0; j < count; ++j) {
            CHECK(writer->GetInputFormat(i, j, &props));
            auto buffer = format(props.Get());
            auto media = reinterpret_cast<WM_MEDIA_TYPE *>(buffer.data());
            if (video) {
                if (media->subtype != WMMEDIASUBTYPE_I420) continue;
                auto info = reinterpret_cast<WMVIDEOINFOHEADER *>(media->pbFormat);
                if (info->bmiHeader.biWidth != 1280 || abs(info->bmiHeader.biHeight) != 720) continue;
            } else {
                auto wave = reinterpret_cast<WAVEFORMATEX *>(media->pbFormat);
                if (wave->nSamplesPerSec != 48000 || wave->wBitsPerSample != 16 || wave->nChannels != 2) continue;
            }
            CHECK(writer->SetInputProps(i, props.Get()));
            found = true;
            break;
        }
        if (!found) throw std::runtime_error(video ? "Missing I420 input" : "Missing PCM input");
    }
    if (argc == 1) return 0;
    if (argc != 3) return 2;
    using File = std::unique_ptr<FILE, decltype(&fclose)>;
    File pcm(_wfopen(argv[1], L"rb"), fclose);
    if (!pcm || _setmode(_fileno(stdin), _O_BINARY) < 0) return 3;
    CHECK(writer->SetOutputFilename(argv[2]));
    CHECK(writer->BeginWriting());
    auto sample = [&](FILE *source, DWORD input, DWORD size, QWORD time) {
        ComPtr<INSSBuffer> buf;
        CHECK(writer->AllocateSample(size, &buf));
        BYTE *dest;
        CHECK(buf->GetBuffer(&dest));
        DWORD n = static_cast<DWORD>(fread(dest, 1, size, source));
        if (!n && feof(source)) return DWORD(0);
        if (n != size && (input == videoIn || n % 4 || ferror(source)))
            throw std::runtime_error("Truncated sample");
        CHECK(buf->SetLength(n));
        CHECK(writer->WriteSample(input, time, 0, buf.Get()));
        return n;
    };
    QWORD samples = 0, frames = 0;
    while (true) {
        QWORD pts = frames * 10010000000ull / 30000;
        if (!sample(stdin, videoIn, 1280 * 720 * 3 / 2, pts)) break;
        ++frames;
        while (samples * 10000000 / 48000 < frames * 10010000000ull / 30000) {
            DWORD n = sample(pcm.get(), audioIn, 1024 * 4, samples * 10000000 / 48000);
            if (!n) break;
            samples += n / 4;
        }
    }
    CHECK(writer->EndWriting());
    if (!frames || !samples || samples + 4800 < frames * 48000 * 1001 / 30000) return 4;
    return 0;
} catch (const std::exception &e) {
    fprintf(stderr, "%s\n", e.what());
    return 1;
}
