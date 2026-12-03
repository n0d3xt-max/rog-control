#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <vector>
#include "apo_ifaces.h"

#pragma pack(push, 1)
struct MsgHeader {
    uint32_t type;   // 1 = AUDIO, 2 = SET_BLOB, 3 = QUIT, 4 = SET_PROP
    uint32_t length; // payload bytes
};
struct PropMsg {
    uint32_t pid;
    uint32_t value;
};
#pragma pack(pop)

static const char *REG_PROPS =
    "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\MMDevices\\Audio\\Render\\{6644c057-2504-417f-b1d9-a2d080971729}\\Properties";
static const char *REG_FXPROPS =
    "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\MMDevices\\Audio\\Render\\{6644c057-2504-417f-b1d9-a2d080971729}\\FxProperties";
static const char *REG_FXSUB =
    "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\MMDevices\\Audio\\Render\\{6644c057-2504-417f-b1d9-a2d080971729}\\FxProperties\\{0189334B-B545-4D94-8534-F9ACA1535AF1}";

static const WCHAR DEV_ID_W[] = {
    '{','0','.','0','.','0','.','0','0','0','0','0','0','0','0','}','.','{',
    '6','6','4','4','c','0','5','7','-','2','5','0','4','-','4','1','7','f','-',
    'b','1','d','9','-','a','2','d','0','8','0','9','7','1','7','2','9','}', 0
};
static const WCHAR EP_GUID_W[] = {
    '{','6','6','4','4','c','0','5','7','-','2','5','0','4','-','4','1','7','f','-',
    'b','1','d','9','-','a','2','d','0','8','0','9','7','1','7','2','9','}', 0
};

class WorkerPropertyStore : public IPropertyStore {
    LONG ref_ = 1;
public:
    WorkerPropertyStore() {}
    ~WorkerPropertyStore() {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppv) override {
        if (!ppv) return E_POINTER;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IPropertyStore)) {
            *ppv = static_cast<IPropertyStore*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = NULL;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&ref_); }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG r = InterlockedDecrement(&ref_);
        if (r == 0) delete this;
        return r;
    }
    HRESULT STDMETHODCALLTYPE GetCount(DWORD *cProps) override {
        if (cProps) *cProps = 0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetAt(DWORD, PROPERTYKEY *) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetValue(REFPROPERTYKEY key, PROPVARIANT *pv) override {
        if (pv) {
            PropVariantInit(pv);
            if (key.fmtid.Data1 == 0x1da5d803 && key.pid == 4) {
                pv->vt = VT_LPWSTR;
                pv->pwszVal = (LPWSTR)CoTaskMemAlloc(sizeof(EP_GUID_W));
                memcpy(pv->pwszVal, EP_GUID_W, sizeof(EP_GUID_W));
            } else if (key.fmtid.Data1 == 0x1da5d803 && key.pid == 5) {
                pv->vt = VT_UI4;
                pv->ulVal = 0;
            } else if (key.fmtid.Data1 == 0xa44531ef && (key.pid == 2 || key.pid == 3)) {
                pv->vt = VT_UI4;
                pv->ulVal = 1;
            }
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetValue(REFPROPERTYKEY, REFPROPVARIANT) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE Commit() override { return S_OK; }
};

class WorkerAudioMediaType : public IAudioMediaType {
    LONG ref_ = 1;
    WAVEFORMATEXTENSIBLE wf_{};
    UNCOMPRESSEDAUDIOFORMAT uaf_{};
public:
    WorkerAudioMediaType(DWORD sampleRate, DWORD channels) {
        wf_.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
        wf_.Format.nChannels = (WORD)channels;
        wf_.Format.nSamplesPerSec = sampleRate;
        wf_.Format.wBitsPerSample = 32;
        wf_.Format.nBlockAlign = (WORD)(channels * 4);
        wf_.Format.nAvgBytesPerSec = sampleRate * wf_.Format.nBlockAlign;
        wf_.Format.cbSize = sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX);
        wf_.Samples.wValidBitsPerSample = 32;
        wf_.dwChannelMask = (channels == 2) ? 0x3 : 0x63F;
        wf_.SubFormat = KSDATAFORMAT_SUBTYPE_IEEE_FLOAT_LOCAL;

        uaf_.guidFormatType = KSDATAFORMAT_SUBTYPE_IEEE_FLOAT_LOCAL;
        uaf_.dwSamplesPerFrame = channels;
        uaf_.dwBytesPerSampleContainer = 4;
        uaf_.dwValidBitsPerSample = 32;
        uaf_.fFramesPerSecond = (FLOAT)sampleRate;
        uaf_.dwChannelMask = wf_.dwChannelMask;
    }
    ~WorkerAudioMediaType() {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppv) override {
        if (!ppv) return E_POINTER;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IAudioMediaType)) {
            *ppv = static_cast<IAudioMediaType*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = NULL;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&ref_); }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG r = InterlockedDecrement(&ref_);
        if (r == 0) delete this;
        return r;
    }
    HRESULT STDMETHODCALLTYPE IsCompressedFormat(BOOL *pfCompressed) override {
        if (pfCompressed) *pfCompressed = FALSE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE IsEqual(IAudioMediaType *other, DWORD *pdwFlags) override {
        if (pdwFlags) *pdwFlags = 0;
        if (!other) return S_FALSE;
        const WAVEFORMATEX *o = other->GetAudioFormat();
        return (o && o->nSamplesPerSec == wf_.Format.nSamplesPerSec &&
                o->nChannels == wf_.Format.nChannels &&
                o->wBitsPerSample == wf_.Format.wBitsPerSample) ? S_OK : S_FALSE;
    }
    const WAVEFORMATEX *STDMETHODCALLTYPE GetAudioFormat() override { return &wf_.Format; }
    HRESULT STDMETHODCALLTYPE GetUncompressedAudioFormat(UNCOMPRESSEDAUDIOFORMAT *pOut) override {
        if (!pOut) return E_POINTER;
        *pOut = uaf_;
        return S_OK;
    }
};

