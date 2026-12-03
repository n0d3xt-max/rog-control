#pragma once
#include <windows.h>
#include <unknwn.h>
#include <propsys.h>
#include <mmreg.h>
#include <stdint.h>

// Standard Windows Audio Processing Object (APO) COM IIDs
// IAudioMediaType: {4E997F73-B71F-4798-873B-ED7DFCF15B4D}
static const GUID IID_IAudioMediaType =
    {0x4e997f73, 0xb71f, 0x4798, {0x87, 0x3b, 0xed, 0x7d, 0xfc, 0xf1, 0x5b, 0x4d}};

// IAudioProcessingObject: {FD7F2B29-24D0-4b5c-B177-592C39F9CA10}
static const GUID IID_IAudioProcessingObject =
    {0xfd7f2b29, 0x24d0, 0x4b5c, {0xb1, 0x77, 0x59, 0x2c, 0x39, 0xf9, 0xca, 0x10}};

// IAudioProcessingObjectConfiguration: {0E5ED805-ABA6-49c3-8F9A-2B8C889C4FA8}
static const GUID IID_IAudioProcessingObjectConfiguration =
    {0x0e5ed805, 0xaba6, 0x49c3, {0x8f, 0x9a, 0x2b, 0x8c, 0x88, 0x9c, 0x4f, 0xa8}};

// IAudioProcessingObjectRT: {9E1D6A6D-DDBC-4e95-A4C7-AD64BA37846C}
static const GUID IID_IAudioProcessingObjectRT =
    {0x9e1d6a6d, 0xddbc, 0x4e95, {0xa4, 0xc7, 0xad, 0x64, 0xba, 0x37, 0x84, 0x6c}};

// IAudioProcessingObjectNotifications: {56B0C76F-02FD-4B21-A52E-9F8219FC86E4}
static const GUID IID_IAudioProcessingObjectNotifications =
    {0x56b0c76f, 0x02fd, 0x4b21, {0xa5, 0x2e, 0x9f, 0x82, 0x19, 0xfc, 0x86, 0xe4}};

// IAudioProcessingObjectNotifications2: {CA2CFBDE-A9D6-4EB5-BC95-C4D026B380F0}
static const GUID IID_IAudioProcessingObjectNotifications2 =
    {0xca2cfbde, 0xa9d6, 0x4eb5, {0xbc, 0x95, 0xc4, 0xd0, 0x26, 0xb3, 0x80, 0xf0}};

// Savitech custom MFX interface: {FB66B26A-CB18-4C7C-B6B0-736D19A06D99}
static const GUID IID_SavitechMFXCustom =
    {0xfb66b26a, 0xcb18, 0x4c7c, {0xb6, 0xb0, 0x73, 0x6d, 0x19, 0xa0, 0x6d, 0x99}};

// IMMNotificationClient: {7991EEC9-7E89-4D85-8390-6C703CEC60C0}
static const GUID IID_IMMNotificationClient_Local =
    {0x7991eec9, 0x7e89, 0x4d85, {0x83, 0x90, 0x6c, 0x70, 0x3c, 0xec, 0x60, 0xc0}};

struct IMMNotificationClientLocal : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR, DWORD) = 0;
    virtual HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR) = 0;
    virtual HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR) = 0;
    virtual HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(DWORD, DWORD, LPCWSTR) = 0;
    virtual HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(LPCWSTR pwstrDeviceId, const PROPERTYKEY key) = 0;
};

// Savitech LHDC-X ASUS USB APO CLSIDs (from LhdcXAsusUsbApo.inf)
// SFX: {8FA68DBE-C6EE-440D-93E7-58F66CF9B355}
static const GUID CLSID_SavitechSFX =
    {0x8fa68dbe, 0xc6ee, 0x440d, {0x93, 0xe7, 0x58, 0xf6, 0x6c, 0xf9, 0xb3, 0x55}};

// MFX: {BBB8C96D-AA81-45E8-BD93-C10AC51F7155}
static const GUID CLSID_SavitechMFX =
    {0xbbb8c96d, 0xaa81, 0x45e8, {0xbd, 0x93, 0xc1, 0x0a, 0xc5, 0x1f, 0x71, 0x55}};

