#include "core.h"

#include <audioclient.h>
#include <propkey.h>
#include <functiondiscoverykeys_devpkey.h>
#include <ksmedia.h>
#include <mmdeviceapi.h>
#include <propsys.h>
#include <setupapi.h>

#include <atomic>
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstring>
#include <future>
#include <memory>
#include <string>
#include <thread>
#include <vector>
#include <cmath>

struct ds5_audio_capture {
  std::atomic<bool> running{false};
  std::atomic<bool> failed{false};
  std::thread worker;
};

namespace {

class ComInit {
 public:
  ComInit() : hr_(CoInitializeEx(nullptr, COINIT_MULTITHREADED)) {}
  ~ComInit() {
    if (SUCCEEDED(hr_)) {
      CoUninitialize();
    }
  }
  HRESULT hr() const { return hr_; }
 private:
  HRESULT hr_;
};

template <typename T>
class ComPtr {
 public:
  ~ComPtr() { reset(); }
  T** put() {
    reset();
    return &ptr_;
  }
  T* get() const { return ptr_; }
  T* operator->() const { return ptr_; }
  T** operator&() { return put(); }
  void reset() {
    if (ptr_) {
      ptr_->Release();
      ptr_ = nullptr;
    }
  }
 private:
  T* ptr_ = nullptr;
};

void copy_string(char* target, size_t target_size, const std::string& source) {
  if (!target || target_size == 0u) {
    return;
  }
  std::memset(target, 0, target_size);
  const size_t count = source.size() < target_size ? source.size() : target_size - 1u;
  std::memcpy(target, source.data(), count);
}

bool looks_like_dualsense_audio(const std::string& name) {
  std::string lowered = name;
  for (char& c : lowered) {
    c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
  }
  return lowered.find("dualsense") != std::string::npos ||
         lowered.find("wireless controller") != std::string::npos ||
         lowered.find("ps5") != std::string::npos;
}

std::string endpoint_name(IMMDevice* device) {
  ComPtr<IPropertyStore> store;
  if (FAILED(device->OpenPropertyStore(STGM_READ, store.put()))) {
    return {};
  }

  PROPVARIANT value;
  PropVariantInit(&value);
  std::string result;
  if (SUCCEEDED(store->GetValue(PKEY_Device_FriendlyName, &value)) && value.vt == VT_LPWSTR) {
    result = ds5_wide_to_utf8(value.pwszVal);
  }
  PropVariantClear(&value);
  return result;
}

std::string endpoint_id(IMMDevice* device) {
  LPWSTR id = nullptr;
  std::string result;
  if (SUCCEEDED(device->GetId(&id)) && id) {
    result = ds5_wide_to_utf8(id);
  }
  CoTaskMemFree(id);
  return result;
}

bool controller_container(const ds5_device_info& info, GUID& container) {
  const std::wstring path = ds5_utf8_to_wide(info.path);
  if (path.empty()) return false;
  HDEVINFO devices = SetupDiCreateDeviceInfoList(nullptr, nullptr);
  if (devices == INVALID_HANDLE_VALUE) return false;
  SP_DEVICE_INTERFACE_DATA interface_info{};
  interface_info.cbSize = sizeof(interface_info);
  SP_DEVINFO_DATA node{};
  node.cbSize = sizeof(node);
  bool found = false;
  if (SetupDiOpenDeviceInterfaceW(devices, path.c_str(), 0, &interface_info)) {
    // The size query also returns the device node associated with this HID interface.
    DWORD bytes = 0;
    SetupDiGetDeviceInterfaceDetailW(devices, &interface_info, nullptr, 0, &bytes, &node);
    const DEVPROPKEY key{PKEY_Device_ContainerId.fmtid, PKEY_Device_ContainerId.pid};
    DEVPROPTYPE type = 0;
    found = GetLastError() == ERROR_INSUFFICIENT_BUFFER &&
            SetupDiGetDevicePropertyW(devices, &node, &key, &type, reinterpret_cast<PBYTE>(&container),
                                      sizeof(container), nullptr, 0) &&
            type == DEVPROP_TYPE_GUID && !IsEqualGUID(container, GUID_NULL);
  }
  SetupDiDestroyDeviceInfoList(devices);
  return found;
}

bool has_container(IMMDevice* endpoint, const GUID& expected) {
  ComPtr<IPropertyStore> store;
  if (FAILED(endpoint->OpenPropertyStore(STGM_READ, store.put()))) return false;
  PROPVARIANT value{};
  const bool matches = SUCCEEDED(store->GetValue(PKEY_Device_ContainerId, &value)) &&
                       value.vt == VT_CLSID && value.puuid && IsEqualGUID(*value.puuid, expected);
  PropVariantClear(&value);
  return matches;
}

ds5_result create_enumerator(ComPtr<IMMDeviceEnumerator>& enumerator) {
  HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator),
                                reinterpret_cast<void**>(enumerator.put()));
  if (FAILED(hr)) {
    ds5_set_last_error_message("Failed to create MMDeviceEnumerator");
    return DS5_E_AUDIO;
  }
  return DS5_OK;
}