struct WorkerMMDevice : public IUnknown {
    LONG ref_ = 1;
    IPropertyStore *store_;
    WorkerMMDevice(IPropertyStore *s) : store_(s) { store_->AddRef(); }
    ~WorkerMMDevice() { store_->Release(); }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void **ppv) override {
        if (!ppv) return E_POINTER;
        *ppv = static_cast<IUnknown*>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&ref_); }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG r = InterlockedDecrement(&ref_);
        if (r == 0) delete this;
        return r;
    }
    virtual HRESULT STDMETHODCALLTYPE Activate(REFIID, DWORD, PROPVARIANT *, void **) { return E_NOTIMPL; }
    virtual HRESULT STDMETHODCALLTYPE OpenPropertyStore(DWORD, IPropertyStore **ppProperties) {
        if (!ppProperties) return E_POINTER;
        *ppProperties = store_;
        store_->AddRef();
        return S_OK;
    }
    virtual HRESULT STDMETHODCALLTYPE GetId(LPWSTR *ppstrId) {
        if (!ppstrId) return E_POINTER;
        *ppstrId = (LPWSTR)CoTaskMemAlloc(sizeof(DEV_ID_W));
        memcpy(*ppstrId, DEV_ID_W, sizeof(DEV_ID_W));
        return S_OK;
    }
    virtual HRESULT STDMETHODCALLTYPE GetState(DWORD *pdwState) {
        if (pdwState) *pdwState = 1;
        return S_OK;
    }
};

struct WorkerDeviceCollection : public IUnknown {
    LONG ref_ = 1;
    WorkerMMDevice *dev_;
    WorkerDeviceCollection(WorkerMMDevice *d) : dev_(d) { dev_->AddRef(); }
    ~WorkerDeviceCollection() { dev_->Release(); }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void **ppv) override {
        if (!ppv) return E_POINTER;
        *ppv = static_cast<IUnknown*>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&ref_); }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG r = InterlockedDecrement(&ref_);
        if (r == 0) delete this;
        return r;
    }
    virtual HRESULT STDMETHODCALLTYPE GetCount(UINT *pcDevices) {
        if (pcDevices) *pcDevices = 1;
        return S_OK;
    }
    virtual HRESULT STDMETHODCALLTYPE Item(UINT, void **ppDevice) {
        if (!ppDevice) return E_POINTER;
        *ppDevice = dev_;
        dev_->AddRef();
        return S_OK;
    }
};

static bool recv_all(SOCKET s, void *buf, size_t n) {
    char *p = (char*)buf;
    while (n > 0) {
        int r = recv(s, p, (int)n, 0);
        if (r <= 0) return false;
        p += r;
        n -= (size_t)r;
    }
    return true;
}

static bool send_all(SOCKET s, const void *buf, size_t n) {
    const char *p = (const char*)buf;
    while (n > 0) {
        int r = send(s, p, (int)n, 0);
        if (r <= 0) return false;
        p += r;
        n -= (size_t)r;
    }
    return true;
}