typedef enum {
    eAudioTagPcm = 0,
    eAudioTagIeeeFloat = 1
} EAudioTag;

typedef struct UNCOMPRESSEDAUDIOFORMAT {
    GUID guidFormatType;
    DWORD dwSamplesPerFrame;
    DWORD dwBytesPerSampleContainer;
    DWORD dwValidBitsPerSample;
    FLOAT fFramesPerSecond;
    DWORD dwChannelMask;
} UNCOMPRESSEDAUDIOFORMAT;

// KSDATAFORMAT_SUBTYPE_IEEE_FLOAT: {00000003-0000-0010-8000-00aa00389b71}
static const GUID KSDATAFORMAT_SUBTYPE_IEEE_FLOAT_LOCAL =
    {0x00000003, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71}};

struct IAudioMediaType : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE IsCompressedFormat(BOOL *pfCompressed) = 0;
    virtual HRESULT STDMETHODCALLTYPE IsEqual(IAudioMediaType *pIAudioType, DWORD *pdwFlags) = 0;
    virtual const WAVEFORMATEX *STDMETHODCALLTYPE GetAudioFormat(void) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetUncompressedAudioFormat(UNCOMPRESSEDAUDIOFORMAT *pUncompressedAudioFormat) = 0;
};

typedef enum APO_CONNECTION_BUFFER_TYPE {
    APO_CONNECTION_BUFFER_TYPE_ALLOCATED = 0,
    APO_CONNECTION_BUFFER_TYPE_EXTERNAL = 1,
    APO_CONNECTION_BUFFER_TYPE_DEPENDANT = 2
} APO_CONNECTION_BUFFER_TYPE;

typedef struct APO_CONNECTION_DESCRIPTOR {
    APO_CONNECTION_BUFFER_TYPE Type;
    UINT_PTR pBuffer;
    UINT32 u32MaxFrameCount;
    IAudioMediaType *pFormat;
    UINT32 u32Signature;
} APO_CONNECTION_DESCRIPTOR;

typedef enum APO_BUFFER_FLAGS {
    BUFFER_INVALID = 0,
    BUFFER_VALID = 1,
    BUFFER_SILENT = 2
} APO_BUFFER_FLAGS;

typedef struct APO_CONNECTION_PROPERTY {
    UINT_PTR pBuffer;
    UINT32 u32ValidFrameCount;
    APO_BUFFER_FLAGS u32BufferFlags;
    UINT32 u32Signature;
} APO_CONNECTION_PROPERTY;

#define APO_CONNECTION_DESCRIPTOR_SIGNATURE 0x41434453 // 'ACDS'
#define APO_CONNECTION_PROPERTY_SIGNATURE   0x41435053 // 'ACPS'

typedef struct APOInitBaseStruct {
    UINT32 cbSize;
    CLSID clsid;
} APOInitBaseStruct;

typedef struct APOInitSystemEffects {
    APOInitBaseStruct APOInit;
    IPropertyStore *pAPOEndpointProperties;
    IPropertyStore *pAPOSystemEffectsProperties;
    void *pReserved;
    void *pDeviceCollection; // IMMDeviceCollection*
} APOInitSystemEffects;

typedef struct APOInitSystemEffects2 {
    APOInitBaseStruct APOInit;
    IPropertyStore *pAPOEndpointProperties;
    IPropertyStore *pAPOSystemEffectsProperties;
    void *pReserved;
    void *pDeviceCollection;
    UINT nSoftwareIoDeviceInCollection;
    UINT nSoftwareIoConnectorIndex;
    GUID AudioProcessingMode;
    BOOL InitializeForDiscoveryOnly;
} APOInitSystemEffects2;

typedef struct APO_REG_PROPERTIES {
    CLSID clsid;
    DWORD Flags;
    WCHAR szFriendlyName[256];
    WCHAR szCopyrightInfo[256];
    UINT32 u32MajorVersion;
    UINT32 u32MinorVersion;
    UINT32 u32MinInputConnections;
    UINT32 u32MaxInputConnections;
    UINT32 u32MinOutputConnections;
    UINT32 u32MaxOutputConnections;
    UINT32 u32MaxInstances;
    UINT32 u32NumAPOInterfaces;
    IID iidAPOInterfaceList[1];
} APO_REG_PROPERTIES;