ds5_result find_controller_endpoint(const ds5_device_info& info, EDataFlow flow, std::string& id) {
  GUID container{};
  if (!controller_container(info, container)) {
    ds5_set_last_error_message("Cannot identify the USB controller's audio container");
    return DS5_E_NOT_FOUND;
  }
  ComPtr<IMMDeviceEnumerator> enumerator;
  if (create_enumerator(enumerator) != DS5_OK) return DS5_E_AUDIO;
  ComPtr<IMMDeviceCollection> collection;
  UINT count = 0;
  if (FAILED(enumerator->EnumAudioEndpoints(flow, DEVICE_STATE_ACTIVE, collection.put())) ||
      FAILED(collection->GetCount(&count))) {
    ds5_set_last_error_message("Cannot enumerate active audio endpoints");
    return DS5_E_AUDIO;
  }
  for (UINT index = 0; index < count; ++index) {
    ComPtr<IMMDevice> endpoint;
    if (FAILED(collection->Item(index, endpoint.put())) || !has_container(endpoint.get(), container)) continue;
    if (!id.empty()) {
      ds5_set_last_error_message("Multiple audio endpoints match this controller");
      return DS5_E_AUDIO;
    }
    id = endpoint_id(endpoint.get());
  }
  if (id.empty()) {
    ds5_set_last_error_message(flow == eCapture ? "No active microphone for this USB controller"
                                              : "No active speaker for this controller. Check Windows sound settings");
    return DS5_E_NOT_FOUND;
  }
  return DS5_OK;
}

ds5_result get_device_by_id_or_default(IMMDeviceEnumerator* enumerator, const char* endpoint_id_value, EDataFlow flow, ComPtr<IMMDevice>& device) {
  if (endpoint_id_value && endpoint_id_value[0] != '\0') {
    const std::wstring wide_id = ds5_utf8_to_wide(endpoint_id_value);
    if (FAILED(enumerator->GetDevice(wide_id.c_str(), device.put()))) {
      ds5_set_last_error_message("Failed to open requested audio endpoint");
      return DS5_E_AUDIO;
    }
    return DS5_OK;
  }

  if (FAILED(enumerator->GetDefaultAudioEndpoint(flow, eConsole, device.put()))) {
    ds5_set_last_error_message("Failed to open default audio endpoint");
    return DS5_E_AUDIO;
  }
  return DS5_OK;
}

WAVEFORMATEX make_wave_format(const ds5_audio_format* format) {
  WAVEFORMATEX wave{};
  wave.wFormatTag = WAVE_FORMAT_PCM;
  wave.nChannels = format && format->channels ? format->channels : 2;
  wave.nSamplesPerSec = format && format->sample_rate ? format->sample_rate : 48000;
  wave.wBitsPerSample = format && format->bits_per_sample ? format->bits_per_sample : 16;
  wave.nBlockAlign = static_cast<WORD>((wave.nChannels * wave.wBitsPerSample) / 8u);
  wave.nAvgBytesPerSec = wave.nSamplesPerSec * wave.nBlockAlign;
  return wave;
}

bool is_float_format(const WAVEFORMATEX* wave) {
  if (wave->wFormatTag == WAVE_FORMAT_IEEE_FLOAT) {
    return true;
  }
  if (wave->wFormatTag == WAVE_FORMAT_EXTENSIBLE && wave->cbSize >= 22u) {
    const auto* extensible = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(wave);
    return IsEqualGUID(extensible->SubFormat, KSDATAFORMAT_SUBTYPE_IEEE_FLOAT) != FALSE;
  }
  return false;
}

bool is_pcm_format(const WAVEFORMATEX* wave) {
  if (wave->wFormatTag == WAVE_FORMAT_PCM) {
    return true;
  }
  if (wave->wFormatTag == WAVE_FORMAT_EXTENSIBLE && wave->cbSize >= 22u) {
    const auto* extensible = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(wave);
    return IsEqualGUID(extensible->SubFormat, KSDATAFORMAT_SUBTYPE_PCM) != FALSE;
  }
  return false;
}