static HRESULT apply_3dar_blob(IMMNotificationClientLocal *mmNotif, const uint8_t *blob, uint32_t len, DWORD &seq) {
    seq++;
    HKEY hKey = NULL;
    if (RegCreateKeyExA(HKEY_LOCAL_MACHINE, REG_PROPS, 0, NULL, 0,
                        KEY_ALL_ACCESS | KEY_WOW64_64KEY, NULL, &hKey, NULL) == ERROR_SUCCESS && hKey) {
        RegSetValueExA(hKey, "{9E3EE5B1-6C14-4D4C-8E2D-6774650136FE},1", 0, REG_DWORD, (const BYTE*)&seq, sizeof(seq));
        RegCloseKey(hKey);
    }
    if (RegCreateKeyExA(HKEY_LOCAL_MACHINE, REG_FXSUB, 0, NULL, 0,
                        KEY_ALL_ACCESS | KEY_WOW64_64KEY, NULL, &hKey, NULL) == ERROR_SUCCESS && hKey) {
        BYTE cmd[32] = {
            0,0,0,0, 1,0,0,0, 1,0,0,0,
            0x3c,0xdb,0x24,0x0f, 0x06,0x29, 0x80,0x42, 0xa0,0x4a,0xc3,0x75,0xa9,0x99,0x6c,0xc9,
            1,0,0,0
        };
        memcpy(cmd, &seq, 4);
        RegSetValueExA(hKey, "{0F24DB3C-2906-4280-A04A-C375A9996CC9},1", 0, REG_BINARY, blob, len);
        RegSetValueExA(hKey, "{00363C37-AF4D-4991-B20E-EB5C8F51789A},1", 0, REG_BINARY, cmd, sizeof(cmd));
        RegCloseKey(hKey);
    }
    PROPERTYKEY pk{};
    pk.fmtid = {0x9e3ee5b1, 0x6c14, 0x4d4c, {0x8e, 0x2d, 0x67, 0x74, 0x65, 0x01, 0x36, 0xfe}};
    pk.pid = 1;
    return mmNotif->OnPropertyValueChanged(DEV_ID_W, pk);
}

static HRESULT apply_scalar_prop(IMMNotificationClientLocal *mmNotif, uint32_t pid, uint32_t val, DWORD &seq) {
    seq++;
    HKEY hKey = NULL;
    if (RegCreateKeyExA(HKEY_LOCAL_MACHINE, REG_PROPS, 0, NULL, 0,
                        KEY_ALL_ACCESS | KEY_WOW64_64KEY, NULL, &hKey, NULL) == ERROR_SUCCESS && hKey) {
        RegSetValueExA(hKey, "{9E3EE5B1-6C14-4D4C-8E2D-6774650136FE},1", 0, REG_DWORD, (const BYTE*)&seq, sizeof(seq));
        RegCloseKey(hKey);
    }
    if (RegCreateKeyExA(HKEY_LOCAL_MACHINE, REG_FXSUB, 0, NULL, 0,
                        KEY_ALL_ACCESS | KEY_WOW64_64KEY, NULL, &hKey, NULL) == ERROR_SUCCESS && hKey) {
        // GUID {F60DAAE5-D80F-409A-BA31-A754DFABE37F}
        char valName[96];
        snprintf(valName, sizeof(valName), "{F60DAAE5-D80F-409A-BA31-A754DFABE37F},%u", (unsigned)pid);
        DWORD dwVal = (DWORD)val;
        RegSetValueExA(hKey, valName, 0, REG_DWORD, (const BYTE*)&dwVal, sizeof(dwVal));

        BYTE cmd[32] = {
            0,0,0,0, 1,0,0,0, 1,0,0,0,
            0xe5,0xaa,0x0d,0xf6, 0x0f,0xd8, 0x9a,0x40, 0xba,0x31,0xa7,0x54,0xdf,0xab,0xe3,0x7f,
            0,0,0,0
        };
        memcpy(cmd, &seq, 4);
        memcpy(cmd + 28, &pid, 4);
        RegSetValueExA(hKey, "{00363C37-AF4D-4991-B20E-EB5C8F51789A},1", 0, REG_BINARY, cmd, sizeof(cmd));
        RegCloseKey(hKey);
    }
    PROPERTYKEY pk{};
    pk.fmtid = {0x9e3ee5b1, 0x6c14, 0x4d4c, {0x8e, 0x2d, 0x67, 0x74, 0x65, 0x01, 0x36, 0xfe}};
    pk.pid = 1;
    return mmNotif->OnPropertyValueChanged(DEV_ID_W, pk);
}

