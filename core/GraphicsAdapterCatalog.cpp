#include "GraphicsAdapterCatalog.h"
#include <QLibrary>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>
#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#include <initguid.h>
#include <dxcore.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#endif

QList<GraphicsAdapterInfo> GraphicsAdapterCatalog::selectable(const QList<GraphicsAdapterInfo>& adapters)
{
    QList<GraphicsAdapterInfo> result;
    QSet<QString> names;
    static const QRegularExpression virtualName(
        QStringLiteral(R"(\bvirtual\b|gameviewer|remote\s+display|indirect\s+display|mirroring|basic\s+render)"),
        QRegularExpression::CaseInsensitiveOption);
    for(auto adapter : adapters) {
        adapter.name = adapter.name.trimmed();
        const auto key = adapter.name.toCaseFolded();
        if(!adapter.hardware || adapter.virtualDisplay || adapter.name.isEmpty()
            || virtualName.match(adapter.name).hasMatch() || names.contains(key)) continue;
        names.insert(key); result.append(adapter);
    }
    auto priority = [](GraphicsAdapterInfo::Kind kind) {
        return kind == GraphicsAdapterInfo::Discrete ? 0 : kind == GraphicsAdapterInfo::Integrated ? 2 : 1;
    };
    // 同类设备保留系统的 HighPerformance 顺序，不根据 NVIDIA/AMD/Intel 品牌猜测核显。
    std::stable_sort(result.begin(),result.end(),[&](const auto& a,const auto& b) {
        return priority(a.kind) < priority(b.kind);
    });
    return result;
}

QList<GraphicsAdapterInfo> GraphicsAdapterCatalog::detect()
{
    QList<GraphicsAdapterInfo> adapters;
#ifdef Q_OS_WIN
    using Microsoft::WRL::ComPtr;
    // 动态加载使缺少 DXCore 的系统仍可回退，不增加发布包 DLL 或管理员要求。
    QLibrary dxcore(QStringLiteral("dxcore"));
    using CreateCoreFactory = HRESULT (WINAPI*)(REFIID,void**);
    auto createCore = reinterpret_cast<CreateCoreFactory>(dxcore.resolve("DXCoreCreateAdapterFactory"));
    ComPtr<IDXCoreAdapterFactory> coreFactory;
    if(createCore && SUCCEEDED(createCore(IID_PPV_ARGS(&coreFactory)))) {
        const GUID graphics = DXCORE_ADAPTER_ATTRIBUTE_D3D11_GRAPHICS;
        ComPtr<IDXCoreAdapterList> list;
        if(SUCCEEDED(coreFactory->CreateAdapterList(1,&graphics,IID_PPV_ARGS(&list)))) {
            const DXCoreAdapterPreference preferences[]{DXCoreAdapterPreference::Hardware,DXCoreAdapterPreference::HighPerformance};
            list->Sort(2,preferences);
            for(uint32_t i=0;i<list->GetAdapterCount();++i) {
                ComPtr<IDXCoreAdapter> adapter;
                if(FAILED(list->GetAdapter(i,IID_PPV_ARGS(&adapter))) || !adapter->IsValid()) continue;
                bool hardware=false;
                if(FAILED(adapter->GetProperty(DXCoreAdapterProperty::IsHardware,&hardware)) || !hardware) continue;
                size_t size=0;
                if(FAILED(adapter->GetPropertySize(DXCoreAdapterProperty::DriverDescription,&size)) || !size || size>4096) continue;
                QByteArray name(static_cast<qsizetype>(size),'\0');
                if(FAILED(adapter->GetProperty(DXCoreAdapterProperty::DriverDescription,size,name.data()))) continue;
                GraphicsAdapterInfo item;
                item.name=QString::fromUtf8(name.constData(),name.indexOf('\0')>=0?name.indexOf('\0'):name.size());
                bool integrated=false;
                if(SUCCEEDED(adapter->GetProperty(DXCoreAdapterProperty::IsIntegrated,&integrated)))
                    item.kind=integrated?GraphicsAdapterInfo::Integrated:GraphicsAdapterInfo::Discrete;
                adapters.append(item);
            }
        }
    }
    adapters=selectable(adapters);
    if(!adapters.isEmpty()) return adapters;

    // 旧系统/驱动回退 DXGI。只保留图形适配器，排除软件/远程设备；类型未知时不冒充核显。
    QLibrary dxgi(QStringLiteral("dxgi"));
    using CreateFactory = HRESULT (WINAPI*)(REFIID,void**);
    auto create = reinterpret_cast<CreateFactory>(dxgi.resolve("CreateDXGIFactory1"));
    ComPtr<IDXGIFactory1> factory;
    if(create && SUCCEEDED(create(IID_PPV_ARGS(&factory)))) {
        ComPtr<IDXGIFactory6> preferred; factory.As(&preferred);
        for(UINT i=0;;++i) {
            ComPtr<IDXGIAdapter1> adapter;
            const HRESULT status=preferred
                ?preferred->EnumAdapterByGpuPreference(i,DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,IID_PPV_ARGS(&adapter))
                :factory->EnumAdapters1(i,&adapter);
            if(FAILED(status)) break;
            DXGI_ADAPTER_DESC1 description{};
            if(FAILED(adapter->GetDesc1(&description))) continue;
            GraphicsAdapterInfo item;
            item.name=QString::fromWCharArray(description.Description);
            item.hardware=!(description.Flags & DXGI_ADAPTER_FLAG_SOFTWARE);
            item.virtualDisplay=description.Flags & DXGI_ADAPTER_FLAG_REMOTE;
            adapters.append(item);
        }
    }
#endif
    return selectable(adapters);
}