std::vector<uint8_t> convert_s16_pcm_to_mix(const void* pcm, uint32_t bytes, const ds5_audio_format* input_format, const WAVEFORMATEX* mix_format) {
  if (!pcm || !input_format || !mix_format || input_format->bits_per_sample != 16u ||
      input_format->sample_rate != mix_format->nSamplesPerSec || input_format->channels == 0u ||
      mix_format->nChannels == 0u) {
    return {};
  }

  const auto* source = static_cast<const int16_t*>(pcm);
  const uint32_t input_frame_bytes = input_format->channels * sizeof(int16_t);
  const uint32_t frames = bytes / input_frame_bytes;
  std::vector<uint8_t> converted(static_cast<size_t>(frames) * mix_format->nBlockAlign);

  if (is_float_format(mix_format) && mix_format->wBitsPerSample == 32u) {
    auto* destination = reinterpret_cast<float*>(converted.data());
    for (uint32_t frame = 0; frame < frames; ++frame) {
      for (uint16_t channel = 0; channel < mix_format->nChannels; ++channel) {
        const uint16_t source_channel = std::min<uint16_t>(channel, input_format->channels - 1u);
        destination[frame * mix_format->nChannels + channel] =
            static_cast<float>(source[frame * input_format->channels + source_channel]) / 32768.0f;
      }
    }
    return converted;
  }

  if (is_pcm_format(mix_format) && mix_format->wBitsPerSample == 16u) {
    auto* destination = reinterpret_cast<int16_t*>(converted.data());
    for (uint32_t frame = 0; frame < frames; ++frame) {
      for (uint16_t channel = 0; channel < mix_format->nChannels; ++channel) {
        const uint16_t source_channel = std::min<uint16_t>(channel, input_format->channels - 1u);
        destination[frame * mix_format->nChannels + channel] =
            source[frame * input_format->channels + source_channel];
      }
    }
    return converted;
  }

  return {};
}

}  // namespace

ds5_result ds5_audio_enumerate_endpoints(ds5_context* context, ds5_audio_endpoint* endpoints, uint32_t capacity, uint32_t* count) {
  (void)context;
  if (!count) {
    ds5_set_last_error_message("ds5_audio_enumerate_endpoints requires count");
    return DS5_E_INVALID_ARGUMENT;
  }

  ComInit com;
  if (FAILED(com.hr())) {
    ds5_set_last_error_message("Failed to initialize COM for audio enumeration");
    return DS5_E_AUDIO;
  }

  ComPtr<IMMDeviceEnumerator> enumerator;
  ds5_result result = create_enumerator(enumerator);
  if (result != DS5_OK) {
    return result;
  }

  std::vector<ds5_audio_endpoint> found;
  for (EDataFlow flow : {eRender, eCapture}) {
    ComPtr<IMMDeviceCollection> collection;
    if (FAILED(enumerator->EnumAudioEndpoints(flow, DEVICE_STATE_ACTIVE, collection.put()))) {
      continue;
    }

    UINT device_count = 0;
    collection->GetCount(&device_count);
    for (UINT i = 0; i < device_count; ++i) {
      ComPtr<IMMDevice> device;
      if (FAILED(collection->Item(i, device.put()))) {
        continue;
      }
      const std::string name = endpoint_name(device.get());
      if (!looks_like_dualsense_audio(name)) {
        continue;
      }

      ds5_audio_endpoint endpoint{};
      ds5_audio_endpoint_init(&endpoint);
      endpoint.is_capture = flow == eCapture ? 1u : 0u;
      copy_string(endpoint.id, sizeof(endpoint.id), endpoint_id(device.get()));
      copy_string(endpoint.name, sizeof(endpoint.name), name);
      found.push_back(endpoint);
    }
  }

  *count = static_cast<uint32_t>(found.size());
  if (!endpoints || capacity < found.size()) {
    return found.empty() ? DS5_OK : DS5_E_INSUFFICIENT_BUFFER;
  }
  for (size_t i = 0; i < found.size(); ++i) {
    if (!ds5_validate_struct(endpoints[i].size, endpoints[i].version, sizeof(ds5_audio_endpoint))) {
      ds5_set_last_error_message("ds5_audio_enumerate_endpoints received an uninitialized endpoint entry");
      return DS5_E_INVALID_ARGUMENT;
    }
    endpoints[i] = found[i];
  }
  return DS5_OK;
}

ds5_result ds5_haptic_source::render(uint8_t* output, bool floating, uint32_t& frames) const {
  int16_t stereo[2 * block_frames]{};
  const auto capacity = std::min(frames, block_frames);
  try {
    frames = callback(stereo, capacity, user);
  } catch (...) {
    return DS5_E_AUDIO;
  }
  if (frames > capacity) return DS5_E_INVALID_ARGUMENT;
  int16_t quad[4 * block_frames];
  ds5_fill_controller_pcm(ds5_audio_target::haptics, stereo, frames, quad);
  if (floating) {
    float mix[4 * block_frames];
    for (uint32_t i = 0; i < frames * 4; ++i) mix[i] = quad[i] / 32768.0f;
    std::memcpy(output, mix, frames * 4 * sizeof(float));
  } else {
    std::memcpy(output, quad, frames * 4 * sizeof(int16_t));
  }
  return DS5_OK;
}