typedef HRESULT (WINAPI *PFN_DllGetClassObject)(REFCLSID, REFIID, LPVOID*);

struct WorkerParams {
    int port;
    const char *dllPath;
    UINT32 sampleRate;
};

static DWORD WINAPI worker_main(LPVOID arg) {
    WorkerParams *wp = (WorkerParams*)arg;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);

    // Ensure FxProperties enable flags exist
    HKEY hKey = NULL;
    if (RegCreateKeyExA(HKEY_LOCAL_MACHINE, REG_FXPROPS, 0, NULL, 0,
                        KEY_ALL_ACCESS | KEY_WOW64_64KEY, NULL, &hKey, NULL) == ERROR_SUCCESS && hKey) {
        DWORD one = 1, zero = 0;
        RegSetValueExA(hKey, "{a44531ef-5377-4944-ae15-53789a9629c7},3", 0, REG_DWORD, (const BYTE*)&one, sizeof(one));
        RegSetValueExA(hKey, "{1da5d803-d492-4edd-8c23-e0c0ffee7f0e},5", 0, REG_DWORD, (const BYTE*)&zero, sizeof(zero));
        RegCloseKey(hKey);
    }

    HMODULE hMod = LoadLibraryA(wp->dllPath);
    if (!hMod) {
        fprintf(stderr, "[worker] LoadLibraryA failed: %lu\n", (unsigned long)GetLastError());
        return 1;
    }
    auto pGetClassObject = (PFN_DllGetClassObject)GetProcAddress(hMod, "DllGetClassObject");
    IClassFactory *cf = NULL;
    IAudioProcessingObject *apo = NULL;
    IAudioProcessingObjectConfiguration *cfg = NULL;
    IAudioProcessingObjectRT *rt = NULL;
    IMMNotificationClientLocal *mmNotif = NULL;

    if (FAILED(pGetClassObject(CLSID_SavitechMFX, IID_IClassFactory, (void**)&cf)) || !cf ||
        FAILED(cf->CreateInstance(NULL, IID_IAudioProcessingObject, (void**)&apo)) || !apo) {
        fprintf(stderr, "[worker] Failed to create Savitech MFX APO\n");
        return 1;
    }

    WorkerPropertyStore *epStore = new WorkerPropertyStore();
    WorkerPropertyStore *fxStore = new WorkerPropertyStore();
    WorkerMMDevice *mmDev = new WorkerMMDevice(epStore);
    WorkerDeviceCollection *devColl = new WorkerDeviceCollection(mmDev);

    APOInitSystemEffects2 init2{};
    init2.APOInit.cbSize = sizeof(init2);
    init2.APOInit.clsid = CLSID_SavitechMFX;
    init2.pAPOEndpointProperties = epStore;
    init2.pAPOSystemEffectsProperties = fxStore;
    init2.pDeviceCollection = devColl;
    init2.AudioProcessingMode = {0xc18e2f7e, 0x933d, 0x4965, {0xb7, 0xd1, 0x1e, 0xef, 0x22, 0x8d, 0x2a, 0xf3}};

    if (FAILED(apo->Initialize(sizeof(init2), (BYTE*)&init2))) {
        fprintf(stderr, "[worker] APO Initialize failed\n");
        return 1;
    }

    apo->QueryInterface(IID_IAudioProcessingObjectConfiguration, (void**)&cfg);
    apo->QueryInterface(IID_IAudioProcessingObjectRT, (void**)&rt);
    apo->QueryInterface(IID_IMMNotificationClient_Local, (void**)&mmNotif);

    const UINT32 sampleRate = wp->sampleRate ? wp->sampleRate : 48000;
    const UINT32 channels = 2;
    const UINT32 frames = sampleRate / 100; // 10 ms exact block (441..3840)
    WorkerAudioMediaType *fmt = new WorkerAudioMediaType(sampleRate, channels);
    std::vector<float> inBuf(frames * channels, 0.0f);
    std::vector<float> outBuf(frames * channels, 0.0f);

    APO_CONNECTION_DESCRIPTOR inDesc{ APO_CONNECTION_BUFFER_TYPE_EXTERNAL, (UINT_PTR)inBuf.data(), frames, fmt, APO_CONNECTION_DESCRIPTOR_SIGNATURE };
    APO_CONNECTION_DESCRIPTOR outDesc{ APO_CONNECTION_BUFFER_TYPE_EXTERNAL, (UINT_PTR)outBuf.data(), frames, fmt, APO_CONNECTION_DESCRIPTOR_SIGNATURE };
    APO_CONNECTION_DESCRIPTOR *pIn = &inDesc, *pOut = &outDesc;

    HRESULT hrLock = cfg->LockForProcess(1, &pIn, 1, &pOut);
    if (FAILED(hrLock)) {
        fprintf(stderr, "[worker] LockForProcess(%u Hz, %u frames) failed: 0x%08lX\n",
                sampleRate, frames, (unsigned long)hrLock);
        return 1;
    }

    // Connect to host TCP server on 127.0.0.1:port
    WSADATA wsa{};
    WSAStartup(MAKEWORD(2, 2), &wsa);
    SOCKET sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    int flag = 1;
    setsockopt(sock, IPPROTO_TCP, TCP_NODELAY, (const char*)&flag, sizeof(flag));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons((uint16_t)wp->port);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    if (connect(sock, (sockaddr*)&addr, sizeof(addr)) != 0) {
        fprintf(stderr, "[worker] connect(127.0.0.1:%d) failed: %d\n", wp->port, WSAGetLastError());
        return 1;
    }
    fprintf(stderr, "[worker] Connected to host on port %d — Savitech 3DAR MFX ready @ %u Hz (%u frames)!\n",
            wp->port, sampleRate, frames);

    DWORD seq = 100;
    std::vector<uint8_t> payload;
    while (true) {
        MsgHeader hdr{};
        if (!recv_all(sock, &hdr, sizeof(hdr))) break;
        if (hdr.type == 3) break; // QUIT

        if (hdr.type == 1) { // AUDIO
            if (hdr.length != frames * channels * sizeof(float)) {
                fprintf(stderr, "[worker] unexpected audio size %u (expected %u)\n",
                        hdr.length, (unsigned)(frames * channels * sizeof(float)));
                break;
            }
            if (!recv_all(sock, inBuf.data(), hdr.length)) break;

            APO_CONNECTION_PROPERTY inProp{ (UINT_PTR)inBuf.data(), frames, BUFFER_VALID, APO_CONNECTION_PROPERTY_SIGNATURE };
            APO_CONNECTION_PROPERTY outProp{ (UINT_PTR)outBuf.data(), frames, BUFFER_VALID, APO_CONNECTION_PROPERTY_SIGNATURE };
            APO_CONNECTION_PROPERTY *pInP = &inProp, *pOutP = &outProp;
            rt->APOProcess(1, &pInP, 1, &pOutP);

            if (!send_all(sock, outBuf.data(), hdr.length)) break;
        } else if (hdr.type == 2) { // SET_BLOB
            payload.resize(hdr.length);
            if (!recv_all(sock, payload.data(), hdr.length)) break;
            HRESULT hr = apply_3dar_blob(mmNotif, payload.data(), hdr.length, seq);
            uint32_t res = (uint32_t)hr;
            if (!send_all(sock, &res, sizeof(res))) break;
        } else if (hdr.type == 4) { // SET_PROP
            PropMsg pm{};
            if (hdr.length != sizeof(pm) || !recv_all(sock, &pm, sizeof(pm))) break;
            HRESULT hr = apply_scalar_prop(mmNotif, pm.pid, pm.value, seq);
            uint32_t res = (uint32_t)hr;
            if (!send_all(sock, &res, sizeof(res))) break;
        }
    }

    closesocket(sock);
    WSACleanup();
    cfg->UnlockForProcess();
    fmt->Release();
    if (mmNotif) mmNotif->Release();
    if (rt) rt->Release();
    if (cfg) cfg->Release();
    apo->Release();
    cf->Release();
    devColl->Release();
    mmDev->Release();
    epStore->Release();
    fxStore->Release();
    FreeLibrary(hMod);
    CoUninitialize();
    return 0;
}

int main(int argc, char **argv) {
    setvbuf(stderr, NULL, _IONBF, 0);
    if (argc < 3) {
        fprintf(stderr, "Usage: savitech_worker <port> <dll_win_path> [sample_rate]\n");
        return 1;
    }
    UINT32 sr = (argc >= 4) ? (UINT32)atoi(argv[3]) : 48000;
    WorkerParams wp{ atoi(argv[1]), argv[2], sr };
    HANDLE hThread = CreateThread(NULL, 16 * 1024 * 1024, worker_main, &wp, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    WaitForSingleObject(hThread, INFINITE);
    DWORD exitCode = 0;
    GetExitCodeThread(hThread, &exitCode);
    CloseHandle(hThread);
    return (int)exitCode;
}
