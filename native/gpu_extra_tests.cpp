#include "gpu_extra.h"
#include <cstdio>
#include <cstdlib>
#include <limits>

using namespace fl;
using namespace fl::gpu_extra;

static void check(bool ok,const char* test) {
    if (!ok) { std::fprintf(stderr,"FAILED: %s\n",test); std::exit(1); }
}

static void synthetic() {
    Field f{};
    f.id=memoryTempId;
    f.type=1;
    f.data.ui=71;
    check(memoryCelsius(0,f)==71,"unsigned memory temperature");
    f.status=3;
    check(memoryCelsius(0,f)==0,"unsupported field despite successful call");
    f.status=0;
    check(memoryCelsius(3,f)==0,"driver call failure");
    f.type=0; f.data.d=48.125;
    check(memoryCelsius(0,f)==48.125,"double memory temperature");
    f.data.d=std::numeric_limits<double>::quiet_NaN();
    check(memoryCelsius(0,f)==0,"nonfinite");
    f.data.d=0;
    check(memoryCelsius(0,f)==0,"zero is unavailable");
    f.data.d=80; f.id=81;
    check(memoryCelsius(0,f)==0,"wrong field");
    D3DKMT_ADAPTERADDRESS address{1,0,0};
    D3DKMT_DEVICE_IDS ids{};
    ids.VendorID=0x10de; ids.DeviceID=0x2b85;
    Pci pci{{},0,1,0,0x2b8510de,0,"00000000:01:00.0"};
    check(matches(address,ids,&pci),"GPU bus + device + function");
    address.FunctionNumber=1;
    check(!matches(address,ids,&pci),"wrong PCI function");
    address.BusNumber=0xffffffff;
    check(!matches(address,ids,nullptr),"invalid adapter alias");
    Samples out;
    GpuExtra extra;
    extra.sample(out,0,nullptr,nullptr);
    extra.sample(out,bit(VramTemp),nullptr,nullptr);
    check(!out.any(),"disabled or missing");
    out.data[GpuVolts]={0.850,Origin::AB};
    out.data[VramTemp]={74,Origin::HWiNFO};
    extra.sample(out,allSensors,nullptr,nullptr);
    check(out.data[GpuVolts].source==Origin::AB && out.data[VramTemp].source==Origin::HWiNFO,
        "never replace preferred source");
    std::puts("GPU extra synthetic checks passed");
}

static void inspect(const D3DKMT_ADAPTERINFO& adapter) {
    D3DKMT_ADAPTERADDRESS address{};
    D3DKMT_QUERY_DEVICE_IDS ids{};
    auto a = query(adapter.hAdapter,KMTQAITYPE_ADAPTERADDRESS,address);
    auto b = query(adapter.hAdapter,KMTQAITYPE_PHYSICALADAPTERDEVICEIDS,ids);
    std::printf("KMT %08lx %u:%u.%u %08lx %04x:%04x\n",a,address.BusNumber,address.DeviceNumber,
        address.FunctionNumber,b,ids.DeviceIds.VendorID,ids.DeviceIds.DeviceID);
    if (b < 0 || ids.DeviceIds.VendorID != 0x10de) return;
    D3DKMT_QUERYSTATISTICS stats{};
    stats.Type = D3DKMT_QUERYSTATISTICS_ADAPTER;
    stats.AdapterLuid = adapter.AdapterLuid;
    auto status = D3DKMTQueryStatistics(&stats);
    unsigned count = stats.QueryResult.AdapterInformation.NodeCount;
    std::printf("Nodes %08lx count=%u\n",status,count);
    for (unsigned i=0; i<count && i<64; ++i) {
        D3DKMT_NODEMETADATA meta{};
        meta.NodeOrdinalAndAdapterIndex=i;
        auto m=query(adapter.hAdapter,KMTQAITYPE_NODEMETADATA,meta);
        D3DKMT_NODE_PERFDATA perf{};
        perf.NodeOrdinal=i;
        auto p=query(adapter.hAdapter,KMTQAITYPE_NODEPERFDATA,perf);
        D3DKMT_QUERYSTATISTICS node{};
        node.Type=D3DKMT_QUERYSTATISTICS_NODE;
        node.AdapterLuid=adapter.AdapterLuid;
        node.QueryNode.NodeId=i;
        auto s=D3DKMTQueryStatistics(&node);
        auto& info=node.QueryResult.NodeInformation.NodePerfData;
        if(meta.NodeData.EngineType==DXGK_ENGINE_TYPE_3D || info.Voltage || perf.Voltage)
            std::printf("node %u meta %08lx type %d perf %08lx freq %llu voltage %lumV max %lu; stats %08lx freq %llu voltage %lumV max %lu\n",
                i,m,int(meta.NodeData.EngineType),p,perf.Frequency,perf.Voltage,perf.VoltageMax,s,info.Frequency,info.Voltage,info.VoltageMax);
    }
}