static ds5_result play_pcm(const char* endpoint_id_value, const void* pcm, uint32_t bytes,
                           const ds5_audio_format* format, const std::atomic<bool>* cancel, bool require_quad = false,
                           const std::atomic<int>* jack = nullptr, ds5_haptic_source stream = {}) {
  if (!stream.callback && (!pcm || bytes == 0u)) {
    ds5_set_last_error_message("ds5_audio_play_pcm requires PCM data");
    return DS5_E_INVALID_ARGUMENT;
  }
  if (format && !ds5_validate_struct(format->size, format->version, sizeof(ds5_audio_format))) {
    ds5_set_last_error_message("ds5_audio_play_pcm received an uninitialized audio format");
    return DS5_E_INVALID_ARGUMENT;
  }

  ComInit com;
  if (FAILED(com.hr())) {
    ds5_set_last_error_message("Failed to initialize COM for audio playback");
    return DS5_E_AUDIO;
  }

  ComPtr<IMMDeviceEnumerator> enumerator;
  ds5_result result = create_enumerator(enumerator);
  if (result != DS5_OK) return result;

  ComPtr<IMMDevice> device;
  result = get_device_by_id_or_default(enumerator.get(), endpoint_id_value, eRender, device);
  if (result != DS5_OK) return result;

  ComPtr<IAudioClient> audio_client;
  if (FAILED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(audio_client.put())))) {
    ds5_set_last_error_message("Failed to activate IAudioClient");
    return DS5_E_AUDIO;
  }

  WAVEFORMATEX requested_wave = make_wave_format(format);
  WAVEFORMATEX* mix_wave_ptr = nullptr;
  if (FAILED(audio_client->GetMixFormat(&mix_wave_ptr)) || !mix_wave_ptr) {
    ds5_set_last_error_message("Failed to query audio mix format");
    return DS5_E_AUDIO;
  }

  if (require_quad && (mix_wave_ptr->nChannels != 4 || mix_wave_ptr->nSamplesPerSec != 48000)) {
    CoTaskMemFree(mix_wave_ptr);
    ds5_set_last_error_message("Waveform haptics require a four-channel 48 kHz USB audio endpoint");
    return DS5_E_DEVICE_CAPABILITY;
  }
  WAVEFORMATEX* wave_to_use = &requested_wave;
  WAVEFORMATEX* closest = nullptr;
  HRESULT support = audio_client->IsFormatSupported(AUDCLNT_SHAREMODE_SHARED, &requested_wave, &closest);
  CoTaskMemFree(closest);
  std::vector<uint8_t> converted;
  const void* playback_pcm = pcm;
  uint32_t playback_bytes = bytes;

  const bool floating = is_float_format(mix_wave_ptr) && mix_wave_ptr->wBitsPerSample == 32;
  if (stream.callback) {
    const bool pcm16 = is_pcm_format(mix_wave_ptr) && mix_wave_ptr->wBitsPerSample == 16;
    if ((!floating && !pcm16) || mix_wave_ptr->nBlockAlign != (floating ? 16 : 8)) {
      CoTaskMemFree(mix_wave_ptr);
      ds5_set_last_error_message("Haptic streaming requires float32 or PCM16 quad output");
      return DS5_E_DEVICE_CAPABILITY;
    }
    wave_to_use = mix_wave_ptr;
  } else if (require_quad || support != S_OK) {
    converted = convert_s16_pcm_to_mix(pcm, bytes, format, mix_wave_ptr);
    if (converted.empty()) {
      CoTaskMemFree(mix_wave_ptr);
      ds5_set_last_error_message("Audio endpoint mix format is incompatible with supplied PCM format");
      return DS5_E_AUDIO;
    }
    wave_to_use = mix_wave_ptr;
    playback_pcm = converted.data();
    playback_bytes = static_cast<uint32_t>(converted.size());
  }

  REFERENCE_TIME buffer_duration = stream.callback ? 300000 : 10000000;
  if (FAILED(audio_client->Initialize(AUDCLNT_SHAREMODE_SHARED, 0, buffer_duration, 0, wave_to_use, nullptr))) {
    CoTaskMemFree(mix_wave_ptr);
    ds5_set_last_error_message("Failed to initialize audio playback format");
    return DS5_E_AUDIO;
  }

  ComPtr<IAudioRenderClient> render_client;
  if (FAILED(audio_client->GetService(__uuidof(IAudioRenderClient), reinterpret_cast<void**>(render_client.put())))) {
    CoTaskMemFree(mix_wave_ptr);
    ds5_set_last_error_message("Failed to acquire IAudioRenderClient");
    return DS5_E_AUDIO;
  }

  UINT32 buffer_frames = 0;
  if (FAILED(audio_client->GetBufferSize(&buffer_frames)) || !buffer_frames) {
    CoTaskMemFree(mix_wave_ptr);
    ds5_set_last_error_message("Cannot get audio output buffer size");
    return DS5_E_AUDIO;
  }
  const uint8_t* source = static_cast<const uint8_t*>(playback_pcm);
  uint32_t remaining = playback_bytes;
  const uint32_t frame_bytes = wave_to_use->nBlockAlign;
  if (!frame_bytes || !wave_to_use->nSamplesPerSec || remaining % frame_bytes != 0u) {
    CoTaskMemFree(mix_wave_ptr);
    ds5_set_last_error_message("Playback requires complete PCM frames and a valid sample rate");
    return DS5_E_INVALID_ARGUMENT;
  }

  if (cancel && cancel->load()) {
    CoTaskMemFree(mix_wave_ptr);
    return DS5_OK;
  }
  if (FAILED(audio_client->Start())) {
    CoTaskMemFree(mix_wave_ptr);
    ds5_set_last_error_message("Failed to start audio playback");
    return DS5_E_AUDIO;
  }

  const auto finish = [&](ds5_result status, const char* message) {
    audio_client->Stop();
    CoTaskMemFree(mix_wave_ptr);
    if (status != DS5_OK) ds5_set_last_error_message(message);
    return status;
  };
  const auto expected_ms = (uint64_t{playback_bytes} / frame_bytes * 1000u) / wave_to_use->nSamplesPerSec;
  auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(expected_ms + 1000u);
  uint8_t block[ds5_haptic_source::block_frames * 4 * sizeof(float)];
  while (remaining > 0u || stream.callback) {
    if (cancel && cancel->load()) return finish(DS5_OK, "");
    if (jack && !(jack->load() & DS5_JACK_HEADPHONES)) return finish(DS5_E_NOT_FOUND, "Headphones unplugged");
    UINT32 padding = 0;
    if (FAILED(audio_client->GetCurrentPadding(&padding)) || padding > buffer_frames) {
      return finish(DS5_E_AUDIO, "Audio output became unavailable");
    }
    if (std::chrono::steady_clock::now() >= deadline) return finish(DS5_E_TIMEOUT, "Audio playback timed out");
    UINT32 available_frames = buffer_frames - padding;
    if (available_frames == 0u) {
      std::this_thread::sleep_for(std::chrono::milliseconds(4));
      continue;
    }

    UINT32 frames_to_write = std::min<UINT32>(available_frames, remaining / frame_bytes);
    if (stream.callback) {
      frames_to_write = available_frames;
      const auto status = stream.render(block, floating, frames_to_write);
      if (status != DS5_OK) return finish(status, "Haptic callback failed or exceeded its frame capacity");
      if (!frames_to_write) break;
      source = block;
      remaining = frames_to_write * frame_bytes;
      deadline = std::chrono::steady_clock::now() + std::chrono::seconds(1);
    }
    BYTE* destination = nullptr;
    if (FAILED(render_client->GetBuffer(frames_to_write, &destination))) {
      return finish(DS5_E_AUDIO, "Failed to acquire audio render buffer");
    }
    const uint32_t copy_bytes = frames_to_write * frame_bytes;
    std::memcpy(destination, source, copy_bytes);
    if (FAILED(render_client->ReleaseBuffer(frames_to_write, 0))) {
      return finish(DS5_E_AUDIO, "Failed to submit audio render buffer");
    }
    source += copy_bytes;
    remaining -= copy_bytes;
  }

  // Shared-mode render clients queue data faster than the endpoint can play it.
  // Wait for the queued frames to drain before Stop(), otherwise short tones can
  // be discarded before the DualSense speaker makes an audible sound.
  while (std::chrono::steady_clock::now() < deadline) {
    if (cancel && cancel->load()) return finish(DS5_OK, "");
    if (jack && !(jack->load() & DS5_JACK_HEADPHONES)) return finish(DS5_E_NOT_FOUND, "Headphones unplugged");
    UINT32 padding = 0;
    if (FAILED(audio_client->GetCurrentPadding(&padding))) return finish(DS5_E_AUDIO, "Audio output disconnected");
    if (padding == 0u) return finish(DS5_OK, "");
    std::this_thread::sleep_for(std::chrono::milliseconds(8));
  }
  return finish(DS5_E_TIMEOUT, "Audio output did not drain");
}

