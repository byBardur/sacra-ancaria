#pragma once
#include <windows.h>
#include <mfmediaengine.h>

#include <atomic>

// What Media Foundation's Media Engine says about the film it plays, from its worker threads.
class MediaEvents final : public IMFMediaEngineNotify
{
public:
    std::atomic<bool> ended{false};
    std::atomic<HRESULT> error{S_OK};

    STDMETHOD(QueryInterface)(REFIID riid, void** out) override
    {
        if (!out)
        {
            return E_POINTER;
        }
        if (riid == IID_IUnknown || riid == __uuidof(IMFMediaEngineNotify))
        {
            *out = static_cast<IMFMediaEngineNotify*>(this);
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }

    STDMETHOD_(ULONG, AddRef)() override
    {
        return static_cast<ULONG>(InterlockedIncrement(&m_refs));
    }

    STDMETHOD_(ULONG, Release)() override
    {
        const LONG refs = InterlockedDecrement(&m_refs);
        if (refs == 0)
        {
            delete this;
        }
        return static_cast<ULONG>(refs);
    }

    STDMETHOD(EventNotify)(DWORD event, DWORD_PTR, DWORD param2) override
    {
        if (event == MF_MEDIA_ENGINE_EVENT_ENDED)
        {
            ended = true;
        }
        else if (event == MF_MEDIA_ENGINE_EVENT_ERROR)
        {
            error = FAILED(static_cast<HRESULT>(param2)) ? static_cast<HRESULT>(param2) : E_FAIL;
        }
        return S_OK;
    }

private:
    volatile LONG m_refs = 1;
};