static void probe(HMODULE nvml,void* device) {
    Field field{};
    auto status=memoryField(nvml,device,field);
    std::printf("NVML field %u rc=%d status=%d type=%d\n",field.id,status,field.status,field.type);
    Pci pci{};
    auto rc=adapterInfo(nvml,device,pci);
    std::printf("NVML PCI %d %.32s %08x\n",rc,pci.busId,pci.pciId);
    D3DKMT_ADAPTERINFO adapters[16]{};
    D3DKMT_ENUMADAPTERS2 list{};
    list.NumAdapters=_countof(adapters);
    list.pAdapters=adapters;
    auto err=D3DKMTEnumAdapters2(&list);
    std::printf("KMT Enum %08lx %lu\n",err,list.NumAdapters);
    for (const auto& adapter:adapters) if (adapter.hAdapter) {
        if (err >= 0) inspect(adapter);
        D3DKMT_CLOSEADAPTER close{adapter.hAdapter};
        D3DKMTCloseAdapter(&close);
    }
    GpuExtra extra;
    for (int i=0; i<2; ++i) {
        if (i) Sleep(1000);
        Samples out;
        extra.sample(out,bit(GpuVolts)|bit(VramTemp),nvml,device);
        std::printf("Sample %d: engine mV %s, VRAM C %s\n",i+1,
            out.data[GpuVolts].valid()?std::to_string(1000*out.data[GpuVolts].value).c_str():"N/A",
            out.data[VramTemp].valid()?std::to_string(out.data[VramTemp].value).c_str():"N/A");
    }
}

int main(int argc,char** argv) {
    synthetic();
    if(argc!=2||std::strcmp(argv[1],"--live"))return 0;
    auto before=GetModuleHandleW(L"nvml.dll");
    Samples out;
    GpuExtra independent;
    independent.sample(out,bit(GpuVolts),nullptr,nullptr);
    check(before==GetModuleHandleW(L"nvml.dll"),"voltage-only mode should not load NVML");
    std::printf("Voltage-only engine mV %s, NVML module unchanged\n",
        out.data[GpuVolts].valid()?std::to_string(1000*out.data[GpuVolts].value).c_str():"N/A");
    auto dll=LoadLibraryExW(L"nvml.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    auto init=symbol<int(*)()>(dll,"nvmlInit_v2");
    auto shutdown=symbol<int(*)()>(dll,"nvmlShutdown");
    auto lookup=symbol<int(*)(unsigned,void**)>(dll,"nvmlDeviceGetHandleByIndex_v2");
    if(!init||!shutdown||!lookup||init()!=0){if(dll)FreeLibrary(dll);return 2;}
    void* device=nullptr;
    const bool ready=!lookup(0,&device)&&device;
    if(ready)probe(dll,device);
    shutdown();FreeLibrary(dll);
    return ready?0:2;
}