ds5_result ds5_audio_play_pcm(ds5_context*, const char* id, const void* pcm, uint32_t bytes,
                              const ds5_audio_format* format) {
  return play_pcm(id, pcm, bytes, format, nullptr);
}

static ds5_result validate_clip(ds5_device* device, const int16_t* samples, uint32_t frames,
                                ds5_haptic_source stream = {}) {
  if (!device || (!stream.callback && (!samples || !frames || frames > UINT32_MAX / (4u * sizeof(float))))) {
    ds5_set_last_error_message("Controller playback requires a device and a valid PCM buffer");
    return DS5_E_INVALID_ARGUMENT;
  }
  if (device->info.transport != DS5_TRANSPORT_USB) {
    ds5_set_last_error_message("Controller playback requires USB");
    return DS5_E_UNSUPPORTED_TRANSPORT;
  }
  return DS5_OK;
}

void ds5_fill_controller_pcm(ds5_audio_target target, const int16_t* samples, uint32_t frames, int16_t* quad) {
  const bool haptics = target == ds5_audio_target::haptics;
  for (uint32_t frame = 0; frame < frames; ++frame) {
    const bool headphones = target == ds5_audio_target::headphones;
    quad[4 * frame] = headphones ? samples[2 * frame] : 0;
    quad[4 * frame + 1] = headphones ? samples[2 * frame + 1] : (haptics ? 0 : samples[frame]);
    quad[4 * frame + 2] = haptics ? samples[2 * frame] : 0;
    quad[4 * frame + 3] = haptics ? samples[2 * frame + 1] : 0;
  }
}

