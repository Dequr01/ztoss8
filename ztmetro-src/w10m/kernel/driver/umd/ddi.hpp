// The part of Direct3D's driver interface this driver needs: Direct3D 11.0 and 11.1, as Microsoft
// documents it for user-mode display drivers (d3d10umddi.h, dxgiddi.h, d3dumddi.h).
#pragma once
#include <windows.h>

struct Handle {  // D3D10DDI_H*: what the runtime calls an object, or the driver's memory for it
    void* p;
};

// D3D11DDI_DEVICEFUNCS, by position.
// The documentation lists ResetPrimitiveID and SetVertexPipelineOutput after ResourceConvertRegion; the
// runtime's table does not have them.
enum Fn {
    DefaultConstantBufferUpdateSubresourceUP, VsSetConstantBuffers, PsSetShaderResources, PsSetShader, PsSetSamplers, VsSetShader,
    DrawIndexed, Draw, DynamicIABufferMapNoOverwrite, DynamicIABufferUnmap, DynamicConstantBufferMapDiscard, DynamicIABufferMapDiscard,
    DynamicConstantBufferUnmap, PsSetConstantBuffers, IaSetInputLayout, IaSetVertexBuffers, IaSetIndexBuffer, DrawIndexedInstanced,
    DrawInstanced, DynamicResourceMapDiscard, DynamicResourceUnmap, GsSetConstantBuffers, GsSetShader, IaSetTopology, StagingResourceMap,
    StagingResourceUnmap, VsSetShaderResources, VsSetSamplers, GsSetShaderResources, GsSetSamplers, SetRenderTargets,
    ShaderResourceViewReadAfterWriteHazard, ResourceReadAfterWriteHazard, SetBlendState, SetDepthStencilState, SetRasterizerState, QueryEnd,
    QueryBegin, ResourceCopyRegion, ResourceUpdateSubresourceUP, SoSetTargets, DrawAuto, SetViewports, SetScissorRects,
    ClearRenderTargetView, ClearDepthStencilView, SetPredication, QueryGetData, Flush, GenMips, ResourceCopy, ResourceResolveSubresource,
    ResourceMap, ResourceUnmap, ResourceIsStagingBusy, RelocateDeviceFuncs, CalcPrivateResourceSize, CalcPrivateOpenedResourceSize,
    CreateResource, OpenResource, DestroyResource, CalcPrivateShaderResourceViewSize, CreateShaderResourceView, DestroyShaderResourceView,
    CalcPrivateRenderTargetViewSize, CreateRenderTargetView, DestroyRenderTargetView, CalcPrivateDepthStencilViewSize,
    CreateDepthStencilView, DestroyDepthStencilView, CalcPrivateElementLayoutSize, CreateElementLayout, DestroyElementLayout,
    CalcPrivateBlendStateSize, CreateBlendState, DestroyBlendState, CalcPrivateDepthStencilStateSize, CreateDepthStencilState,
    DestroyDepthStencilState, CalcPrivateRasterizerStateSize, CreateRasterizerState, DestroyRasterizerState, CalcPrivateShaderSize,
    CreateVertexShader, CreateGeometryShader, CreatePixelShader, CalcPrivateGeometryShaderWithStreamOutput,
    CreateGeometryShaderWithStreamOutput, DestroyShader, CalcPrivateSamplerSize, CreateSampler, DestroySampler, CalcPrivateQuerySize,
    CreateQuery, DestroyQuery, CheckFormatSupport, CheckMultisampleQualityLevels, CheckCounterInfo, CheckCounter, DestroyDevice,
    SetTextFilterSize, ResourceConvert, ResourceConvertRegion, DrawIndexedInstancedIndirect,
    DrawInstancedIndirect, CommandListExecute, HsSetShaderResources, HsSetShader, HsSetSamplers, HsSetConstantBuffers, DsSetShaderResources,
    DsSetShader, DsSetSamplers, DsSetConstantBuffers, CreateHullShader, CreateDomainShader, CheckDeferredContextHandleSizes,
    CalcDeferredContextHandleSize, CalcPrivateDeferredContextSize, CreateDeferredContext, AbandonCommandList, CalcPrivateCommandListSize,
    CreateCommandList, DestroyCommandList, CalcPrivateTessellationShaderSize, PsSetShaderWithIfaces, VsSetShaderWithIfaces,
    GsSetShaderWithIfaces, HsSetShaderWithIfaces, DsSetShaderWithIfaces, CsSetShaderWithIfaces, CreateComputeShader, CsSetShader,
    CsSetShaderResources, CsSetSamplers, CsSetConstantBuffers, CalcPrivateUnorderedAccessViewSize, CreateUnorderedAccessView,
    DestroyUnorderedAccessView, ClearUnorderedAccessViewUint, ClearUnorderedAccessViewFloat, CsSetUnorderedAccessViews, Dispatch,
    DispatchIndirect, SetResourceMinLOD, CopyStructureCount, RecycleCommandList, RecycleCreateCommandList, RecycleCreateDeferredContext,
    RecycleDestroyCommandList, kFunctions,
    // D3D11_1DDI_DEVICEFUNCS goes on with these. Some of the others get more there: constant buffers a range each, updates and
    // copies a word of flags at the end, Flush flags and an answer, and the descriptions of blending and rasterizing are longer.
    Discard = kFunctions, AssignDebugBinary, DynamicConstantBufferMapNoOverwrite, CheckDirectFlipSupport, ClearView, kFunctions11_1
};
static_assert(kFunctions == 150 && kFunctions11_1 == 155);

// What the runtime asks for by D3D11_CREATE_DEVICE_VIDEO_SUPPORT it accepts only from a driver with 11.1 or later. Media
// Foundation asks for it, and with it the camera, and Office.
constexpr UINT kDirect3D11_1 = 0x000B000F;  // CreateDeviceArgs::interface_version
constexpr UINT64 kVersions[] = {0x000B000F0000000A, 0x000B000A00020009};  // the best one first

struct AdapterFuncs {  // D3D10_2DDI_ADAPTERFUNCS
    SIZE_T (*CalcPrivateDeviceSize)(Handle adapter, const UINT* versions);
    HRESULT (*CreateDevice)(Handle adapter, struct CreateDeviceArgs*);
    HRESULT (*CloseAdapter)(Handle adapter);
    HRESULT (*GetSupportedVersions)(Handle adapter, UINT32* count, UINT64* versions);
    HRESULT (*GetCaps)(Handle adapter, const struct CapsArgs*);
};
struct OpenAdapterArgs {  // D3D10DDIARG_OPENADAPTER
    Handle runtime, adapter;
    UINT interface_version, version;
    const void* callbacks;
    AdapterFuncs* funcs;
};
struct CapsArgs {  // D3D10_2DDIARG_GETCAPS
    UINT type;
    void *info, *data;
    UINT size;
};
struct DxgiArgs {  // DXGI_DDI_BASE_ARGS
    void** callbacks;
    void** funcs;
};
struct CreateDeviceArgs {  // D3D10DDIARG_CREATEDEVICE
    Handle runtime;
    UINT interface_version, version;
    void* const* kernel;  // D3DDDI_DEVICECALLBACKS
    void** funcs;
    Handle device;
    DxgiArgs dxgi;
    Handle core;
    void* const* core_callbacks;  // D3D11DDI_CORELAYER_DEVICECALLBACKS
    UINT flags;
    void** sub_object;  // from 11.1 on: gets the function that hands out those for video, or null
};
