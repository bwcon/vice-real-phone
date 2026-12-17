// H.264 to pictures with the decoder that is part of Windows (Media Foundation).
// ponytail: on the processor. A 512x1024 video is small. Use the graphics card if it costs too much.
#pragma once
#include <windows.h>
#include <codecapi.h>
#include <mfapi.h>
#include <mferror.h>
#include <mftransform.h>
#include <wmcodecdsp.h>
#include <wrl/client.h>

#include <cstdint>
#include <cstdio>

#include "convert.h"

class Decoder {
    template <class T> using Ptr = Microsoft::WRL::ComPtr<T>;

public:
    bool start(UINT w, UINT h) {
        mft_.Reset();
        if (FAILED(CoCreateInstance(CLSID_CMSH264DecoderMFT, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&mft_)))) return false;
        Ptr<IMFAttributes> attributes;
        if (SUCCEEDED(mft_->GetAttributes(&attributes))) attributes->SetUINT32(CODECAPI_AVLowLatencyMode, TRUE);
        Ptr<IMFMediaType> in;
        if (FAILED(MFCreateMediaType(&in))) return false;
        in->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        in->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
        MFSetAttributeSize(in.Get(), MF_MT_FRAME_SIZE, w, h);
        if (FAILED(mft_->SetInputType(0, in.Get(), 0)) || !choose_output()) return false;
        mft_->ProcessMessage(MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0);
        mft_->ProcessMessage(MFT_MESSAGE_NOTIFY_START_OF_STREAM, 0);
        time_ = 0;
        return true;
    }

    // Gives one packet in, and calls show(Nv12) for each picture that comes out.
    template <class Show> bool decode(const uint8_t *data, DWORD size, Show show) {
        Ptr<IMFMediaBuffer> buffer;
        Ptr<IMFSample> sample;
        BYTE *to = nullptr;
        if (FAILED(MFCreateMemoryBuffer(size, &buffer)) || FAILED(buffer->Lock(&to, nullptr, nullptr))) return false;
        memcpy(to, data, size);
        buffer->Unlock();
        buffer->SetCurrentLength(size);
        if (FAILED(MFCreateSample(&sample))) return false;
        sample->AddBuffer(buffer.Get());
        sample->SetSampleTime(time_ += 166667);  // only the order matters
        HRESULT hr = mft_->ProcessInput(0, sample.Get(), 0);
        if (hr == MF_E_NOTACCEPTING) {
            if (!drain(show)) return false;
            hr = mft_->ProcessInput(0, sample.Get(), 0);
        }
        return SUCCEEDED(hr) && drain(show);
    }

private:
    bool choose_output() {
        for (DWORD i = 0;; ++i) {
            Ptr<IMFMediaType> type;
            GUID format{};
            if (FAILED(mft_->GetOutputAvailableType(0, i, &type))) return false;
            type->GetGUID(MF_MT_SUBTYPE, &format);
            if (format != MFVideoFormat_NV12) continue;
            if (FAILED(mft_->SetOutputType(0, type.Get(), 0))) return false;
            UINT32 w = 0, h = 0, stride = 0;
            MFGetAttributeSize(type.Get(), MF_MT_FRAME_SIZE, &w, &h);
            if (FAILED(type->GetUINT32(MF_MT_DEFAULT_STRIDE, &stride)) || int(stride) <= 0) stride = w;
            rows_ = int(h);
            picture_ = {nullptr, nullptr, int(stride), int(w), int(h),
                        MFGetAttributeUINT32(type.Get(), MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT601) == MFVideoTransferMatrix_BT709};
            // The coded size is a multiple of 16. The aperture is the part to show.
            MFVideoArea area{};
            if (SUCCEEDED(type->GetBlob(MF_MT_MINIMUM_DISPLAY_APERTURE, reinterpret_cast<UINT8 *>(&area), sizeof area, nullptr)) &&
                area.Area.cx > 0 && area.Area.cy > 0 && area.Area.cx <= LONG(w) && area.Area.cy <= LONG(h))
                picture_.w = area.Area.cx, picture_.h = area.Area.cy;
            MFT_OUTPUT_STREAM_INFO info{};
            if (FAILED(mft_->GetOutputStreamInfo(0, &info))) return false;
            out_.Reset();
            return SUCCEEDED(MFCreateMemoryBuffer(info.cbSize, &out_));
        }
    }

    template <class Show> bool drain(Show show) {
        for (;;) {
            Ptr<IMFSample> sample;
            if (FAILED(MFCreateSample(&sample))) return false;
            out_->SetCurrentLength(0);  // the decoder refuses a buffer that looks full
            sample->AddBuffer(out_.Get());
            MFT_OUTPUT_DATA_BUFFER output{0, sample.Get(), 0, nullptr};
            DWORD status = 0;
            const HRESULT hr = mft_->ProcessOutput(0, 1, &output, &status);
            if (output.pEvents) output.pEvents->Release();
            if (hr == MF_E_TRANSFORM_NEED_MORE_INPUT) return true;
            if (hr == MF_E_TRANSFORM_STREAM_CHANGE) {
                if (!choose_output()) return false;
                continue;
            }
            if (FAILED(hr)) return std::printf("decoder error %lx\n", hr), false;
            BYTE *data = nullptr;
            DWORD length = 0;
            if (FAILED(out_->Lock(&data, nullptr, &length))) return false;
            if (length >= DWORD(picture_.stride) * rows_ * 3 / 2) {
                Nv12 p = picture_;
                p.y = data, p.uv = data + size_t(p.stride) * rows_;
                show(p);
            }
            out_->Unlock();
        }
    }

    Ptr<IMFTransform> mft_;
    Ptr<IMFMediaBuffer> out_;
    Nv12 picture_{};
    int rows_ = 0;
    LONGLONG time_ = 0;
};