static ds5_result require_headphones(ds5_device* device) {
  uint32_t flags = 0;
  const auto status = ds5_get_jack_status(device, &flags);
  if (status != DS5_OK) return status;
  if (flags & DS5_JACK_HEADPHONES) return DS5_OK;
  ds5_set_last_error_message("Plug headphones into this controller and poll a new input report");
  return DS5_E_NOT_FOUND;
}

static ds5_result play_controller_pcm(ds5_device* device, ds5_audio_target target, const int16_t* samples,
                                      uint32_t frame_count, const std::atomic<bool>* cancel, ds5_haptic_source stream = {}) {
  if (cancel && cancel->load()) return DS5_OK;
  ComInit com;
  if (FAILED(com.hr())) {
    ds5_set_last_error_message("Failed to initialize COM for controller playback");
    return DS5_E_AUDIO;
  }
  std::string id;
  const auto lookup = find_controller_endpoint(device->info, eRender, id);
  if (lookup != DS5_OK) return lookup;

  const bool haptics = target == ds5_audio_target::haptics;
  const bool headphones = target == ds5_audio_target::headphones;
  std::unique_lock<std::mutex> route_lock(device->audio_route, std::defer_lock);
  if (!haptics && !route_lock.try_lock()) {
    ds5_set_last_error_message("Another clip is using the controller audio output");
    return DS5_E_AUDIO;
  }
  std::vector<int16_t> frames(frame_count * 4u);
  ds5_fill_controller_pcm(target, samples, frame_count, frames.data());
  auto route = ds5_internal_build_usb_output_report(nullptr);
  if (headphones) {
    const auto connected = require_headphones(device);
    if (connected != DS5_OK) return connected;
    route = ds5_internal_build_headphones_report();
  } else if (!haptics) {
    route = ds5_internal_build_speaker_report();
  }
  {
    std::lock_guard<std::mutex> lock(device->mutex);
    if (cancel && cancel->load()) return DS5_OK;
    const auto result = ds5_send_raw_output_report(device, route.bytes, route.size);
    if (result != DS5_OK) return result;
  }
  ds5_audio_format format{};
  ds5_audio_format_init(&format, 48000, 4, 16);
  return play_pcm(id.c_str(), frames.data(), static_cast<uint32_t>(frames.size() * sizeof(int16_t)),
                  &format, cancel, haptics, headphones ? &device->jack_flags : nullptr, stream);
}

ds5_result ds5_play_speaker_pcm(ds5_device* device, const int16_t* mono, uint32_t sample_count) {
  const auto result = validate_clip(device, mono, sample_count);
  if (result != DS5_OK) return result;
  return play_controller_pcm(device, ds5_audio_target::speaker, mono, sample_count, nullptr);
}

static ds5_result start_playback(ds5_device* device, ds5_audio_target target, const int16_t* samples, uint32_t count,
                                 ds5_haptic_source stream = {}) {
  const auto valid = validate_clip(device, samples, count, stream);
  if (valid != DS5_OK) return valid;
  if (target == ds5_audio_target::headphones) {
    const auto connected = require_headphones(device);
    if (connected != DS5_OK) return connected;
  }
  const bool haptics = target == ds5_audio_target::haptics;
  auto& clip = haptics ? device->haptics : device->speaker;
  std::lock_guard<std::mutex> lock(clip.mutex);
  if (clip.running) {
    ds5_set_last_error_message("Playback already active. Stop it before starting another clip");
    return DS5_E_AUDIO;
  }
  if (clip.worker.joinable()) clip.worker.join();
  clip.cancel = false;
  {
    std::lock_guard<std::mutex> output_lock(device->mutex);
    std::lock_guard<std::mutex> effect_lock(device->effects.mutex);
    if (haptics && (device->effects.count || device->output.left_rumble || device->output.right_rumble)) {
      ds5_set_last_error_message("Stop classic rumble before starting waveform haptics");
      return DS5_E_AUDIO;
    }
    clip.running = true;
  }
  clip.error.clear();
  clip.result = DS5_OK;
  try {
    std::vector<int16_t> copy;
    if (!stream.callback) copy.assign(samples, samples + count * (target == ds5_audio_target::speaker ? 1u : 2u));
    clip.worker = std::thread([&clip, device, target, count, stream, pcm = std::move(copy)] {
      try {
        clip.result = play_controller_pcm(device, target, pcm.data(), count, &clip.cancel, stream);
        if (clip.result != DS5_OK) clip.error = ds5_get_last_error();
      } catch (...) {
        clip.result = DS5_E_AUDIO;
      }
      // Publish the result before status queries can read it or the next request can reuse it.
      clip.running = false;
    });
  } catch (...) {
    clip.running = false;
    ds5_set_last_error_message("Cannot allocate audio samples or launch the playback thread");
    return DS5_E_AUDIO;
  }
  return DS5_OK;
}

