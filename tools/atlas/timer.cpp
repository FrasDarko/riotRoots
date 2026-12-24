// Adapted from the local SOKRAT Meadow meter. Optional Linux profiling layer for the single-device, single
// queue SDL3 Game probe. Existing primary command buffers only. No queue waits or additional submissions.
#include "atlas/gpuFeed.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vulkan/vk_layer.h>
namespace {
PFN_vkGetInstanceProcAddr nextI;
PFN_vkGetDeviceProcAddr nextD;
VkInstance inst;
VkDevice dev;
VkQueryPool pool;
VkQueue queue;
PFN_vkCmdResetQueryPool reset;
PFN_vkCmdWriteTimestamp writeStamp;
PFN_vkGetQueryPoolResults readQueries;
PFN_vkBeginCommandBuffer beginNext;
PFN_vkEndCommandBuffer endNext;
PFN_vkQueueSubmit submitNext;
struct Slot {
    VkCommandBuffer cmd{};
    long long frame = -1;
    uint64_t previous{}, world{};
    bool submitted = false;
};
constexpr int capacity = 128;
std::array<Slot, capacity> slots;
atlas::GpuFeed feed;
long long& frame = feed.frame;
long long last = -1;
bool trusted = false;
double period;
FILE* out;
struct Record {
    long long id;
    uint64_t begin, end;
};
std::array<Record, 262144> results;
size_t used = 0;
void collect(bool final = false) {
    for (unsigned i = 0; i < capacity; i++) {
        auto& s = slots[i];
        if (!s.submitted || (!final && s.frame + 4 > frame))
            continue;
        uint64_t t[2]{};
        VkResult res = readQueries(dev, pool, i * 2, 2, sizeof(t), t, 8, VK_QUERY_RESULT_64_BIT);
        // Until reset has run on the queue the previous pair can still look available.
        if (res == VK_NOT_READY || t[0] == s.previous) {
            if (res < 0) {
                feed.valid = trusted = false;
            }
            continue;
        }
        auto& m = feed.samples[size_t(s.frame) % capacity];
        if (res < 0) {
            feed.valid = trusted = false;
            continue;
        }
        if (m.frame == s.frame && m.world == s.world) {
            if (!m.first || t[0] < m.first) {
                m.first = t[0];
            }
            m.last = std::max(m.last, t[1]);
            if (m.pending) {
                --m.pending;
            }
            if (t[1] <= t[0]) {
                m.lost = true;
            }
        }
        if (out) {
            if (used < results.size()) {
                results[used++] = {s.frame, t[0], t[1]};
            } else {
                trusted = false;
            }
        }
        s = {nullptr, -1, t[0], 0, false};
    }
}
VkResult VKAPI_CALL begin(VkCommandBuffer cmd, const VkCommandBufferBeginInfo* info) {
    auto r = beginNext(cmd, info);
    if (!pool || r != VK_SUCCESS || frame < 0)
        return r;
    if (last != frame) {
        collect();
        last = frame;
    }
    for (unsigned i = 0; i < capacity; i++)
        if (!slots[i].cmd) {
            slots[i].cmd = cmd;
            reset(cmd, pool, i * 2, 2);
            writeStamp(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, pool, i * 2);
            break;
        }
    return r;
}
VkResult VKAPI_CALL end(VkCommandBuffer cmd) {
    if (pool)
        for (unsigned i = 0; i < capacity; i++)
            if (slots[i].cmd == cmd && !slots[i].submitted) {
                writeStamp(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, pool, i * 2 + 1);
                break;
            }
    return endNext(cmd);
}
VkResult VKAPI_CALL submit(VkQueue q, uint32_t count, const VkSubmitInfo* info, VkFence f) {
    if (pool && frame >= 0) {
        if (!queue)
            queue = q;
        if (queue != q) {
            feed.valid = trusted = false;
        }
        auto& m = feed.samples[size_t(frame) % capacity];
        if (m.frame != frame || m.world != feed.world) {
            m = {};
            m.frame = frame;
            m.world = feed.world;
        }
        for (unsigned j = 0; j < count; j++)
            for (unsigned k = 0; k < info[j].commandBufferCount; k++) {
                bool found = false;
                for (auto& s : slots)
                    if (!s.submitted && s.cmd == info[j].pCommandBuffers[k]) {
                        ++m.pending;
                        ++m.queries;
                        s.frame = frame;
                        s.world = feed.world;
                        s.submitted = true;
                        found = true;
                        break;
                    }
                if (!found) {
                    m.lost = true;
                    if (out && used < results.size()) {
                        results[used++] = {frame, 0, 0};
                    }
                }
            }
    }
    auto r = submitNext(q, count, info, f);
    if (r != VK_SUCCESS) {
        feed.valid = trusted = false;
    }
    return r;
}
void VKAPI_CALL destroy(VkDevice d, const VkAllocationCallbacks* a) {
    if (pool) {
        collect(true);
        for (auto& s : slots)
            if (s.submitted && used < results.size())
                results[used++] = {s.frame, 0, 0};
        SDL_ClearProperty(SDL_GetGlobalProperties(), "prkos.profile.frame");
        SDL_ClearProperty(SDL_GetGlobalProperties(), atlas::gpuProperty);
        if (out) {
            fprintf(out, "# trusted=%d period_ns=%.12g\nframe,first,last\n", int(trusted && queue), period);
            for (size_t i = 0; i < used; i++)
                fprintf(out, "%lld,%llu,%llu\n", results[i].id, (unsigned long long)results[i].begin,
                        (unsigned long long)results[i].end);
        }
        ((PFN_vkDestroyQueryPool)nextD(d, "vkDestroyQueryPool"))(d, pool, nullptr);
        pool = nullptr;
    }
    if (out) {
        fclose(out);
        out = nullptr;
    }
    slots = {};
    feed = {};
    queue = nullptr;
    used = 0;
    last = -1;
    ((PFN_vkDestroyDevice)nextD(d, "vkDestroyDevice"))(d, a);
}
VkResult VKAPI_CALL createDevice(VkPhysicalDevice p, const VkDeviceCreateInfo* info,
                                 const VkAllocationCallbacks* a, VkDevice* d) {
    auto link = (VkLayerDeviceCreateInfo*)info->pNext;
    while (link && (link->sType != VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO ||
                    link->function != VK_LAYER_LINK_INFO))
        link = (VkLayerDeviceCreateInfo*)link->pNext;
    if (!link)
        return VK_ERROR_INITIALIZATION_FAILED;
    auto get = link->u.pLayerInfo->pfnNextGetInstanceProcAddr;
    nextD = link->u.pLayerInfo->pfnNextGetDeviceProcAddr;
    link->u.pLayerInfo = link->u.pLayerInfo->pNext;
    auto r = ((PFN_vkCreateDevice)get(inst, "vkCreateDevice"))(p, info, a, d);
    if (r != VK_SUCCESS)
        return r;
    dev = *d;
#define GET(dst, name) dst = (PFN_vk##name)nextD(dev, "vk" #name)
    GET(beginNext, BeginCommandBuffer);
    GET(endNext, EndCommandBuffer);
    GET(submitNext, QueueSubmit);
    GET(reset, CmdResetQueryPool);
    GET(writeStamp, CmdWriteTimestamp);
    GET(readQueries, GetQueryPoolResults);
    VkPhysicalDeviceProperties props{};
    ((PFN_vkGetPhysicalDeviceProperties)get(inst, "vkGetPhysicalDeviceProperties"))(p, &props);
    VkQueueFamilyProperties queues[64]{};
    uint32_t n = 64;
    ((PFN_vkGetPhysicalDeviceQueueFamilyProperties)get(inst, "vkGetPhysicalDeviceQueueFamilyProperties"))(
        p, &n, queues);
    unsigned family = info->pQueueCreateInfos[0].queueFamilyIndex;
    period = props.limits.timestampPeriod;
    fprintf(stderr, "Meter device %s %04x:%04x type=%d family=%u validBits=%u period=%g ns\n",
            props.deviceName, props.vendorID, props.deviceID, props.deviceType, family,
            family < n ? queues[family].timestampValidBits : 0, period);
    trusted = props.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU && family < n &&
              (queues[family].queueFlags & VK_QUEUE_GRAPHICS_BIT) &&
              queues[family].timestampValidBits == 64 && period > 0 && info->queueCreateInfoCount == 1;
    if (trusted) {
        if (getenv("PRKOS_TIMESTAMPS")) {
            out = fopen(getenv("PRKOS_TIMESTAMPS"), "w");
        }
        VkQueryPoolCreateInfo ci{
            VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO, nullptr, 0, VK_QUERY_TYPE_TIMESTAMP, capacity * 2, 0};
        if (((PFN_vkCreateQueryPool)nextD(dev, "vkCreateQueryPool"))(dev, &ci, nullptr, &pool) ==
            VK_SUCCESS) {
            feed.valid = true;
            feed.periodNs = period;
            SDL_SetPointerProperty(SDL_GetGlobalProperties(), "prkos.profile.frame", &frame);
            SDL_SetPointerProperty(SDL_GetGlobalProperties(), atlas::gpuProperty, &feed);
        }
    }
    return r;
}
VkResult VKAPI_CALL createInstance(const VkInstanceCreateInfo* info, const VkAllocationCallbacks* a,
                                   VkInstance* instance) {
    auto link = (VkLayerInstanceCreateInfo*)info->pNext;
    while (link && (link->sType != VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO ||
                    link->function != VK_LAYER_LINK_INFO))
        link = (VkLayerInstanceCreateInfo*)link->pNext;
    if (!link)
        return VK_ERROR_INITIALIZATION_FAILED;
    nextI = link->u.pLayerInfo->pfnNextGetInstanceProcAddr;
    link->u.pLayerInfo = link->u.pLayerInfo->pNext;
    auto r = ((PFN_vkCreateInstance)nextI(nullptr, "vkCreateInstance"))(info, a, instance);
    if (r == VK_SUCCESS)
        inst = *instance;
    return r;
}
PFN_vkVoidFunction VKAPI_CALL gdp(VkDevice d, const char* name) {
#define PROC(n, fn)                                                                                          \
    if (!strcmp(name, "vk" #n))                                                                              \
    return (PFN_vkVoidFunction)fn
    PROC(GetDeviceProcAddr, gdp);
    PROC(DestroyDevice, destroy);
    PROC(QueueSubmit, submit);
    PROC(BeginCommandBuffer, begin);
    PROC(EndCommandBuffer, end);
    return d ? nextD(d, name) : nullptr;
}
PFN_vkVoidFunction VKAPI_CALL gip(VkInstance i, const char* name) {
    PROC(GetInstanceProcAddr, gip);
    PROC(CreateInstance, createInstance);
    PROC(CreateDevice, createDevice);
    if (auto proc = gdp(nullptr, name))
        return proc;
    return nextI ? nextI(i, name) : nullptr;
}
} // namespace
extern "C" VKAPI_ATTR VkResult VKAPI_CALL
vkNegotiateLoaderLayerInterfaceVersion(VkNegotiateLayerInterface* v) {
    v->loaderLayerInterfaceVersion = 2;
    v->pfnGetInstanceProcAddr = gip;
    v->pfnGetDeviceProcAddr = gdp;
    v->pfnGetPhysicalDeviceProcAddr = nullptr;
    return VK_SUCCESS;
}