struct IAudioProcessingObject : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE Reset(void) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetLatency(LONGLONG *pTime) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetRegistrationProperties(APO_REG_PROPERTIES **ppRegProps) = 0;
    virtual HRESULT STDMETHODCALLTYPE Initialize(UINT32 cbDataSize, BYTE *pbyData) = 0;
    virtual HRESULT STDMETHODCALLTYPE IsInputFormatSupported(
        IAudioMediaType *pOppositeFormat,
        IAudioMediaType *pRequestedInputFormat,
        IAudioMediaType **ppSupportedInputFormat) = 0;
    virtual HRESULT STDMETHODCALLTYPE IsOutputFormatSupported(
        IAudioMediaType *pOppositeFormat,
        IAudioMediaType *pRequestedOutputFormat,
        IAudioMediaType **ppSupportedOutputFormat) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetInputChannelCount(UINT32 *pu32ChannelCount) = 0;
};

struct IAudioProcessingObjectConfiguration : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE LockForProcess(
        UINT32 u32NumInputConnections,
        APO_CONNECTION_DESCRIPTOR **ppInputConnections,
        UINT32 u32NumOutputConnections,
        APO_CONNECTION_DESCRIPTOR **ppOutputConnections) = 0;
    virtual HRESULT STDMETHODCALLTYPE UnlockForProcess(void) = 0;
};

struct IAudioProcessingObjectRT : public IUnknown {
    virtual void STDMETHODCALLTYPE APOProcess(
        UINT32 u32NumInputConnections,
        APO_CONNECTION_PROPERTY **ppInputConnections,
        UINT32 u32NumOutputConnections,
        APO_CONNECTION_PROPERTY **ppOutputConnections) = 0;
    virtual UINT32 STDMETHODCALLTYPE CalcInputFrames(UINT32 u32OutputFrameCount) = 0;
    virtual UINT32 STDMETHODCALLTYPE CalcOutputFrames(UINT32 u32InputFrameCount) = 0;
};

typedef enum APO_NOTIFICATION_TYPE {
    APO_NOTIFICATION_TYPE_NONE = 0,
    APO_NOTIFICATION_TYPE_ENDPOINT_VOLUME = 1,
    APO_NOTIFICATION_TYPE_ENDPOINT_PROPERTY_CHANGE = 2,
    APO_NOTIFICATION_TYPE_SYSTEM_EFFECTS_PROPERTY_CHANGE = 3
} APO_NOTIFICATION_TYPE;

typedef struct AUDIO_ENDPOINT_PROPERTY_CHANGE_NOTIFICATION {
    void *endpoint; // IMMDevice*
    IPropertyStore *propertyStore;
    PROPERTYKEY propertyKey;
} AUDIO_ENDPOINT_PROPERTY_CHANGE_NOTIFICATION;

typedef struct AUDIO_SYSTEMEFFECTS_PROPERTY_CHANGE_NOTIFICATION {
    void *endpoint;
    GUID propertyStoreContext;
    DWORD propertyStoreType;
    IPropertyStore *propertyStore;
    PROPERTYKEY propertyKey;
} AUDIO_SYSTEMEFFECTS_PROPERTY_CHANGE_NOTIFICATION;

typedef struct APO_NOTIFICATION {
    APO_NOTIFICATION_TYPE type;
    union {
        AUDIO_ENDPOINT_PROPERTY_CHANGE_NOTIFICATION audioEndpointPropertyChange;
        AUDIO_SYSTEMEFFECTS_PROPERTY_CHANGE_NOTIFICATION audioSystemEffectsPropertyChange;
        BYTE pad[64];
    };
} APO_NOTIFICATION;

struct IAudioProcessingObjectNotifications : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetApoNotificationRegistrationInfo(void **apoNotifications, DWORD *count) = 0;
    virtual void STDMETHODCALLTYPE HandleNotification(APO_NOTIFICATION *apoNotification) = 0;
};