ds5_result ds5_play_speaker_pcm_async(ds5_device* device, const int16_t* mono, uint32_t sample_count) {
  return start_playback(device, ds5_audio_target::speaker, mono, sample_count);
}

ds5_result ds5_play_headphones_pcm_async(ds5_device* device, const int16_t* stereo, uint32_t frame_count) {
  return start_playback(device, ds5_audio_target::headphones, stereo, frame_count);
}

ds5_result ds5_play_haptics_pcm_async(ds5_device* device, const int16_t* stereo, uint32_t frame_count) {
  return start_playback(device, ds5_audio_target::haptics, stereo, frame_count);
}

ds5_result ds5_haptics_stream_start(ds5_device* device, ds5_haptics_callback callback, void* user_data) {
  return start_playback(device, ds5_audio_target::haptics, nullptr, 0, {callback, user_data});
}

static ds5_result playback_status(ds5_device* device, ds5_audio_target target, uint32_t* playing) {
  if (!device || !playing) {
    ds5_set_last_error_message("Playback status requires a device and playing output");
    return DS5_E_INVALID_ARGUMENT;
  }
  auto& clip = target == ds5_audio_target::haptics ? device->haptics : device->speaker;
  std::lock_guard<std::mutex> lock(clip.mutex);
  *playing = clip.running ? 1u : 0u;
  if (*playing) return DS5_OK;
  if (clip.result != DS5_OK) ds5_set_last_error_message(clip.error.empty() ? "Audio playback failed" : clip.error);
  return clip.result;
}

ds5_result ds5_speaker_status(ds5_device* device, uint32_t* playing) {
  return playback_status(device, ds5_audio_target::speaker, playing);
}

ds5_result ds5_haptics_status(ds5_device* device, uint32_t* playing) {
  return playback_status(device, ds5_audio_target::haptics, playing);
}

static void stop_playback(ds5_playback& clip) {
  std::lock_guard<std::mutex> lock(clip.mutex);
  clip.cancel = true;
  if (clip.worker.joinable()) clip.worker.join();
}

void ds5_stop_speaker(ds5_device* device) {
  if (device) stop_playback(device->speaker);
}

void ds5_stop_haptics(ds5_device* device) {
  if (device) stop_playback(device->haptics);
}

namespace {
struct capture_request {
  ds5_device_info controller{};
  std::string endpoint;
  ds5_audio_format format{};
  ds5_audio_capture_callback callback;
  void* user;
};

ds5_result open_capture(capture_request& request, ComPtr<IAudioClient>& client, ComPtr<IAudioCaptureClient>& input) {
  if (request.controller.transport == DS5_TRANSPORT_USB) {
    const auto match = find_controller_endpoint(request.controller, eCapture, request.endpoint);
    if (match != DS5_OK) return match;
  }
  ComPtr<IMMDeviceEnumerator> enumerator;
  if (create_enumerator(enumerator) != DS5_OK) return DS5_E_AUDIO;
  ComPtr<IMMDevice> endpoint;
  if (get_device_by_id_or_default(enumerator.get(), request.endpoint.c_str(), eCapture, endpoint) != DS5_OK) {
    return DS5_E_AUDIO;
  }
  if (FAILED(endpoint->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(client.put())))) {
    ds5_set_last_error_message("Cannot open microphone. Check Windows microphone permissions");
    return DS5_E_AUDIO;
  }
  const auto wave = make_wave_format(&request.format);
  if (FAILED(client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM, 1000000, 0, &wave, nullptr))) {
    ds5_set_last_error_message("Cannot initialize microphone. Check permissions and PCM format");
    return DS5_E_AUDIO;
  }
  if (FAILED(client->GetService(__uuidof(IAudioCaptureClient), reinterpret_cast<void**>(input.put()))) ||
      FAILED(client->Start())) {
    ds5_set_last_error_message("Cannot start microphone capture");
    return DS5_E_AUDIO;
  }
  return DS5_OK;
}

