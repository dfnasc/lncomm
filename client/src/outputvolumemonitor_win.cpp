#include "outputvolumemonitor.h"

#include <QString>

#include <atomic>
#include <mutex>

#include <windows.h>

#include <endpointvolume.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;

namespace {

// O Windows chama OnNotify() em uma thread própria e pode manter uma referência
// a este objeto. Por isso, ele tem contagem de referências e é desligado do
// monitor por detach() antes que o monitor deixe de existir.
class VolumeCallback final : public IAudioEndpointVolumeCallback
{
public:
    VolumeCallback(OutputVolumeMonitor* monitor, float level, bool muted)
        : monitor_(monitor)
        , level_(level)
        , muted_(muted)
    {
    }

    void detach()
    {
        const std::lock_guard lock(mutex_);
        monitor_ = nullptr;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return ++references_; }

    ULONG STDMETHODCALLTYPE Release() override
    {
        const ULONG count = --references_;
        if (count == 0)
            delete this;
        return count;
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** object) override
    {
        if (!object)
            return E_POINTER;
        if (id != __uuidof(IUnknown) && id != __uuidof(IAudioEndpointVolumeCallback)) {
            *object = nullptr;
            return E_NOINTERFACE;
        }
        *object = static_cast<IAudioEndpointVolumeCallback*>(this);
        AddRef();
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE OnNotify(AUDIO_VOLUME_NOTIFICATION_DATA* data) override
    {
        if (!data)
            return E_POINTER;
        const std::lock_guard lock(mutex_);
        const bool muted = data->bMuted != FALSE;
        // O Windows também avisa quando o valor definido é igual ao atual.
        if (!monitor_ || (data->fMasterVolume == level_ && muted == muted_))
            return S_OK;
        level_ = data->fMasterVolume;
        muted_ = muted;
        QMetaObject::invokeMethod(monitor_, &OutputVolumeMonitor::volumeChanged,
                                  Qt::QueuedConnection);
        return S_OK;
    }

private:
    ~VolumeCallback() = default; // destruído apenas por Release()

    std::atomic<ULONG> references_ = 1;
    std::mutex mutex_;
    OutputVolumeMonitor* monitor_;
    float level_;
    bool muted_;
};

} // namespace

struct OutputVolumeMonitor::Private {
    HRESULT comResult = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    ComPtr<IAudioEndpointVolume> volume;
    ComPtr<VolumeCallback> callback;

    ~Private()
    {
        stop();
        if (SUCCEEDED(comResult))
            CoUninitialize();
    }

    void stop()
    {
        // detach() vem antes, sem manter o bloqueio durante o cancelamento, que
        // pode esperar por uma chamada em andamento.
        if (callback)
            callback->detach();
        if (volume && callback)
            volume->UnregisterControlChangeNotify(callback.Get());
        callback.Reset();
        volume.Reset();
    }
};

OutputVolumeMonitor::OutputVolumeMonitor(QObject* parent)
    : QObject(parent)
    , d_(std::make_unique<Private>())
{
}

OutputVolumeMonitor::~OutputVolumeMonitor() = default;

void OutputVolumeMonitor::setDevice(const QByteArray& id)
{
    d_->stop();
    if (id.isEmpty())
        return;

    // No Windows, o id usado pelo Qt é o do próprio sistema. Se algo falhar, só
    // o aviso deixa de funcionar; o áudio não é afetado.
    const std::wstring name = QString::fromUtf8(id).toStdWString();
    ComPtr<IMMDeviceEnumerator> enumerator;
    ComPtr<IMMDevice> device;
    ComPtr<IAudioEndpointVolume> volume;
    float level = 0;
    BOOL muted = FALSE;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                __uuidof(IMMDeviceEnumerator),
                                reinterpret_cast<void**>(enumerator.GetAddressOf())))
        || FAILED(enumerator->GetDevice(name.c_str(), device.GetAddressOf()))
        || FAILED(device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr,
                                   reinterpret_cast<void**>(volume.GetAddressOf())))
        || FAILED(volume->GetMasterVolumeLevelScalar(&level)) || FAILED(volume->GetMute(&muted))) {
        return;
    }

    ComPtr<VolumeCallback> callback;
    callback.Attach(new VolumeCallback(this, level, muted != FALSE));
    if (FAILED(volume->RegisterControlChangeNotify(callback.Get())))
        return;
    d_->volume = volume;
    d_->callback = callback;
}
