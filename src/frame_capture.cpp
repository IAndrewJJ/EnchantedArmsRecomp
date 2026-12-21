#include "frame_capture.h"
#include <chrono>
#include <thread>
#include <cstring>
#include <limits>
#if defined(_WIN32)
#include <wincodec.h>
#include <wrl/client.h>
#endif

namespace ea {
bool IsBurstKey(const rex::ui::KeyEvent& event) {
  return event.virtual_key() == rex::ui::VirtualKey::kF8 && event.is_shift_pressed() &&
      !event.is_ctrl_pressed() && !event.is_alt_pressed() && !event.is_super_pressed();
}

// Bound storage to one readback and a single contact sheet. Encode only after
// sampling, so PNG compression doesn't separate the individual captures.
bool AddBurstSample(const rex::ui::RawImage& frame, rex::ui::RawImage& sheet, unsigned index) {
  constexpr unsigned w = 480, h = 270, cols = 4, rows = 6;
  if (index >= cols * rows || !frame.width || !frame.height ||
      frame.stride < uint64_t(frame.width)*4 || frame.stride > UINT32_MAX ||
      frame.data.size() < uint64_t(frame.height-1)*frame.stride + uint64_t(frame.width)*4)
    return false;
  if (!index) {
    sheet.width=w*cols; sheet.height=h*rows; sheet.stride=sheet.width*4;
    sheet.data.assign(sheet.stride*sheet.height,0);
  }
  if (sheet.stride != w*cols*4 || sheet.data.size()!=w*cols*4*h*rows) return false;
  for (unsigned y=0;y<h;++y) {
    auto* row=frame.data.data()+((2*y+1)*uint64_t(frame.height)/(2*h))*frame.stride;
    auto* dest=sheet.data.data()+((index/cols)*h+y)*sheet.stride+(index%cols)*w*4;
    for(unsigned x=0;x<w;++x) {
      auto source=(2*x+1)*uint64_t(frame.width)/(2*w);
      std::memcpy(dest+4*x,row+4*source,4);
    }
  }
  return true;
}

bool CaptureBurst(rex::ui::Presenter& presenter, const std::filesystem::path& directory,
                  std::filesystem::path& saved_path, std::string& error) {
  using namespace std::chrono;
  rex::ui::RawImage frame, sheet;
  auto stamp=duration_cast<microseconds>(system_clock::now().time_since_epoch()).count();
  auto start=steady_clock::now();
  for(unsigned i=0;i<24;++i){
    auto next=steady_clock::now()+milliseconds(25);
    if(steady_clock::now()-start>seconds(2) || !presenter.CaptureGuestOutput(frame) ||
       !AddBurstSample(frame,sheet,i)){
      error="Could not sample the scene within two seconds";
      return false;
    }
    if(i<23)std::this_thread::sleep_until(next);
  }
  std::error_code ec;
  std::filesystem::create_directories(directory,ec);
  if(ec){error=ec.message();return false;}
  saved_path=directory/("burst-"+std::to_string(stamp)+".png");
  return WriteCapturePng(sheet,saved_path,error);
}

bool IsFrameCaptureKey(const rex::ui::KeyEvent& event) {
  return event.virtual_key() == rex::ui::VirtualKey::kF8 && !event.is_shift_pressed() &&
      !event.is_ctrl_pressed() && !event.is_alt_pressed() && !event.is_super_pressed();
}

bool WriteCapturePng(const rex::ui::RawImage& image, const std::filesystem::path& path, std::string& error) {
  error.clear();
  // Validate dimensions and padding before passing UINT-sized lengths to WIC.
  if (!image.width || !image.height || image.width > UINT32_MAX / 4 ||
      image.stride < uint64_t(image.width) * 4 || image.stride > UINT32_MAX ||
      uint64_t(image.height) * image.stride > UINT32_MAX ||
      image.data.size() < uint64_t(image.height - 1) * image.stride + uint64_t(image.width) * 4) {
    error = "Invalid screenshot dimensions or pixel buffer"; return false;
  }
#if defined(_WIN32)
  using Microsoft::WRL::ComPtr;
  const HRESULT initialized = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  if (FAILED(initialized) && initialized != RPC_E_CHANGED_MODE) {
    error = "Could not initialize Windows image encoder"; return false;
  }
  struct Apartment { bool release; ~Apartment() { if (release) CoUninitialize(); } } apartment{SUCCEEDED(initialized)};
  ComPtr<IWICImagingFactory> factory;
  ComPtr<IWICStream> stream;
  ComPtr<IWICBitmapEncoder> encoder;
  ComPtr<IWICBitmapFrameEncode> frame;
  HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
  if (SUCCEEDED(hr)) hr = factory->CreateStream(&stream);
  if (SUCCEEDED(hr)) hr = stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE);
  if (SUCCEEDED(hr)) hr = factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder);
  if (SUCCEEDED(hr)) hr = encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache);
  if (SUCCEEDED(hr)) hr = encoder->CreateNewFrame(&frame, nullptr);
  if (SUCCEEDED(hr)) hr = frame->Initialize(nullptr);
  if (SUCCEEDED(hr)) hr = frame->SetSize(image.width, image.height);
  WICPixelFormatGUID format = GUID_WICPixelFormat24bppBGR;
  if (SUCCEEDED(hr)) hr = frame->SetPixelFormat(&format);
  if (SUCCEEDED(hr) && format != GUID_WICPixelFormat24bppBGR) hr = E_FAIL;
  const UINT stride = image.width * 3;
  std::vector<BYTE> bgr;
  if (SUCCEEDED(hr)) {
    bgr.resize(size_t(stride) * image.height);
    for (uint32_t y = 0; y < image.height; ++y) {
      for (uint32_t x = 0; x < image.width; ++x) {
        const auto* pixel = image.data.data() + size_t(y) * image.stride + size_t(x) * 4;
        auto* dest = bgr.data() + size_t(y) * stride + size_t(x) * 3;
        dest[0] = pixel[2]; dest[1] = pixel[1]; dest[2] = pixel[0];
      }
    }
    hr = frame->WritePixels(image.height, stride, UINT(bgr.size()), bgr.data());
  }
  if (SUCCEEDED(hr)) hr = frame->Commit();
  if (SUCCEEDED(hr)) hr = encoder->Commit();
  if (FAILED(hr)) {
    frame.Reset(); encoder.Reset(); stream.Reset();
    std::error_code ignored; std::filesystem::remove(path, ignored);
    error = "Windows PNG encoding failed (HRESULT " + std::to_string(uint32_t(hr)) + ")";
    return false;
  }
  return true;
#else
  error = "Screenshot encoding currently requires Windows"; return false;
#endif
}

bool CaptureFrame(rex::ui::Presenter& presenter, const std::filesystem::path& directory,
                  std::filesystem::path& saved_path, std::string& error) {
  saved_path.clear();
  rex::ui::RawImage image;
  if (!presenter.CaptureGuestOutput(image)) { error = "No guest frame is available to capture"; return false; }
  std::error_code ec;
  std::filesystem::create_directories(directory, ec);
  if (ec) { error = "Could not create the captures directory: " + ec.message(); return false; }
  const auto timestamp = std::chrono::duration_cast<std::chrono::microseconds>(
      std::chrono::system_clock::now().time_since_epoch()).count();
  auto path = directory / ("frame-" + std::to_string(timestamp) + ".png");
  if (!WriteCapturePng(image, path, error)) return false;
  saved_path = std::move(path);
  return true;
}
}  // namespace ea