bool capture_packets(ds5_audio_capture* state, IAudioCaptureClient* input, const capture_request& request) {
  const auto frame_bytes = make_wave_format(&request.format).nBlockAlign;
  std::vector<uint8_t> silence;
  while (state->running) {
    UINT32 frames = 0;
    if (FAILED(input->GetNextPacketSize(&frames))) return false;
    if (!frames) {
      std::this_thread::sleep_for(std::chrono::milliseconds(4));
      continue;
    }
    BYTE* samples = nullptr;
    DWORD flags = 0;
    const HRESULT result = input->GetBuffer(&samples, &frames, &flags, nullptr, nullptr);
    if (result == AUDCLNT_S_BUFFER_EMPTY) continue;
    if (FAILED(result)) return false;
    const uint32_t bytes = frames * frame_bytes;
    if (flags & AUDCLNT_BUFFERFLAGS_SILENT) {
      silence.resize(bytes);
      samples = silence.data();
    }
    if (samples && frames && state->running) request.callback(samples, bytes, &request.format, request.user);
    if (FAILED(input->ReleaseBuffer(frames))) return false;
  }
  return true;
}

struct capture_startup {
  ds5_result result;
  std::string error;
};

void capture_worker(ds5_audio_capture* state, capture_request request, std::promise<capture_startup> ready) {
  try {
    ComInit com;
    if (FAILED(com.hr())) {
      ready.set_value({DS5_E_AUDIO, "Cannot initialize COM for capture"});
      return;
    }
    ComPtr<IAudioClient> client;
    ComPtr<IAudioCaptureClient> input;
    const auto result = open_capture(request, client, input);
    if (result != DS5_OK) {
      ready.set_value({result, ds5_get_last_error()});
      return;
    }
    state->running = true;
    ready.set_value({DS5_OK, {}});
    if (!capture_packets(state, input.get(), request)) state->failed = true;
    client->Stop();
  } catch (...) {
    state->failed = true;
  }
}

ds5_result start_capture(const ds5_device_info* controller, const char* endpoint, const ds5_audio_format* format,
                         ds5_audio_capture_callback callback, void* user, ds5_audio_capture** capture) {
  if (capture) *capture = nullptr;
  if (!capture || !callback || (format && !ds5_validate_struct(format->size, format->version, sizeof(*format)))) {
    ds5_set_last_error_message("Capture requires a callback, handle output and valid format");
    return DS5_E_INVALID_ARGUMENT;
  }
  std::unique_ptr<ds5_audio_capture> state;
  try {
    capture_request request{};
    if (controller) request.controller = *controller;
    if (endpoint) request.endpoint = endpoint;
    request.callback = callback;
    request.user = user;
    ds5_audio_format_init(&request.format, format ? format->sample_rate : 48000,
                          format && format->channels ? format->channels : 1, format ? format->bits_per_sample : 16);
    state = std::make_unique<ds5_audio_capture>();
    std::promise<capture_startup> ready;
    auto started = ready.get_future();
    state->worker = std::thread(capture_worker, state.get(), std::move(request), std::move(ready));
    const auto status = started.get();
    if (status.result != DS5_OK) {
      state->worker.join();
      ds5_set_last_error_message(status.error);
      return status.result;
    }
    *capture = state.release();
    return DS5_OK;
  } catch (...) {
    if (state && state->worker.joinable()) {
      state->running = false;
      state->worker.join();
    }
    ds5_set_last_error_message("Cannot start capture worker");
    return DS5_E_AUDIO;
  }
}
}  // namespace

ds5_result ds5_microphone_start(ds5_device* device, ds5_audio_capture_callback callback, void* user,
                                 ds5_audio_capture** capture) {
  if (capture) *capture = nullptr;
  if (!device) {
    ds5_set_last_error_message("Microphone capture requires a device");
    return DS5_E_INVALID_ARGUMENT;
  }
  if (device->info.transport != DS5_TRANSPORT_USB) {
    ds5_set_last_error_message("Controller microphone requires USB");
    return DS5_E_UNSUPPORTED_TRANSPORT;
  }
  return start_capture(&device->info, nullptr, nullptr, callback, user, capture);
}

ds5_result ds5_audio_capture_start(ds5_context*, const char* endpoint, const ds5_audio_format* format,
                                   ds5_audio_capture_callback callback, void* user, ds5_audio_capture** capture) {
  return start_capture(nullptr, endpoint, format, callback, user, capture);
}

ds5_result ds5_audio_capture_status(ds5_audio_capture* capture) {
  if (!capture) {
    ds5_set_last_error_message("Missing capture handle");
    return DS5_E_INVALID_ARGUMENT;
  }
  if (capture->failed) {
    ds5_set_last_error_message("Microphone capture stopped. Check the device and reopen capture");
    return DS5_E_AUDIO;
  }
  return DS5_OK;
}

void ds5_audio_capture_stop(ds5_audio_capture* capture) {
  if (!capture) {
    return;
  }
  capture->running = false;
  if (capture->worker.joinable()) {
    capture->worker.join();
  }
  delete capture;
}
