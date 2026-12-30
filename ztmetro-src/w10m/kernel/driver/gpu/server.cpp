// pntgpu: runs what the Direct3D driver of one Windows process (driver/umd) asks for on the phone's
// Vulkan driver. It is an ordinary Android program next to the kernel, because Vulkan drivers need
// Android's own C library, and a Windows process has none.
//
//   descriptor 0: a socket to the kernel of that process; the end of it is the end of us
//   descriptor 1: the shared memory with the ring (common/protocol.hpp)
//
// `pntgpu --probe` only finds out whether the driver has what this takes, and draws a little to be sure. It prints
// what it is, and in the end "ok" or "no" and the reason; a driver that crashes ends it before that.
#include <linux/futex.h>
#include <pthread.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <vulkan/vulkan.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cmath>
#include <condition_variable>
#include <csignal>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "../common/protocol.hpp"
#include "bptc.hpp"
#include "dxbc.hpp"
#include "formats.hpp"

using namespace gpu;

namespace {

void log(const char* f, ...) __attribute__((format(printf, 1, 2)));
void log(const char* f, ...) {
    char s[600];
    va_list a;
    va_start(a, f);
    int n = vsnprintf(s, sizeof s - 1, f, a);
    va_end(a);
    n = std::min(n, int(sizeof s) - 2);
    s[n++] = '\n';
    (void)!write(2, s, size_t(n));
}
bool g_verbose = false, g_probe = false;

Header* g_header;
u8* g_ring;

void wake(volatile u32* at) { syscall(SYS_futex, at, FUTEX_WAKE, INT32_MAX, nullptr, nullptr, 0); }

[[noreturn]] void die(const char* why, int code = 0) {
    if (g_probe) {
        printf("no: %s (%d)\n", why, code);
        fflush(stdout);
        _exit(1);
    }
    log("[gpu] %s (%d)", why, code);
    if (g_header) {
        snprintf(g_header->why, sizeof g_header->why, "%s", why);
        g_header->lost = 1;
        g_header->ready = 1;
        wake(&g_header->ready);
        g_header->completed = g_header->completed + 1;  // whoever waits looks again
        wake(&g_header->completed);
    }
    _exit(1);
}
#define VK(x)                                      \
    do {                                           \
        if (VkResult r_ = (x); r_ != VK_SUCCESS) die(#x, r_); \
    } while (0)

// ---- the device ----

VkInstance g_instance;
VkPhysicalDevice g_physical;
VkDevice g_dev;
VkQueue g_queue;
u32 g_queue_family = 0;
VkPhysicalDeviceMemoryProperties g_memory;
bool g_custom_border = false, g_stream_queries = false, g_has_maintenance5 = false;
VkPhysicalDeviceProperties g_props;
u32 g_texels = 0;  // the most elements of a texel buffer: maxTexelBufferElements, or fewer for a test
PFN_vkGetMemoryFdKHR p_fd;
PFN_vkCmdBindTransformFeedbackBuffersEXT p_bind_xfb;
PFN_vkCmdBeginTransformFeedbackEXT p_begin_xfb;
PFN_vkCmdEndTransformFeedbackEXT p_end_xfb;
PFN_vkCmdDrawIndirectByteCountEXT p_draw_xfb;
bool g_divisor = false, g_null = false, g_cube_arrays = false;
std::string g_lacks, g_lacks_more;  // of what Direct3D 11.0 has to have: all, and what no program can do without

u32 find_memory_type(u32 bits, VkMemoryPropertyFlags want, VkMemoryPropertyFlags avoid = 0) {
    for (int pass = 0; pass < 2; ++pass)
        for (u32 i = 0; i < g_memory.memoryTypeCount; ++i) {
            auto f = g_memory.memoryTypes[i].propertyFlags;
            if ((bits >> i & 1) && (f & want) == want && (pass || !(f & (avoid | VK_MEMORY_PROPERTY_PROTECTED_BIT | VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT))))
                return i;
        }
    return UINT32_MAX;
}

u32 memory_type(u32 bits, VkMemoryPropertyFlags want, VkMemoryPropertyFlags avoid = 0) {
    u32 t = find_memory_type(bits, want, avoid);
    if (t == UINT32_MAX) die("no such memory");
    return t;
}

void init_device() {
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.apiVersion = VK_API_VERSION_1_3;
    VkInstanceCreateInfo ic{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ic.pApplicationInfo = &app;
    VK(vkCreateInstance(&ic, nullptr, &g_instance));
    u32 n = 1;
    vkEnumeratePhysicalDevices(g_instance, &n, &g_physical);
    if (!n) die("no Vulkan device");
    vkGetPhysicalDeviceProperties(g_physical, &g_props);
    if (g_header) snprintf(g_header->name, sizeof g_header->name, "%s", g_props.deviceName);
    if (g_probe) {
        auto v = g_props.apiVersion;
        printf("gpu %s\nvulkan %u.%u.%u\ndriver %x\n", g_props.deviceName, VK_API_VERSION_MAJOR(v), VK_API_VERSION_MINOR(v),
               VK_API_VERSION_PATCH(v), g_props.driverVersion);
        fflush(stdout);  // it may crash after this
    }
    if (g_props.apiVersion < VK_API_VERSION_1_3) die("Vulkan is older than 1.3", int(g_props.apiVersion));
    vkGetPhysicalDeviceMemoryProperties(g_physical, &g_memory);
    n = 0;
    vkEnumerateDeviceExtensionProperties(g_physical, nullptr, &n, nullptr);
    std::vector<VkExtensionProperties> have(n);
    vkEnumerateDeviceExtensionProperties(g_physical, nullptr, &n, have.data());
    std::vector<const char*> use;
    auto want = [&](const char* name) {
        for (auto& e : have)
            if (!strcmp(e.extensionName, name)) {
                use.push_back(name);
                return true;
            }
        log("[gpu] no %s", name);
        return false;
    };
    want("VK_KHR_external_memory_fd");
    if (g_verbose) log("[gpu] %s, %u vertex bindings", g_props.deviceName, g_props.limits.maxVertexInputBindings);
    VkPhysicalDeviceVulkan13Features v13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    VkPhysicalDeviceVulkan12Features v12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &v13};
    VkPhysicalDeviceVulkan11Features v11{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES, &v12};
    VkPhysicalDeviceFeatures2 f{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &v11};
    void** tail = &v13.pNext;
    VkPhysicalDeviceTransformFeedbackFeaturesEXT xfb{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TRANSFORM_FEEDBACK_FEATURES_EXT};
    VkPhysicalDeviceRobustness2FeaturesEXT robust{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ROBUSTNESS_2_FEATURES_EXT};
    VkPhysicalDeviceVertexAttributeDivisorFeaturesEXT divisor{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VERTEX_ATTRIBUTE_DIVISOR_FEATURES_EXT};
    VkPhysicalDeviceMaintenance5FeaturesKHR m5{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_5_FEATURES_KHR};
    auto chain = [&](auto& s) { *tail = &s, tail = &s.pNext; };
    bool has_xfb = want("VK_EXT_transform_feedback");
    if (has_xfb) chain(xfb);
    if (want("VK_EXT_robustness2")) chain(robust);
    if (want("VK_EXT_vertex_attribute_divisor")) chain(divisor);
    g_has_maintenance5 = want("VK_KHR_maintenance5");
    if (g_has_maintenance5) chain(m5);
    VkPhysicalDeviceCustomBorderColorFeaturesEXT border{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_CUSTOM_BORDER_COLOR_FEATURES_EXT};
    if (want("VK_EXT_custom_border_color")) chain(border);
    VkPhysicalDevice4444FormatsFeaturesEXT f4444{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_4444_FORMATS_FEATURES_EXT};
    if (want("VK_EXT_4444_formats")) chain(f4444);
    vkGetPhysicalDeviceFeatures2(g_physical, &f);
    if (has_xfb) {
        VkPhysicalDeviceTransformFeedbackPropertiesEXT xp{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TRANSFORM_FEEDBACK_PROPERTIES_EXT};
        VkPhysicalDeviceProperties2 pp{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &xp};
        vkGetPhysicalDeviceProperties2(g_physical, &pp);
        g_stream_queries = xp.transformFeedbackQueries;
    }
    g_custom_border = border.customBorderColors && border.customBorderColorWithoutFormat;
    g_divisor = divisor.vertexAttributeInstanceRateDivisor;
    g_null = robust.nullDescriptor;
    g_cube_arrays = f.features.imageCubeArray;
    if (const char* v = getenv("POCKETNT_GPU_NULL"); v && *v == '0') g_null = robust.nullDescriptor = VK_FALSE;  // to test the way without
    g_texels = g_props.limits.maxTexelBufferElements;
    if (const char* v = getenv("POCKETNT_GPU_TEXELS")) g_texels = std::min(g_texels, u32(std::max(1, atoi(v))));  // the same
    if (!v13.dynamicRendering) die("no dynamic rendering");
    if (!g_null) log("[gpu] no null descriptors: small objects take the place of what is not bound");
    // Feature level 11.0 is all or nothing: a program that is told of it may use everything in it.
    auto need = [](bool have, const char* what, u32 bit = 0) {
        if (have) return;
        g_lacks += (g_lacks.empty() ? "" : ", ") + std::string(what);
        g_header->lacks |= bit;
        if (!bit) g_lacks_more += (g_lacks_more.empty() ? "" : ", ") + std::string(what);
    };
    need(has_xfb && xfb.transformFeedback && g_stream_queries, "stream output", LacksStreamOut);
    need(f.features.geometryShader, "geometry shaders", LacksGeometry);
    need(f.features.tessellationShader, "tessellation");
    need(f.features.independentBlend && f.features.dualSrcBlend, "blending of its kinds");
    need(f.features.multiViewport, "several viewports");
    need(f.features.imageCubeArray, "arrays of cubes");
    need(f.features.fillModeNonSolid, "wire frames");
    need(f.features.depthClamp && f.features.depthBiasClamp, "depth clamping");
    need(f.features.fragmentStoresAndAtomics, "unordered access in pixel shaders");
    need(f.features.shaderClipDistance && f.features.shaderCullDistance, "clip distances", LacksClips);
    need(f.features.sampleRateShading, "shading of samples");
    need(f.features.samplerAnisotropy, "anisotropic filters");
    need(f.features.occlusionQueryPrecise, "exact occlusion queries");
    need(f.features.fullDrawIndexUint32, "32-bit indices");
    f.features.robustBufferAccess = VK_FALSE;  // the arenas are the process's own memory
    robust.robustBufferAccess2 = VK_FALSE;
    f.features.pipelineStatisticsQuery = VK_FALSE;
    u32 qn = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(g_physical, &qn, nullptr);
    std::vector<VkQueueFamilyProperties> qprops(qn);
    vkGetPhysicalDeviceQueueFamilyProperties(g_physical, &qn, qprops.data());
    g_queue_family = UINT32_MAX;
    for (u32 i = 0; i < qn; ++i) {
        if ((qprops[i].queueFlags & (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) == (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) {
            g_queue_family = i;
            break;
        }
    }
    if (g_queue_family == UINT32_MAX) die("no graphics/compute queue");
    float priority = 1;
    VkDeviceQueueCreateInfo q{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    q.queueFamilyIndex = g_queue_family;
    q.queueCount = 1;
    q.pQueuePriorities = &priority;
    VkDeviceCreateInfo dc{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &f};
    dc.queueCreateInfoCount = 1;
    dc.pQueueCreateInfos = &q;
    dc.enabledExtensionCount = u32(use.size());
    dc.ppEnabledExtensionNames = use.data();
    VK(vkCreateDevice(g_physical, &dc, nullptr, &g_dev));
    vkGetDeviceQueue(g_dev, g_queue_family, 0, &g_queue);
    auto proc = [&](auto& p, const char* name) { p = reinterpret_cast<std::remove_reference_t<decltype(p)>>(vkGetDeviceProcAddr(g_dev, name)); };
    proc(p_fd, "vkGetMemoryFdKHR");
    if (has_xfb && xfb.transformFeedback) {
        proc(p_bind_xfb, "vkCmdBindTransformFeedbackBuffersEXT");
        proc(p_begin_xfb, "vkCmdBeginTransformFeedbackEXT");
        proc(p_end_xfb, "vkCmdEndTransformFeedbackEXT");
        proc(p_draw_xfb, "vkCmdDrawIndirectByteCountEXT");
    }

    VkFormatProperties bc7;
    vkGetPhysicalDeviceFormatProperties(g_physical, VK_FORMAT_BC7_UNORM_BLOCK, &bc7);
    g_decode_bptc = !(bc7.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT);
    g_emulate_a8 = !g_has_maintenance5;
    for (u32 i = 1; i < 132; ++i) {
        Format x = format_of(i);
        u8 r = 0;
        VkFormatProperties p{}, d{};
        if (x.color) vkGetPhysicalDeviceFormatProperties(g_physical, x.color, &p);
        if (x.depth) vkGetPhysicalDeviceFormatProperties(g_physical, x.depth, &d);
        auto o = p.optimalTilingFeatures | (x.color ? 0 : d.optimalTilingFeatures);
        if (o & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT) r |= Sampled;
        if (o & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT) r |= Filtered;
        if (o & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT) r |= Target;
        if (o & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT) r |= Blendable;
        if (o & VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT) r |= Storage;
        if (d.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) r |= Depth;
        if (p.bufferFeatures & VK_FORMAT_FEATURE_VERTEX_BUFFER_BIT) r |= Vertex;
        if (x.block > 1) r &= Sampled | Filtered;
        g_header->formats[i] = r;
        if (x.block > 1 && !(r & Sampled)) need(false, ("block format " + std::to_string(i)).c_str());
    }
    if (!g_lacks.empty()) log("[gpu] for Direct3D 11.0 the phone's GPU lacks: %s", g_lacks.c_str());
    auto s = g_props.limits.framebufferColorSampleCounts & g_props.limits.framebufferDepthSampleCounts;
    g_header->max_samples = s & 0xE;
    g_header->timestamp_frequency = u64(1e9 / g_props.limits.timestampPeriod);
}

// ---- memory ----

struct Arena {
    VkDeviceMemory memory;
    VkBuffer buffer;
    u8* map;
    u64 size;
    bool cached;
    u8* gpu = nullptr;  // copied: the GPU has memory of its own, here; `map` is what the other process sees
    bool back = false;
};
std::mutex g_arena_mu;
Arena g_arenas[1024];
std::atomic<u32> g_arena_count{0};

// Gives back what an arena has got so far, and says why there is none.
int no_arena(const Arena& a, int fd, const char* what, int why) {
    log("[gpu] no arena of %llu MB: %s (%d)", static_cast<unsigned long long>(a.size >> 20), what, why);
    if (a.memory) vkFreeMemory(g_dev, a.memory, nullptr);  // and with it where it is mapped
    if (a.buffer) vkDestroyBuffer(g_dev, a.buffer, nullptr);
    if (a.gpu && a.map) munmap(a.map, a.size);
    if (fd >= 0) close(fd);
    return -1;
}
int keep_arena(const Arena& a, int fd) {
    std::lock_guard lk(g_arena_mu);
    u32 n = g_arena_count;
    if (n >= std::size(g_arenas) - 1) return no_arena(a, fd, "there are too many", int(n));
    g_arenas[n + 1] = a;  // number 0 is none
    g_arena_count = n + 1;
    return fd;
}

int make_copied_arena(const ArenaRequest& q) {
    Arena a{};
    a.size = q.size, a.back = q.kind == Readback;
    int fd = int(syscall(SYS_memfd_create, "arena", MFD_CLOEXEC));
    if (fd < 0 || ftruncate(fd, off_t(q.size))) return no_arena(a, fd, "memory for both", errno);
    void* m = mmap(nullptr, q.size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (m == MAP_FAILED) return no_arena(a, fd, "memory for both, mapped", errno);
    a.map = static_cast<u8*>(m);
    a.gpu = a.map;  // until the GPU's is mapped: this one is not the GPU's
    VkBufferCreateInfo bc{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, nullptr, 0, q.size, 0x1FF};
    if (VkResult r = vkCreateBuffer(g_dev, &bc, nullptr, &a.buffer)) return no_arena(a, fd, "a buffer", r);
    VkMemoryRequirements r;
    vkGetBufferMemoryRequirements(g_dev, a.buffer, &r);
    u32 t = UINT32_MAX;
    if (a.back) t = find_memory_type(r.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT);
    if (t == UINT32_MAX) t = find_memory_type(r.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (t == UINT32_MAX) t = find_memory_type(r.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
    if (t == UINT32_MAX) return no_arena(a, fd, "a kind of memory that both can use", int(r.memoryTypeBits));
    a.cached = !(g_memory.memoryTypes[t].propertyFlags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    VkMemoryAllocateInfo ma{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, r.size, t};
    if (VkResult e = vkAllocateMemory(g_dev, &ma, nullptr, &a.memory)) return no_arena(a, fd, "the GPU's memory", e);
    void* gpu = nullptr;
    if (VkResult e = vkBindBufferMemory(g_dev, a.buffer, a.memory, 0)) return no_arena(a, fd, "the GPU's memory, bound", e);
    if (VkResult e = vkMapMemory(g_dev, a.memory, 0, VK_WHOLE_SIZE, 0, &gpu)) return no_arena(a, fd, "the GPU's memory, mapped", e);
    a.gpu = static_cast<u8*>(gpu);
    return keep_arena(a, fd);
}

int make_arena(const ArenaRequest& q) {
    if (!p_fd) return make_copied_arena(q);
    constexpr auto kFd = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT;
    Arena a{};
    a.size = q.size;
    const bool readback = q.kind == Readback;
    VkBufferUsageFlags usage = 0x1FF;
    if (p_begin_xfb) usage |= VK_BUFFER_USAGE_TRANSFORM_FEEDBACK_BUFFER_BIT_EXT | VK_BUFFER_USAGE_TRANSFORM_FEEDBACK_COUNTER_BUFFER_BIT_EXT;
    VkPhysicalDeviceExternalBufferInfo ebi{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_BUFFER_INFO};
    ebi.usage = usage;
    ebi.handleType = kFd;
    VkExternalBufferProperties ebp{VK_STRUCTURE_TYPE_EXTERNAL_BUFFER_PROPERTIES};
    vkGetPhysicalDeviceExternalBufferProperties(g_physical, &ebi, &ebp);
    const auto ef = ebp.externalMemoryProperties.externalMemoryFeatures;
    if (!(ef & VK_EXTERNAL_MEMORY_FEATURE_EXPORTABLE_BIT)) return no_arena(a, -1, "the GPU exports no such buffer", int(ef));

    VkExternalMemoryBufferCreateInfo xb{VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO, nullptr, kFd};
    VkBufferCreateInfo bc{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, &xb, 0, q.size, usage};
    if (VkResult e = vkCreateBuffer(g_dev, &bc, nullptr, &a.buffer)) return no_arena(a, -1, "a buffer", e);
    VkMemoryRequirements r;
    vkGetBufferMemoryRequirements(g_dev, a.buffer, &r);
    constexpr u32 kSeen = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT, kSame = kSeen | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, kCached = VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
    u32 t = readback ? find_memory_type(r.memoryTypeBits, kSeen | kCached) : find_memory_type(r.memoryTypeBits, kSame, kCached);
    if (t == UINT32_MAX) t = find_memory_type(r.memoryTypeBits, kSame);
    if (t == UINT32_MAX) t = find_memory_type(r.memoryTypeBits, kSeen);
    if (t == UINT32_MAX) return no_arena(a, -1, "a kind of memory that both can use", int(r.memoryTypeBits));
    a.cached = !(g_memory.memoryTypes[t].propertyFlags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    VkMemoryDedicatedAllocateInfo da{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO, nullptr, VK_NULL_HANDLE, a.buffer};
    VkExportMemoryAllocateInfo xa{VK_STRUCTURE_TYPE_EXPORT_MEMORY_ALLOCATE_INFO, ef & VK_EXTERNAL_MEMORY_FEATURE_DEDICATED_ONLY_BIT ? &da : nullptr, kFd};
    VkMemoryAllocateInfo ma{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &xa, r.size, t};
    if (VkResult e = vkAllocateMemory(g_dev, &ma, nullptr, &a.memory)) return no_arena(a, -1, "the GPU's memory", e);
    void* map = nullptr;
    if (VkResult e = vkBindBufferMemory(g_dev, a.buffer, a.memory, 0)) return no_arena(a, -1, "the GPU's memory, bound", e);
    if (VkResult e = vkMapMemory(g_dev, a.memory, 0, VK_WHOLE_SIZE, 0, &map)) return no_arena(a, -1, "the GPU's memory, mapped", e);
    a.map = static_cast<u8*>(map);
    VkMemoryGetFdInfoKHR gi{VK_STRUCTURE_TYPE_MEMORY_GET_FD_INFO_KHR, nullptr, a.memory, kFd};
    int fd = -1;
    if (VkResult e = p_fd(g_dev, &gi, &fd); e || fd < 0) return no_arena(a, -1, "the GPU's memory, exported", e);
    return keep_arena(a, fd);
}

// The kernel's requests, on a thread of their own: whoever asks is about to write to that memory.
void socket_thread() {
    for (;;) {
        ArenaRequest q;
        ssize_t n;
        do n = recv(0, &q, sizeof q, 0);
        while (n < 0 && errno == EINTR);
        if (n != sizeof q) _exit(0);  // the process has ended
        int fd = make_arena(q);
        u32 number = fd < 0 ? 0 : g_arena_count.load();
        msghdr m{};
        iovec io{&number, sizeof number};
        m.msg_iov = &io;
        m.msg_iovlen = 1;
        alignas(cmsghdr) char ctl[CMSG_SPACE(sizeof(int))];
        if (fd >= 0) {
            m.msg_control = ctl;
            m.msg_controllen = sizeof ctl;
            cmsghdr* c = CMSG_FIRSTHDR(&m);
            c->cmsg_level = SOL_SOCKET;
            c->cmsg_type = SCM_RIGHTS;
            c->cmsg_len = CMSG_LEN(sizeof(int));
            memcpy(CMSG_DATA(c), &fd, sizeof fd);
        }
        if (sendmsg(0, &m, MSG_NOSIGNAL) < 0) _exit(0);
        if (fd >= 0) close(fd);
    }
}

// Memory for images: pieces of large blocks.
struct Piece {
    u32 block = ~0u;
    u64 offset = 0, size = 0;
};
struct MemoryBlock {
    VkDeviceMemory memory = {};
    u32 type = 0;
    std::vector<std::pair<u64, u64>> free;  // offset, size; in order
    u64 size = 0;
};
std::vector<MemoryBlock> g_blocks;

Piece take_memory(const VkMemoryRequirements& r) {
    u32 t = memory_type(r.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
    u64 align = std::max<u64>(r.alignment, 4096), size = (r.size + 4095) & ~4095ull;
    for (u32 pass = 0; pass < 2; ++pass) {
        for (u32 b = 0; b < g_blocks.size(); ++b) {
            auto& m = g_blocks[b];
            if (m.type != t || !m.memory) continue;
            for (size_t i = 0; i < m.free.size(); ++i) {
                auto [at, room] = m.free[i];
                u64 start = (at + align - 1) & ~(align - 1);
                if (start + size > at + room) continue;
                m.free.erase(m.free.begin() + long(i));
                if (at + room > start + size) m.free.insert(m.free.begin() + long(i), {start + size, at + room - start - size});
                if (start > at) m.free.insert(m.free.begin() + long(i), {at, start - at});
                return {b, start, size};
            }
        }
        if (pass) break;
        MemoryBlock m;
        m.type = t;
        m.size = std::max<u64>(size, size > 16u << 20 ? size : 64u << 20);
        VkMemoryAllocateInfo ma{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, m.size, t};
        if (VkResult e = vkAllocateMemory(g_dev, &ma, nullptr, &m.memory)) die("out of memory", e);
        m.free.push_back({0, m.size});
        u32 at = 0;
        while (at < g_blocks.size() && g_blocks[at].memory) ++at;
        if (at == g_blocks.size()) g_blocks.push_back({});
        g_blocks[at] = std::move(m);
    }
    die("memory allocation");
}
void give_memory(const Piece& p) {
    if (p.block == ~0u) return;
    auto& m = g_blocks[p.block];
    auto it = std::lower_bound(m.free.begin(), m.free.end(), std::pair<u64, u64>{p.offset, 0});
    it = m.free.insert(it, {p.offset, p.size});
    if (auto next = it + 1; next != m.free.end() && it->first + it->second == next->first) it->second += next->second, m.free.erase(next);
    if (it != m.free.begin())
        if (auto before = it - 1; before->first + before->second == it->first) before->second += it->second, m.free.erase(it);
    if (m.free.size() == 1 && m.free[0].second == m.size) {
        vkFreeMemory(g_dev, m.memory, nullptr);
        m = {};
    }
}

// ---- objects ----

struct Image {
    VkImage image = {};
    Piece memory;
    ImageCmd is{};
    Format format;
    bool deep = false;  // a depth format
    VkFormat vk() const { return deep ? format.depth : format.color; }
    VkImageAspectFlags aspects() const {
        if (!deep) return VK_IMAGE_ASPECT_COLOR_BIT;
        bool s = format.depth == VK_FORMAT_D24_UNORM_S8_UINT || format.depth == VK_FORMAT_D32_SFLOAT_S8_UINT;
        return VK_IMAGE_ASPECT_DEPTH_BIT | (s ? VK_IMAGE_ASPECT_STENCIL_BIT : 0);
    }
    u32 width(u32 mip) const { return std::max(1u, is.width >> mip); }
    u32 height(u32 mip) const { return std::max(1u, is.height >> mip); }
    u32 depth(u32 mip) const { return std::max(1u, is.depth >> mip); }
};
struct Buffer {
    Place at;
    u32 size = 0, bind = 0, stride = 0;
    bool by_gpu = false;
};
struct View {
    ViewCmd is{};
    VkImageView view = {};
    VkBufferView texels = {};
    Place texels_at;
    VkFormat format = VK_FORMAT_UNDEFINED;
    u32 width = 0, height = 0, samples = 1, type = 0;
    std::shared_ptr<Image> image;
    std::vector<std::pair<u32, VkImageView>> other;  // the same as other dimensions
};
struct Variant {
    dxbc::Key key;
    dxbc::Info info;
    VkShaderModule module = {};
    VkDescriptorSetLayout set = {};
    std::vector<VkDescriptorPoolSize> sizes;
    std::vector<dxbc::Slot> constants;  // in the order of their bindings
};
struct Shader {
    std::vector<u32> code;
    std::vector<dxbc::StreamOut> so;
    u32 so_stride[4] = {};
    dxbc::Stage stage;
    std::vector<std::unique_ptr<Variant>> variants;
    bool failed = false;
};
struct InputLayout {
    std::vector<LayoutElement> elements;
    std::vector<u32> slots;  // Direct3D has 32 of them, the GPU may have only 16 bindings: those that are used, in a row
    u32 binding(u32 slot) const {
        return u32(std::find(slots.begin(), slots.end(), slot) - slots.begin());
    }
};
template <typename Cmd>
struct State {
    Cmd is{};
};

template <typename V>
struct Table {
    std::vector<std::shared_ptr<V>> at;
    std::shared_ptr<V>& operator[](u32 i) {
        if (i >= at.size()) at.resize(i + 64);
        return at[i];
    }
    V* get(u32 i) { return i && i < at.size() ? at[i].get() : nullptr; }
};
Table<Image> g_images;
Table<Buffer> g_buffers;
Table<View> g_views;
Table<Shader> g_shaders;
Table<InputLayout> g_layouts;
Table<State<BlendCmd>> g_blends;
Table<State<DepthCmd>> g_depths;
Table<State<RasterCmd>> g_rasters;
struct SamplerState {
    VkSampler sampler = {};
};
Table<SamplerState> g_samplers;

// ---- submissions ----

enum PoolKind { OcclusionPool, TimestampPool, StreamPool, kPools };
constexpr u32 kQuerySlots = 4096;
VkQueryPool g_pools[kPools];
std::vector<u32> g_free_slots[kPools];
std::mutex g_slot_mu;

// A query of the GPU's. Those of Direct3D that run at the same time share it: Vulkan has one of a
// kind at a time, so each stretch between two edges gets its own.
struct QuerySlot {
    PoolKind pool;
    u32 at;
    explicit QuerySlot(PoolKind p) : pool(p) {
        for (;; usleep(500)) {
            std::lock_guard lk(g_slot_mu);
            auto& f = g_free_slots[p];
            if (f.empty()) continue;
            at = f.back();
            f.pop_back();
            break;
        }
        vkResetQueryPool(g_dev, g_pools[p], at, 1);
    }
    ~QuerySlot() {
        std::lock_guard lk(g_slot_mu);
        g_free_slots[pool].push_back(at);
    }
};
using Slots = std::vector<std::shared_ptr<QuerySlot>>;

struct Finished {  // a query whose results are due with a submission
    QueryType type;
    Place to;
    Slots slots;
};
struct Submission {
    VkCommandPool pool = {};
    VkCommandBuffer cmd = {};
    VkFence fence = {};
    std::vector<VkDescriptorPool> pools;
    size_t pool_at = 0;
    std::vector<std::function<void()>> trash;
    std::vector<Finished> queries;
    std::vector<Place> read_at;
    std::vector<u64> read_size;
    u32 serial = 0;
};
std::mutex g_mu;
std::condition_variable g_cv;
std::deque<Submission*> g_running;
std::vector<Submission*> g_idle;

// Copied memory that the GPU writes to: until a submission before this one has brought its results, `map` is the older one.
void wait_for_results(const Place& p, u64 size) {
    std::unique_lock lk(g_mu);
    g_cv.wait(lk, [&] {
        for (auto* s : g_running)
            for (size_t i = 0; i < s->read_at.size(); ++i)
                if (auto& r = s->read_at[i]; r.arena == p.arena && r.offset < p.offset + size && p.offset < r.offset + s->read_size[i]) return false;
        return true;
    });
}

void sync_range(const Place& p, u64 size, bool to_gpu) {
    auto& a = g_arenas[p.arena];
    if (p.offset + size > a.size) size = a.size - p.offset;
    if (a.gpu && to_gpu) {
        // Also memory to read back: staging textures are there, and programs write into those as well.
        if (a.back) wait_for_results(p, size);
        memcpy(a.gpu + p.offset, a.map + p.offset, size);
    }
    if (a.cached) {
        u64 atom = std::max<u64>(g_props.limits.nonCoherentAtomSize, 1), start = p.offset / atom * atom, end = std::min(a.size, (p.offset + size + atom - 1) / atom * atom);
        VkMappedMemoryRange r{VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE, nullptr, a.memory, start, end - start};
        if (to_gpu) vkFlushMappedMemoryRanges(g_dev, 1, &r);
        else vkInvalidateMappedMemoryRanges(g_dev, 1, &r);
    }
    if (a.gpu && !to_gpu) memcpy(a.map + p.offset, a.gpu + p.offset, size);
}

std::vector<std::pair<Place, u64>> g_touched;
void touch(const Buffer* b) {
    if (!b || b->by_gpu || !g_arenas[b->at.arena].gpu) return;
    for (size_t i = g_touched.size(); i-- > 0 && i + 8 > g_touched.size();)
        if (g_touched[i].first.arena == b->at.arena && g_touched[i].first.offset == b->at.offset) return;
    g_touched.push_back({b->at, b->size});
}
// The GPU is about to write to it: all that the program has put there goes first, and from then on the GPU's memory is the newer
// one. What the program writes afterwards comes with another piece of memory (MoveBuffer).
void touch_to_write(Buffer* b) {
    touch(b);
    if (b) b->by_gpu = true;
}

void finish_query(const Finished& q) {
    auto* out = reinterpret_cast<QueryResult*>(g_arenas[q.to.arena].map + q.to.offset);
    u64 sum[2] = {};
    for (auto& s : q.slots) {
        u64 v[2] = {};
        u32 n = s->pool == StreamPool ? 16 : 8;
        vkGetQueryPoolResults(g_dev, g_pools[s->pool], s->at, 1, n, v, n, VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT);
        sum[0] += v[0], sum[1] += v[1];
    }
    out->value[0] = q.type == QueryType::OcclusionAny ? sum[0] != 0 : sum[0];
    out->value[1] = sum[1];
}

void completion_thread() {
    for (;;) {
        Submission* s;
        {
            std::unique_lock lk(g_mu);
            g_cv.wait(lk, [] { return !g_running.empty(); });
            s = g_running.front();
        }
        VkResult r = vkWaitForFences(g_dev, 1, &s->fence, VK_TRUE, ~0ull);
        if (r != VK_SUCCESS) die("the GPU has stopped", r);
        for (size_t i = 0; i < s->read_at.size(); ++i) sync_range(s->read_at[i], s->read_size[i], false);
        for (auto& q : s->queries) finish_query(q);
        std::atomic_thread_fence(std::memory_order_seq_cst);
        g_header->completed = s->serial;
        std::atomic_thread_fence(std::memory_order_seq_cst);
        if (g_header->waiting) wake(&g_header->completed);
        std::lock_guard lk(g_mu);
        g_running.pop_front();
        g_idle.push_back(s);
        g_cv.notify_all();
    }
}

Submission* g_now;
VkCommandBuffer g_cmd;

void start_submission() {
    Submission* s = nullptr;
    {
        std::unique_lock lk(g_mu);
        g_cv.wait(lk, [] { return !g_idle.empty() || g_running.size() < 6; });
        if (!g_idle.empty()) s = g_idle.back(), g_idle.pop_back();
    }
    if (!s) {
        s = new Submission;
        VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        pi.queueFamilyIndex = g_queue_family;
        VK(vkCreateCommandPool(g_dev, &pi, nullptr, &s->pool));
        VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, s->pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
        VK(vkAllocateCommandBuffers(g_dev, &ai, &s->cmd));
        VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        VK(vkCreateFence(g_dev, &fi, nullptr, &s->fence));
    } else {
        for (auto& t : s->trash) t();
        s->trash.clear();
        s->queries.clear();
        s->read_at.clear();
        s->read_size.clear();
        vkResetFences(g_dev, 1, &s->fence);
        vkResetCommandPool(g_dev, s->pool, 0);
        for (auto p : s->pools) vkResetDescriptorPool(g_dev, p, 0);
        s->pool_at = 0;
    }
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    VK(vkBeginCommandBuffer(s->cmd, &bi));
    g_now = s;
    g_cmd = s->cmd;
}
void later(std::function<void()> f) { g_now->trash.push_back(std::move(f)); }

VkDescriptorSet take_set(VkDescriptorSetLayout layout) {
    for (;; ++g_now->pool_at) {
        if (g_now->pool_at == g_now->pools.size()) {
            constexpr u32 n = 1024;
            VkDescriptorPoolSize z[] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, n * 4}, {VK_DESCRIPTOR_TYPE_SAMPLER, n * 4}, {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, n * 6},
                                        {VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, n}, {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, n * 2}, {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, n},
                                        {VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, n}};
            VkDescriptorPoolCreateInfo pi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, nullptr, 0, n, u32(std::size(z)), z};
            VkDescriptorPool p;
            VK(vkCreateDescriptorPool(g_dev, &pi, nullptr, &p));
            g_now->pools.push_back(p);
        }
        VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, g_now->pools[g_now->pool_at], 1, &layout};
        VkDescriptorSet s;
        if (vkAllocateDescriptorSets(g_dev, &ai, &s) == VK_SUCCESS) return s;
    }
}

// ---- barriers ----

void barrier() {  // everything before is seen by everything after
    VkMemoryBarrier b{VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT};
    vkCmdPipelineBarrier(g_cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &b, 0, nullptr, 0, nullptr);
}
bool g_dirty = false;  // something was written since the last barrier
void before_use() {
    if (g_dirty) barrier();
    g_dirty = false;
}

// ---- pipelines ----

constexpr u32 kStages = 6;  // as Direct3D numbers them: pixel, vertex, geometry, hull, domain, compute
constexpr VkShaderStageFlagBits kStageBits[] = {VK_SHADER_STAGE_FRAGMENT_BIT, VK_SHADER_STAGE_VERTEX_BIT, VK_SHADER_STAGE_GEOMETRY_BIT,
                                                VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT, VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT, VK_SHADER_STAGE_COMPUTE_BIT};

VkDescriptorType descriptor_type(dxbc::Kind k) {
    using dxbc::Kind;
    switch (k) {
    case Kind::Constants: return VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
    case Kind::Sampler: return VK_DESCRIPTOR_TYPE_SAMPLER;
    case Kind::Texture: return VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    case Kind::TypedBuffer: return VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER;
    case Kind::Image: return VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
    case Kind::ImageBuffer: return VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER;
    default: return VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    }
}

// Says once what a program asks for beyond vertex and pixel shaders, for the question what it needs of a phone's GPU.
void uses(const char* what) {
    static std::vector<const char*> said;
    for (auto* s : said) if (s == what) return;
    said.push_back(what);
    log("[gpu] the program uses %s", what);
}

Variant* variant(Shader& s, dxbc::Key& key) {
    if (s.failed) return nullptr;
    for (auto& v : s.variants)
        if (v->key == key) return v.get();
    auto v = std::make_unique<Variant>();
    if (Shader* so = g_shaders.get(key.so_id)) {
        key.so = so->so;
        memcpy(key.so_stride, so->so_stride, sizeof key.so_stride);
    }
    v->key = key;
    std::vector<u32> spirv;
    std::string error;
    static constexpr u8 kSet[] = {1, 0, 2, 3, 4, 0};
    if (!dxbc::translate(s.code.data(), u32(s.code.size()), key, kSet[int(s.stage)], spirv, v->info, error)) {
        log("[gpu] a shader of stage %d cannot be translated: %s", int(s.stage), error.c_str());
        s.failed = true;
        return nullptr;
    }
    if (s.stage == dxbc::Stage::Geometry) uses("geometry shaders");
    if (s.stage == dxbc::Stage::Hull || s.stage == dxbc::Stage::Domain) uses("tessellation");
    if (s.stage == dxbc::Stage::Compute) uses("compute shaders");
    if (!s.so.empty()) uses("stream output");
    if (v->info.clips) uses("clip distances");
    for (auto& x : v->info.slots) if (x.binding >= dxbc::kUavs) uses("unordered access");
    VkShaderModuleCreateInfo mi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, nullptr, 0, spirv.size() * 4, spirv.data()};
    VK(vkCreateShaderModule(g_dev, &mi, nullptr, &v->module));
    std::sort(v->info.slots.begin(), v->info.slots.end(), [](auto& a, auto& b) { return a.binding < b.binding; });
    std::vector<VkDescriptorSetLayoutBinding> b;
    for (auto& x : v->info.slots) {
        b.push_back({x.binding, descriptor_type(x.kind), 1, VkShaderStageFlags(kStageBits[int(s.stage)]), nullptr});
        if (x.kind == dxbc::Kind::Constants) v->constants.push_back(x);
    }
    VkDescriptorSetLayoutCreateInfo li{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0, u32(b.size()), b.data()};
    VK(vkCreateDescriptorSetLayout(g_dev, &li, nullptr, &v->set));
    s.variants.push_back(std::move(v));
    return s.variants.back().get();
}

u64 hash(const void* p, size_t n, u64 h = 0xcbf29ce484222325) {
    auto* b = static_cast<const u8*>(p);
    for (; n >= 8; n -= 8, b += 8) {
        u64 v;
        memcpy(&v, b, 8);
        h = (h ^ v) * 0x9E3779B97F4A7C15;
        h ^= h >> 32;
    }
    for (; n; --n) h = (h ^ *b++) * 0x100000001b3;
    return h;
}
struct Bytes {
    std::vector<u8> b;
    bool operator==(const Bytes& o) const { return b == o.b; }
};
struct BytesHash {
    size_t operator()(const Bytes& k) const { return hash(k.b.data(), k.b.size()); }
};
VkPipelineCache g_cache;

// What the driver has compiled is kept in a file for the next time, one for all programs: the first pictures of a program
// that has been started before do not wait for the compiler. The file only saves time. One that is damaged, or from another
// GPU or version of its driver, is not shown to the driver at all.
struct CacheFile {
    char magic[8];
    u64 size, sum;  // of what follows, which is the driver's
};
constexpr char kCacheMagic[8] = {'P', 'N', 'T', 'P', 'I', 'P', 'E', '1'};
constexpr u64 kCacheLimit = 16u << 20;
u32 g_pipelines_built = 0, g_pipelines_saved = 0;
u64 g_cache_sum = 0;  // of the file as this process knows it

std::string pipeline_cache_path() {
    const char* tmp = getenv("TMPDIR");
    return tmp && *tmp ? std::string(tmp) + "/pntgpu.vkcache" : std::string();
}

std::vector<u8> read_pipeline_cache(u64& sum) {
    const std::string path = pipeline_cache_path();
    FILE* f = path.empty() ? nullptr : fopen(path.c_str(), "rbe");
    if (!f) return {};
    CacheFile h;
    std::vector<u8> data;
    if (fread(&h, sizeof h, 1, f) == 1 && !memcmp(h.magic, kCacheMagic, 8) && h.size >= sizeof(VkPipelineCacheHeaderVersionOne) && h.size <= kCacheLimit) {
        data.resize(h.size);
        if (fread(data.data(), 1, data.size(), f) != data.size() || hash(data.data(), data.size()) != h.sum) data.clear();
    }
    fclose(f);
    if (data.empty()) return log("[gpu] the kept pipelines are damaged"), data;
    VkPipelineCacheHeaderVersionOne v;
    memcpy(&v, data.data(), sizeof v);
    if (v.headerVersion != VK_PIPELINE_CACHE_HEADER_VERSION_ONE || v.vendorID != g_props.vendorID || v.deviceID != g_props.deviceID ||
        memcmp(v.pipelineCacheUUID, g_props.pipelineCacheUUID, VK_UUID_SIZE))
        return {};
    sum = h.sum;
    return data;
}

VkPipelineCache pipeline_cache(const std::vector<u8>& from) {
    VkPipelineCache c = {};
    VkPipelineCacheCreateInfo pc{VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO, nullptr, 0, from.size(), from.data()};
    return vkCreatePipelineCache(g_dev, &pc, nullptr, &c) ? VkPipelineCache{} : c;
}
void create_pipeline_cache() {
    if (auto kept = read_pipeline_cache(g_cache_sum); !kept.empty()) g_cache = pipeline_cache(kept);
    if (!g_cache) g_cache = pipeline_cache({});
}

// When there is nothing to draw: this takes some milliseconds. Other programs have a process like this one and may have
// written the file since; what they have compiled stays in it.
void save_pipeline_cache() {
    g_pipelines_saved = g_pipelines_built;
    const std::string path = pipeline_cache_path();
    if (path.empty() || !g_cache) return;
    u64 sum = g_cache_sum;
    if (auto kept = read_pipeline_cache(sum); !kept.empty() && sum != g_cache_sum)
        if (VkPipelineCache other = pipeline_cache(kept)) {
            vkMergePipelineCaches(g_dev, g_cache, 1, &other);
            vkDestroyPipelineCache(g_dev, other, nullptr);
        }
    size_t size = 0;
    if (vkGetPipelineCacheData(g_dev, g_cache, &size, nullptr) || !size || size > kCacheLimit) return;
    std::vector<u8> data(size);
    if (vkGetPipelineCacheData(g_dev, g_cache, &size, data.data()) || !size) return;
    CacheFile h{{}, size, hash(data.data(), size)};
    memcpy(h.magic, kCacheMagic, 8);
    const std::string part = path + "." + std::to_string(getpid());
    FILE* f = fopen(part.c_str(), "wbe");
    if (!f) return;
    bool ok = fwrite(&h, sizeof h, 1, f) == 1 && fwrite(data.data(), 1, size, f) == size;
    ok = !fclose(f) && ok;
    if (ok && !rename(part.c_str(), path.c_str())) g_cache_sum = h.sum;
    else unlink(part.c_str());
}
std::unordered_map<Bytes, VkPipelineLayout, BytesHash> g_pipeline_layouts;
VkDescriptorSetLayout g_empty_set;

VkPipelineLayout pipeline_layout(const VkDescriptorSetLayout* sets, u32 n) {
    Bytes k;
    k.b.assign(reinterpret_cast<const u8*>(sets), reinterpret_cast<const u8*>(sets + n));
    auto& l = g_pipeline_layouts[k];
    if (!l) {
        VkPipelineLayoutCreateInfo li{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, n, sets};
        VK(vkCreatePipelineLayout(g_dev, &li, nullptr, &l));
    }
    return l;
}

struct PipelineKey {
    Variant* stage[5];
    u32 layout, topology;
    BlendTarget blend[8];
    u32 coverage, sample_mask, samples;
    VkFormat color[8], depth, stencil;
    u32 fill, clip, bias, streams;
    u32 alpha_red;  // the targets (bits) that are an R8 in place of an A8
};
struct Pipeline {
    VkPipeline pipeline = {};
    VkPipelineLayout layout = {};
};
struct KeyHash {
    size_t operator()(const PipelineKey& k) const { return hash(&k, sizeof k); }
};
struct KeyEqual {
    bool operator()(const PipelineKey& a, const PipelineKey& b) const { return !memcmp(&a, &b, sizeof a); }
};
std::unordered_map<PipelineKey, Pipeline, KeyHash, KeyEqual> g_pipelines;

VkBlendFactor blend_factor(u32 f, bool alpha) {
    switch (f) {
    case 1: return VK_BLEND_FACTOR_ZERO;
    case 2: return VK_BLEND_FACTOR_ONE;
    case 3: return VK_BLEND_FACTOR_SRC_COLOR;
    case 4: return VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
    case 5: return VK_BLEND_FACTOR_SRC_ALPHA;
    case 6: return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    case 7: return VK_BLEND_FACTOR_DST_ALPHA;
    case 8: return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
    case 9: return VK_BLEND_FACTOR_DST_COLOR;
    case 10: return VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR;
    case 11: return VK_BLEND_FACTOR_SRC_ALPHA_SATURATE;
    case 14: return alpha ? VK_BLEND_FACTOR_CONSTANT_ALPHA : VK_BLEND_FACTOR_CONSTANT_COLOR;
    case 15: return alpha ? VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_ALPHA : VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR;
    case 16: return VK_BLEND_FACTOR_SRC1_COLOR;
    case 17: return VK_BLEND_FACTOR_ONE_MINUS_SRC1_COLOR;
    case 18: return VK_BLEND_FACTOR_SRC1_ALPHA;
    case 19: return VK_BLEND_FACTOR_ONE_MINUS_SRC1_ALPHA;
    }
    return VK_BLEND_FACTOR_ONE;
}

VkPrimitiveTopology topology_of(u32 t) {
    switch (t) {
    case 1: return VK_PRIMITIVE_TOPOLOGY_POINT_LIST;
    case 2: return VK_PRIMITIVE_TOPOLOGY_LINE_LIST;
    case 3: return VK_PRIMITIVE_TOPOLOGY_LINE_STRIP;
    case 5: return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
    case 10: return VK_PRIMITIVE_TOPOLOGY_LINE_LIST_WITH_ADJACENCY;
    case 11: return VK_PRIMITIVE_TOPOLOGY_LINE_STRIP_WITH_ADJACENCY;
    case 12: return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST_WITH_ADJACENCY;
    case 13: return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP_WITH_ADJACENCY;
    }
    return t >= 33 ? VK_PRIMITIVE_TOPOLOGY_PATCH_LIST : VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
}

Pipeline make_pipeline(const PipelineKey& k) {
    Pipeline p;
    VkDescriptorSetLayout sets[5];
    static constexpr u8 kOrder[5] = {1, 0, 2, 3, 4};  // set -> stage
    u32 n = 0;
    for (u32 i = 0; i < 5; ++i) {
        auto* v = k.stage[kOrder[i]];
        sets[i] = v ? v->set : g_empty_set;
        if (v) n = i + 1;
    }
    p.layout = pipeline_layout(sets, n);
    std::vector<VkPipelineShaderStageCreateInfo> stages;
    for (u32 i = 0; i < 5; ++i)
        if (k.stage[i]) stages.push_back({VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, kStageBits[i], k.stage[i]->module, "main", nullptr});

    std::vector<VkVertexInputBindingDescription> bindings;
    std::vector<VkVertexInputBindingDivisorDescriptionEXT> divisors;
    std::vector<VkVertexInputAttributeDescription> attributes;
    u32 covered = 0, needs = k.stage[1]->info.inputs;
    auto* l = g_layouts.get(k.layout);
    u32 nothing = l ? u32(l->slots.size()) : 0;
    if (l)
        for (auto& e : l->elements) {
            if (e.reg >= 32 || !(needs >> e.reg & 1) || (covered >> e.reg & 1)) continue;
            covered |= 1u << e.reg;
            u32 at = l->binding(e.slot);
            attributes.push_back({e.reg, at, format_of(e.format).color, e.offset});
            bool there = false;
            for (auto& b : bindings) there |= b.binding == at;
            if (there) continue;
            bindings.push_back({at, 0, e.per_instance ? VK_VERTEX_INPUT_RATE_INSTANCE : VK_VERTEX_INPUT_RATE_VERTEX});
            if (e.per_instance && e.step != 1) divisors.push_back({at, e.step});
        }
    if (needs & ~covered) {  // the layout does not have them: they read as nought
        static constexpr VkFormat kNothing[] = {VK_FORMAT_R32G32B32A32_SFLOAT, VK_FORMAT_R32G32B32A32_UINT, VK_FORMAT_R32G32B32A32_SINT};
        for (u32 i = 0; i < 32; ++i)
            if ((needs & ~covered) >> i & 1) attributes.push_back({i, nothing, kNothing[k.stage[1]->key.in[i]], 0});
        bindings.push_back({nothing, 0, VK_VERTEX_INPUT_RATE_INSTANCE});
    }
    VkPipelineVertexInputDivisorStateCreateInfoEXT di{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_DIVISOR_STATE_CREATE_INFO_EXT, nullptr, u32(divisors.size()), divisors.data()};
    VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO, divisors.empty() || !g_divisor ? nullptr : &di, 0,
                                            u32(bindings.size()), bindings.data(), u32(attributes.size()), attributes.data()};
    auto topology = topology_of(k.topology);
    bool strip = topology == VK_PRIMITIVE_TOPOLOGY_LINE_STRIP || topology == VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP ||
                 topology == VK_PRIMITIVE_TOPOLOGY_LINE_STRIP_WITH_ADJACENCY || topology == VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP_WITH_ADJACENCY;
    VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, nullptr, 0, topology, strip};
    VkPipelineTessellationStateCreateInfo ts{VK_STRUCTURE_TYPE_PIPELINE_TESSELLATION_STATE_CREATE_INFO, nullptr, 0, k.topology >= 33 ? k.topology - 32 : 1};
    VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    rs.depthClampEnable = !k.clip;
    rs.polygonMode = k.fill == 2 ? VK_POLYGON_MODE_LINE : VK_POLYGON_MODE_FILL;
    rs.depthBiasEnable = k.bias;
    rs.lineWidth = 1;
    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples = VkSampleCountFlagBits(k.samples);
    ms.pSampleMask = &k.sample_mask;
    ms.alphaToCoverageEnable = k.coverage;
    VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    VkPipelineColorBlendAttachmentState at[8]{};
    u32 colors = 0;
    for (u32 i = 0; i < 8; ++i) {
        auto& b = k.blend[i];
        if (k.color[i]) colors = i + 1;
        static constexpr VkBlendOp kOps[] = {VK_BLEND_OP_ADD, VK_BLEND_OP_ADD, VK_BLEND_OP_SUBTRACT, VK_BLEND_OP_REVERSE_SUBTRACT, VK_BLEND_OP_MIN, VK_BLEND_OP_MAX};
        if (k.alpha_red >> i & 1) {  // the shader's alpha comes in all four channels, and red is the target's alpha
            auto factor = [](u32 f) { return f == 7 ? VK_BLEND_FACTOR_DST_COLOR : f == 8 ? VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR : f == 11 ? VK_BLEND_FACTOR_ONE : blend_factor(f, true); };
            const auto src = factor(b.src_alpha), dst = factor(b.dst_alpha);
            const auto op = kOps[b.op_alpha % 6];
            at[i] = {b.enable, src, dst, op, VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ZERO, op, b.mask >> 3 & 1u};
            continue;
        }
        at[i] = {b.enable, blend_factor(b.src, false), blend_factor(b.dst, false), kOps[b.op % 6], blend_factor(b.src_alpha, true), blend_factor(b.dst_alpha, true),
                 kOps[b.op_alpha % 6], b.mask & 0xF};
    }
    VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    cb.attachmentCount = colors;
    cb.pAttachments = at;
    static constexpr VkDynamicState kDynamic[] = {
        VK_DYNAMIC_STATE_VIEWPORT_WITH_COUNT, VK_DYNAMIC_STATE_SCISSOR_WITH_COUNT, VK_DYNAMIC_STATE_BLEND_CONSTANTS, VK_DYNAMIC_STATE_STENCIL_REFERENCE,
        VK_DYNAMIC_STATE_STENCIL_COMPARE_MASK, VK_DYNAMIC_STATE_STENCIL_WRITE_MASK, VK_DYNAMIC_STATE_STENCIL_OP, VK_DYNAMIC_STATE_STENCIL_TEST_ENABLE,
        VK_DYNAMIC_STATE_DEPTH_TEST_ENABLE, VK_DYNAMIC_STATE_DEPTH_WRITE_ENABLE, VK_DYNAMIC_STATE_DEPTH_COMPARE_OP, VK_DYNAMIC_STATE_CULL_MODE,
        VK_DYNAMIC_STATE_FRONT_FACE, VK_DYNAMIC_STATE_DEPTH_BIAS, VK_DYNAMIC_STATE_VERTEX_INPUT_BINDING_STRIDE};
    VkPipelineDynamicStateCreateInfo dy{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, nullptr, 0, u32(std::size(kDynamic)), kDynamic};
    VkPipelineRenderingCreateInfo ri{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO, nullptr, 0, colors, k.color, k.depth, k.stencil};
    VkGraphicsPipelineCreateInfo gi{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &ri};
    gi.stageCount = u32(stages.size());
    gi.pStages = stages.data();
    gi.pVertexInputState = &vi;
    gi.pInputAssemblyState = &ia;
    gi.pTessellationState = k.stage[3] ? &ts : nullptr;
    gi.pViewportState = &vp;
    gi.pRasterizationState = &rs;
    gi.pMultisampleState = &ms;
    gi.pDepthStencilState = &ds;
    gi.pColorBlendState = &cb;
    gi.pDynamicState = &dy;
    gi.layout = p.layout;
    if (VkResult r = vkCreateGraphicsPipelines(g_dev, g_cache, 1, &gi, nullptr, &p.pipeline)) {
        log("[gpu] a pipeline cannot be made (%d)", r);
        p.pipeline = {};
    }
    ++g_pipelines_built;
    return p;
}

std::unordered_map<Variant*, Pipeline> g_compute;
Pipeline& compute_pipeline(Variant* v) {
    auto [it, fresh] = g_compute.try_emplace(v);
    auto& p = it->second;
    if (fresh) {
        p.layout = pipeline_layout(&v->set, 1);
        VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
        ci.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_COMPUTE_BIT, v->module, "main", nullptr};
        ci.layout = p.layout;
        if (VkResult r = vkCreateComputePipelines(g_dev, g_cache, 1, &ci, nullptr, &p.pipeline)) log("[gpu] a compute pipeline cannot be made (%d)", r);
        ++g_pipelines_built;
    }
    return p;
}

// ---- a Direct3D device's state ----

struct Stage {
    u32 shader = 0;
    u32 constants[16] = {}, constants_at[16] = {}, textures[128] = {}, samplers[16] = {};
    bool dirty = true;                 // the set has to be written again
    VkDescriptorSet set = {};          // the last one,
    Variant* set_for = nullptr;        // for this,
    VkBuffer set_buffers[16] = {};     // with constants from these arenas
    u32 offsets[16] = {};
    bool bound = false;
    u8 large[16] = {};                 // Key::large, for the textures that are bound now
};
struct Context {
    Stage stage[kStages];
    TargetsCmd targets{};
    UavsCmd compute{};
    VertexBuffer vertex[32] = {};
    u32 index = 0, index_format = 0, index_offset = 0;
    u32 topology = 0, layout = 0, blend = 0, blend_mask = ~0u, depth = 0, stencil_ref = 0, raster = 0;
    float factor[4] = {1, 1, 1, 1};
    ViewportsCmd viewports{};
    ScissorsCmd scissors{};
    StreamTargetsCmd streams{};
};
std::unordered_map<u32, std::unique_ptr<Context>> g_contexts;
Context* g_ctx;

// What the command buffer has. Everything is set again when `g_fresh` says so.
struct Recorded {
    bool rendering = false;
    bool fresh = true;       // nothing is set in this command buffer
    bool state = true;       // some dynamic state changed
    bool vertices = true;
    bool pipeline_dirty = true;
    VkPipeline pipeline = {};
    VkPipelineLayout layout = {};
    Variant* stages[5] = {};
} g_rec;

struct Clear {
    std::shared_ptr<View> view;
    ClearCmd is;
};
std::vector<Clear> g_clears;  // wait for the next rendering to their view

struct ActiveQuery {
    u32 id;
    QueryType type;
    Slots slots;
    PoolKind pool() const { return type == QueryType::StreamOut ? StreamPool : OcclusionPool; }
};
std::vector<ActiveQuery> g_queries;
std::shared_ptr<QuerySlot> g_counting[kPools];
bool g_restart = false;  // the queries that are open have to begin again

void end_rendering() {
    if (!g_rec.rendering) return;
    vkCmdEndRendering(g_cmd);
    g_rec.rendering = false;
    g_dirty = true;
}

VkClearValue clear_value(const ClearCmd& c, const View& v) {
    VkClearValue x{};
    if (v.is.kind == ViewKind::Depth) {
        x.depthStencil = {c.f[0], c.u[1]};
    } else if (v.type) {  // integers get the number itself
        for (int i = 0; i < 4; ++i) v.type == 1 ? x.color.uint32[i] = c.f[i] > 0 ? u32(c.f[i]) : 0 : x.color.int32[i] = int32_t(c.f[i]);
    } else {
        memcpy(x.color.float32, c.f, 16);
        if (format_of(v.is.format).view == 4) x.color.float32[0] = c.f[3];
    }
    return x;
}

void render_to(const std::shared_ptr<View>* color, u32 n, const std::shared_ptr<View>& depth, VkExtent2D none) {
    before_use();
    VkRenderingAttachmentInfo a[8], d{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO}, s;
    u32 w = ~0u, h = ~0u, layers = ~0u;
    auto attach = [&](VkRenderingAttachmentInfo& i, const std::shared_ptr<View>& v, u32 aspect) {
        i = {VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        if (!v || !v->view) return;
        i.imageView = v->view;
        i.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
        i.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
        i.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        w = std::min(w, v->width), h = std::min(h, v->height), layers = std::min(layers, std::max(1u, v->is.count));
        for (auto& c : g_clears)
            if (c.view == v && (!aspect || (c.is.flags & aspect))) {
                i.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
                i.clearValue = clear_value(c.is, *v);
            }
    };
    for (u32 i = 0; i < n; ++i) attach(a[i], color[i], 0);
    VkRenderingInfo r{VK_STRUCTURE_TYPE_RENDERING_INFO};
    if (depth) {
        attach(d, depth, 1);
        attach(s, depth, 2);
        r.pDepthAttachment = &d;
        if (depth->image->aspects() & VK_IMAGE_ASPECT_STENCIL_BIT) r.pStencilAttachment = &s;
    }
    if (w == ~0u) w = none.width, h = none.height, layers = 1;
    std::erase_if(g_clears, [&](auto& c) {
        if (c.view == depth) return true;
        for (u32 i = 0; i < n; ++i)
            if (color[i] == c.view) return true;
        return false;
    });
    r.renderArea.extent = {w, h};
    r.layerCount = layers;
    r.colorAttachmentCount = n;
    r.pColorAttachments = a;
    vkCmdBeginRendering(g_cmd, &r);
    g_rec.rendering = true;
}

// Does the clears that no rendering has taken up.
void flush_clears() {
    if (g_clears.empty()) return;
    end_rendering();
    while (!g_clears.empty()) {
        auto v = g_clears.back().view;
        if (v->is.kind == ViewKind::Depth) render_to(nullptr, 0, v, {});
        else render_to(&v, 1, nullptr, {});
        end_rendering();
        std::erase_if(g_clears, [&](auto& c) { return c.view == v; });
    }
}
// Before anything that is not drawing.
void outside() {
    flush_clears();
    end_rendering();
    before_use();
}

VkSampleCountFlagBits samples_of(u32 n) { return VkSampleCountFlagBits(n ? n : 1); }

bool begin_rendering() {
    auto& t = g_ctx->targets;
    if (g_rec.rendering) return true;
    std::shared_ptr<View> c[8], d = t.depth ? g_views[t.depth] : nullptr;
    u32 n = 0;
    for (u32 i = 0; i < 8; ++i)
        if (t.target[i] && (c[i] = g_views[t.target[i]])) n = i + 1;
    // A clear of a view that is not among them could be of the same image.
    for (auto& x : g_clears) {
        bool here = x.view == d;
        for (u32 i = 0; i < n; ++i) here |= x.view == c[i];
        if (!here) {
            flush_clears();
            break;
        }
    }
    VkExtent2D none{1, 1};
    if (g_ctx->viewports.count) none = {u32(std::max(1.f, g_ctx->viewports.v[0][0] + g_ctx->viewports.v[0][2])), u32(std::max(1.f, g_ctx->viewports.v[0][1] + g_ctx->viewports.v[0][3]))};
    render_to(c, n, d, none);
    return true;
}

// ---- views ----

VkImageViewType view_type(u32 dim) {
    switch (dim) {
    case dxbc::Tex1D: return VK_IMAGE_VIEW_TYPE_1D;
    case dxbc::Tex1DArray: return VK_IMAGE_VIEW_TYPE_1D_ARRAY;
    case dxbc::Tex2DArray: case dxbc::Tex2DMSArray: return VK_IMAGE_VIEW_TYPE_2D_ARRAY;
    case dxbc::Tex3D: return VK_IMAGE_VIEW_TYPE_3D;
    case dxbc::Cube: return VK_IMAGE_VIEW_TYPE_CUBE;
    case dxbc::CubeArray: return VK_IMAGE_VIEW_TYPE_CUBE_ARRAY;
    }
    return VK_IMAGE_VIEW_TYPE_2D;
}

VkImageView make_view(const ViewCmd& c, Image& im, u32 dimension, VkFormat* format) {
    Format f = format_of(c.format);
    VkImageViewCreateInfo i{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    i.image = im.image;
    i.viewType = view_type(dimension);
    i.format = im.deep ? im.format.depth : f.color;
    if (!i.format) {
        log("[gpu] a view of format %u", c.format);
        return {};
    }
    if (format) *format = i.format;
    auto aspect = im.aspects();
    if (im.deep && c.kind != ViewKind::Depth) aspect = f.view == 3 ? VK_IMAGE_ASPECT_STENCIL_BIT : VK_IMAGE_ASPECT_DEPTH_BIT;
    if (im.deep && f.view == 3) i.components = {VK_COMPONENT_SWIZZLE_ZERO, VK_COMPONENT_SWIZZLE_R, VK_COMPONENT_SWIZZLE_ZERO, VK_COMPONENT_SWIZZLE_ONE};
    if (f.view == 1 && c.kind == ViewKind::Texture) i.components.a = VK_COMPONENT_SWIZZLE_ONE;
    if (f.view == 4 && c.kind == ViewKind::Texture) i.components = {VK_COMPONENT_SWIZZLE_ZERO, VK_COMPONENT_SWIZZLE_ZERO, VK_COMPONENT_SWIZZLE_ZERO, VK_COMPONENT_SWIZZLE_R};
    if (im.is.dimension == 3 && c.kind != ViewKind::Target) i.viewType = VK_IMAGE_VIEW_TYPE_3D;
    bool volume = i.viewType == VK_IMAGE_VIEW_TYPE_3D;
    u32 layers = volume ? 1 : std::max(1u, c.count);
    if (i.viewType == VK_IMAGE_VIEW_TYPE_1D || i.viewType == VK_IMAGE_VIEW_TYPE_2D) layers = 1;
    if (i.viewType == VK_IMAGE_VIEW_TYPE_CUBE) layers = 6;
    i.subresourceRange = {aspect, c.mip, std::max(1u, c.mips), volume ? 0 : c.first, layers};
    // The view may want less of the image than the image can do.
    VkImageViewUsageCreateInfo u{VK_STRUCTURE_TYPE_IMAGE_VIEW_USAGE_CREATE_INFO};
    u.usage = c.kind == ViewKind::Texture ? VK_IMAGE_USAGE_SAMPLED_BIT : c.kind == ViewKind::Target ? VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT
            : c.kind == ViewKind::Depth ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT : VK_IMAGE_USAGE_STORAGE_BIT;
    i.pNext = &u;
    VkImageView v;
    if (VkResult r = vkCreateImageView(g_dev, &i, nullptr, &v)) {
        log("[gpu] a view of kind %d, format %u cannot be made (%d)", int(c.kind), c.format, r);
        return {};
    }
    return v;
}

// The driver interface does not say whether a view is of an array: the shader does.
VkImageView view_as(View& v, u32 dimension) {
    if (!v.image || dimension == v.is.dimension) return v.view;
    for (auto& [d, o] : v.other)
        if (d == dimension) return o;
    v.other.push_back({dimension, make_view(v.is, *v.image, dimension, nullptr)});
    return v.other.back().second;
}

void create_view(const ViewCmd& c) {
    auto v = std::make_shared<View>();
    v->is = c;
    if (c.counter.arena) sync_range(c.counter, 4, true);
    Format f = format_of(c.format);
    v->type = f.type;
    v->format = f.color;
    if (c.dimension != dxbc::Buffer) {
        auto im = g_images[c.resource];
        if (!im) return;
        v->image = im;
        v->view = make_view(c, *im, c.dimension, &v->format);
        v->width = im->width(c.mip);
        v->height = im->height(c.mip);
        v->samples = std::max(1u, im->is.samples);
    }
    g_views[c.id] = v;
}

// Direct3D 11 has typed buffers of 2^27 elements. Of Vulkan's texel buffers many phones only take 65536: the rest would read as
// nought, and Direct2D keeps the letters in such a buffer. Of a larger one the shader reads words instead (Key::large).
u8 large_format(View* v) {
    if (!v || v->is.dimension != dxbc::Buffer || v->is.kind != ViewKind::Texture || v->is.count <= g_texels || (v->is.flags & 1)) return 0;
    Buffer* b = g_buffers.get(v->is.resource);
    if (!b || v->is.format > 255 || !dxbc::reads_words(v->is.format)) return 0;
    return u64(v->is.first) * format_of(v->is.format).bytes % g_props.limits.minStorageBufferOffsetAlignment ? 0 : u8(v->is.format);
}

VkBufferView texel_view(View& v) {
    Buffer* b = g_buffers.get(v.is.resource);
    if (!b || !v.format) return {};
    if (v.texels && v.texels_at.arena == b->at.arena && v.texels_at.offset == b->at.offset) return v.texels;
    if (v.texels) later([x = v.texels] { vkDestroyBufferView(g_dev, x, nullptr); });
    u32 bytes = format_of(v.is.format).bytes;
    VkBufferViewCreateInfo i{VK_STRUCTURE_TYPE_BUFFER_VIEW_CREATE_INFO, nullptr, 0, g_arenas[b->at.arena].buffer, v.format, b->at.offset + u64(v.is.first) * bytes, std::clamp(v.is.count, 1u, g_texels) * u64(bytes)};
    if (VkResult r = vkCreateBufferView(g_dev, &i, nullptr, &v.texels)) {
        log("[gpu] a buffer view of format %u cannot be made (%d)", v.is.format, r);
        v.texels = {};
    }
    v.texels_at = b->at;
    return v.texels;
}

// ---- descriptors ----

VkSampler g_plain_sampler;

// What stands for a resource that is not bound, where Vulkan has no null descriptors: it reads as nought.
struct Nothing {
    VkBuffer zeros, waste;              // to read, and where writes go
    VkBufferView texels[2][3];          // of the two, by the type the shader reads
    std::map<u32, VkImageView> views[3];  // by the shader's dimension
} g_nothing;
constexpr u32 kNothing = 65536;

VkBuffer make_nothing_buffer(VkBufferUsageFlags usage) {
    VkBufferCreateInfo zi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, nullptr, 0, kNothing, usage};
    VkBuffer b;
    VK(vkCreateBuffer(g_dev, &zi, nullptr, &b));
    VkMemoryRequirements r;
    vkGetBufferMemoryRequirements(g_dev, b, &r);
    VkMemoryAllocateInfo ma{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, r.size, memory_type(r.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)};
    VkDeviceMemory m;
    void* p;
    VK(vkAllocateMemory(g_dev, &ma, nullptr, &m));
    VK(vkBindBufferMemory(g_dev, b, m, 0));
    VK(vkMapMemory(g_dev, m, 0, VK_WHOLE_SIZE, 0, &p));
    memset(p, 0, kNothing);
    return b;
}

// Into the first submission, before anything is drawn.
void make_nothing() {
    g_nothing.zeros = make_nothing_buffer(0x1FF), g_nothing.waste = make_nothing_buffer(0x1FF);
    constexpr VkFormat kTypes[3] = {VK_FORMAT_R32_SFLOAT, VK_FORMAT_R32_SINT, VK_FORMAT_R32_UINT};
    for (int t = 0; t < 3; ++t) {
        for (int k = 0; k < 2; ++k) {
            VkBufferViewCreateInfo i{VK_STRUCTURE_TYPE_BUFFER_VIEW_CREATE_INFO, nullptr, 0, k ? g_nothing.waste : g_nothing.zeros, kTypes[t], 0, 256};
            VK(vkCreateBufferView(g_dev, &i, nullptr, &g_nothing.texels[k][t]));
        }
        struct { VkImageType type; u32 layers; VkSampleCountFlagBits samples; std::vector<u32> as; } kinds[] = {
            {VK_IMAGE_TYPE_1D, 1, VK_SAMPLE_COUNT_1_BIT, {dxbc::Tex1D, dxbc::Tex1DArray}},
            {VK_IMAGE_TYPE_2D, 6, VK_SAMPLE_COUNT_1_BIT, {dxbc::Unknown, dxbc::Tex2D, dxbc::Tex2DArray, dxbc::Cube, dxbc::CubeArray}},
            {VK_IMAGE_TYPE_2D, 1, VK_SAMPLE_COUNT_4_BIT, {dxbc::Tex2DMS, dxbc::Tex2DMSArray}},
            {VK_IMAGE_TYPE_3D, 1, VK_SAMPLE_COUNT_1_BIT, {dxbc::Tex3D}}};
        for (auto& x : kinds) {
            VkImageCreateInfo ic{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
            ic.flags = x.layers == 6 ? VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT : 0;
            ic.imageType = x.type, ic.format = kTypes[t], ic.extent = {1, 1, 1}, ic.mipLevels = 1, ic.arrayLayers = x.layers, ic.samples = x.samples;
            ic.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | (x.samples == VK_SAMPLE_COUNT_1_BIT ? VK_IMAGE_USAGE_STORAGE_BIT : 0);
            VkImageFormatProperties can;
            if (vkGetPhysicalDeviceImageFormatProperties(g_physical, ic.format, ic.imageType, ic.tiling, ic.usage, ic.flags, &can) || !(can.sampleCounts & x.samples)) continue;
            VkImage image;
            VK(vkCreateImage(g_dev, &ic, nullptr, &image));
            VkMemoryRequirements r;
            vkGetImageMemoryRequirements(g_dev, image, &r);
            VkMemoryAllocateInfo ma{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, r.size, memory_type(r.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)};
            VkDeviceMemory m;
            VK(vkAllocateMemory(g_dev, &ma, nullptr, &m));
            VK(vkBindImageMemory(g_dev, image, m, 0));
            const VkImageSubresourceRange all{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, x.layers};
            VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr, 0, VK_ACCESS_TRANSFER_WRITE_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, image, all};
            vkCmdPipelineBarrier(g_cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
            VkClearColorValue nought{};
            vkCmdClearColorImage(g_cmd, image, VK_IMAGE_LAYOUT_GENERAL, &nought, 1, &all);
            b.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, b.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT, b.oldLayout = VK_IMAGE_LAYOUT_GENERAL;
            vkCmdPipelineBarrier(g_cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
            for (u32 d : x.as) {
                VkImageViewCreateInfo i{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, nullptr, 0, image, view_type(d), ic.format, {}, all};
                if (d == dxbc::CubeArray && !g_cube_arrays) continue;
                if (i.viewType == VK_IMAGE_VIEW_TYPE_1D || i.viewType == VK_IMAGE_VIEW_TYPE_2D || i.viewType == VK_IMAGE_VIEW_TYPE_3D) i.subresourceRange.layerCount = 1;
                VK(vkCreateImageView(g_dev, &i, nullptr, &g_nothing.views[t][d]));
            }
        }
    }
}

// Binds the set of one stage for shader variant v. Returns whether anything was written.
void bind_stage(Stage& s, Variant* v, VkPipelineLayout layout, u32 set, VkPipelineBindPoint point, const u32* uavs, u32 uav_start, u32 uav_count) {
    u32 offsets[16], n = 0;
    VkBuffer buffers[16];
    bool same = !s.dirty && s.set_for == v;
    for (auto& c : v->constants) {
        Buffer* b = g_buffers.get(s.constants[c.slot]);
        touch(b);
        if (b && s.constants_at[c.slot] >= b->size) b = nullptr;  // a part that begins behind the end: only zeros
        buffers[n] = b ? g_arenas[b->at.arena].buffer : g_nothing.zeros;
        offsets[n] = b ? b->at.offset + s.constants_at[c.slot] : 0;
        if (same && buffers[n] != s.set_buffers[n]) same = false;
        ++n;
    }
    if (!p_fd)  // memory is copied
        for (auto& x : v->info.slots) {
            const bool writes = x.kind == dxbc::Kind::RwBuffer || x.kind == dxbc::Kind::ImageBuffer;
            if (!writes && x.kind != dxbc::Kind::RawBuffer && x.kind != dxbc::Kind::TypedBuffer) continue;
            View* view = nullptr;
            if (x.binding < dxbc::kUavs) view = g_views.get(s.textures[x.slot]);
            else if (x.slot >= uav_start && x.slot < uav_start + uav_count) view = g_views.get(uavs[x.slot - uav_start]);
            Buffer* b = view && view->is.dimension == dxbc::Buffer ? g_buffers.get(view->is.resource) : nullptr;
            writes ? touch_to_write(b) : touch(b);
        }
    if (!same) {
        s.set = {};
        if (!v->info.slots.empty()) {
            s.set = take_set(v->set);
            static std::vector<VkWriteDescriptorSet> w;
            static std::deque<VkDescriptorBufferInfo> bi;
            static std::deque<VkDescriptorImageInfo> ii;
            static std::deque<VkBufferView> tv;
            w.clear(), bi.clear(), ii.clear(), tv.clear();
            u32 cb = 0;
            for (auto& x : v->info.slots) {
                VkWriteDescriptorSet d{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s.set, x.binding, 0, 1, descriptor_type(x.kind)};
                auto buffer = [&](Place at, u64 offset, u64 size) {
                    bi.push_back({g_arenas[at.arena].buffer, at.offset + offset, size});
                    if (!at.arena) bi.back() = {x.kind == dxbc::Kind::RawBuffer ? g_nothing.zeros : g_nothing.waste, 0, VK_WHOLE_SIZE};
                    d.pBufferInfo = &bi.back();
                };
                View* view = nullptr;
                if (x.binding >= dxbc::kUavs) {
                    u32 i = x.slot;
                    if (i >= uav_start && i < uav_start + uav_count) view = g_views.get(uavs[i - uav_start]);
                } else if (x.binding >= dxbc::kResources) {
                    view = g_views.get(s.textures[x.slot]);
                }
                switch (x.kind) {
                case dxbc::Kind::Constants:
                    bi.push_back({buffers[cb], 0, buffers[cb] ? 65536 : VK_WHOLE_SIZE});
                    ++cb;
                    d.pBufferInfo = &bi.back();
                    break;
                case dxbc::Kind::Sampler: {
                    auto* q = g_samplers.get(s.samplers[x.slot]);
                    ii.push_back({q ? q->sampler : g_plain_sampler, {}, {}});
                    d.pImageInfo = &ii.back();
                    break;
                }
                case dxbc::Kind::Texture:
                case dxbc::Kind::Image:
                    ii.push_back({{}, view ? view_as(*view, x.dim) : VkImageView{}, VK_IMAGE_LAYOUT_GENERAL});
                    if (!ii.back().imageView && !g_null) ii.back().imageView = g_nothing.views[x.type][x.dim];
                    d.pImageInfo = &ii.back();
                    break;
                case dxbc::Kind::TypedBuffer:
                case dxbc::Kind::ImageBuffer:
                    tv.push_back(view && view->is.dimension == dxbc::Buffer ? texel_view(*view) : VkBufferView{});
                    if (!tv.back() && !g_null) tv.back() = g_nothing.texels[x.kind == dxbc::Kind::ImageBuffer][x.type];
                    d.pTexelBufferView = &tv.back();
                    break;
                case dxbc::Kind::RawBuffer:
                case dxbc::Kind::RwBuffer: {
                    Buffer* b = view && view->is.dimension == dxbc::Buffer ? g_buffers.get(view->is.resource) : nullptr;
                    const bool typed = b && x.slot < 16 && x.kind == dxbc::Kind::RawBuffer && v->key.large[x.slot];
                    u32 unit = !b ? 0 : typed ? format_of(view->is.format).bytes : (view->is.flags & 1) ? 4 : b->stride ? b->stride : 4;
                    if (b) buffer(b->at, u64(view->is.first) * unit, std::max<u64>(4, (u64(view->is.count) * unit + 3) & ~u64(3)));
                    else buffer({}, 0, 0);
                    break;
                }
                case dxbc::Kind::Counter: buffer(view ? view->is.counter : Place{}, 0, 4); break;
                }
                w.push_back(d);
            }
            vkUpdateDescriptorSets(g_dev, u32(w.size()), w.data(), 0, nullptr);
        }
        s.dirty = false;
        s.set_for = v;
        memcpy(s.set_buffers, buffers, n * sizeof *buffers);
        s.bound = false;
    }
    if (s.set && (!s.bound || memcmp(offsets, s.offsets, n * 4))) {
        vkCmdBindDescriptorSets(g_cmd, point, layout, set, 1, &s.set, n, offsets);
        memcpy(s.offsets, offsets, n * 4);
        s.bound = true;
    }
}

void touch_all() {  // a new command buffer, or another context
    g_rec.fresh = g_rec.state = g_rec.vertices = g_rec.pipeline_dirty = true;
    g_rec.pipeline = {};
    g_rec.layout = {};
    if (g_ctx)
        for (auto& s : g_ctx->stage) s.dirty = true, s.bound = false;
}

// ---- drawing ----

Pipeline* g_pipe;
Variant* g_vs[5];

// Which of these UAVs are an A8 that is an R8 here: a shader's alpha has to go to their red.
u64 alpha_uavs(const u32* uavs, u32 start, u32 count) {
    u64 r = 0;
    if (g_emulate_a8)
        for (u32 i = 0; i < count && start + i < 64; ++i)
            if (auto* v = g_views.get(uavs[i]); v && v->image && format_of(v->is.format).view == 4) r |= u64(1) << (start + i);
    return r;
}

bool prepare_pipeline() {
    auto& x = *g_ctx;
    static PipelineKey k;
    if (!g_rec.pipeline_dirty) return g_pipe && g_pipe->pipeline;
    memset(&k, 0, sizeof k);
    g_pipe = nullptr;
    Shader* sh[5];
    for (u32 i = 0; i < 5; ++i) sh[i] = g_shaders.get(x.stage[i].shader);
    if (!sh[1]) return false;
    // Stream output comes with a geometry shader, or with what is only a copy of the shader before it.
    u32 so = sh[2] && !sh[2]->so.empty() ? x.stage[2].shader : 0;
    if (sh[2] && sh[2]->stage != dxbc::Stage::Geometry) sh[2] = nullptr;
    bool tess = sh[3] && sh[4] && x.topology >= 33;
    if (!tess) sh[3] = sh[4] = nullptr;
    auto* blend = g_blends.get(x.blend);
    auto* raster = g_rasters.get(x.raster);
    u32 samples = 0;
    dxbc::Key key[5];
    for (u32 i = 0; i < 8; ++i) {
        k.blend[i] = {0, 2, 1, 1, 2, 1, 1, 0xF};
        auto* v = g_views.get(x.targets.target[i]);
        if (!v || !v->view) {
            k.blend[i].mask = 0;
            continue;
        }
        k.color[i] = v->format;
        samples = v->samples;
        key[0].out[i] = v->type;
        if (format_of(v->is.format).view == 4) k.alpha_red |= 1u << i;
        if (blend) k.blend[i] = blend->is.target[i];
        if (v->type || !(g_header->formats[v->is.format] & Blendable)) k.blend[i].enable = 0;
    }
    key[0].alpha_red = u8(k.alpha_red);
    key[0].alpha_uavs = alpha_uavs(x.targets.uav, x.targets.uav_start, x.targets.uav_count);
    if (blend && k.blend[0].enable)
        for (u32 f : {k.blend[0].src, k.blend[0].dst, k.blend[0].src_alpha, k.blend[0].dst_alpha}) key[0].dual_source |= f >= 16;
    if (auto* v = g_views.get(x.targets.depth); v && v->view) {
        k.depth = v->format;
        if (v->image->aspects() & VK_IMAGE_ASPECT_STENCIL_BIT) k.stencil = v->format;
        samples = v->samples;
    }
    if (!samples && raster && (raster->is.samples & g_props.limits.framebufferNoAttachmentsSampleCounts)) samples = raster->is.samples;
    k.samples = std::max(1u, samples);
    k.coverage = blend && blend->is.coverage && samples > 1;
    k.sample_mask = x.blend_mask;
    k.fill = raster ? raster->is.fill : 3;
    k.clip = raster ? raster->is.depth_clip : 1;
    k.bias = raster && (raster->is.bias || raster->is.slope != 0);
    k.topology = x.topology;
    k.layout = x.layout;
    if (auto* l = g_layouts.get(x.layout))
        for (auto& e : l->elements)
            if (e.reg < 32) key[1].in[e.reg] = format_of(e.format).type;
    key[1].link_all = tess || sh[2];
    key[4].link_all = sh[2] != nullptr;
    key[sh[2] ? 2 : tess ? 4 : 1].so_id = so;
    key[3].patch = tess ? u8(x.topology - 32) : 0;
    for (u32 i = 0; i < 5; ++i) {
        g_vs[i] = nullptr;
        if (!sh[i]) continue;
        if (i == 3 && g_vs[1]) key[3].pass = g_vs[1]->info.outputs;
        memcpy(key[i].large, x.stage[i].large, sizeof key[i].large);
        k.stage[i] = g_vs[i] = variant(*sh[i], key[i]);
        if (!k.stage[i]) return false;
    }
    auto [it, fresh] = g_pipelines.try_emplace(k);
    if (fresh) it->second = make_pipeline(k);
    g_pipe = &it->second;
    g_rec.pipeline_dirty = false;
    return g_pipe->pipeline != VK_NULL_HANDLE;
}

void set_state() {
    auto& x = *g_ctx;
    VkViewport v[16];
    VkRect2D r[16];
    u32 n = std::clamp(x.viewports.count, 1u, 16u);
    auto* raster = g_rasters.get(x.raster);
    for (u32 i = 0; i < n; ++i) {
        auto* f = x.viewports.v[i];  // x, y, width, height, near, far; y grows the other way
        bool there = i < x.viewports.count && f[2] > 0 && f[3] > 0;
        v[i] = there ? VkViewport{f[0], f[1] + f[3], f[2], -f[3], f[4], f[5]} : VkViewport{0, 1, 1, -1, 0, 1};
        // The pixels whose middle is in the viewport. PowerVR draws a little past its edge otherwise.
        auto edge = [](float at) { return int(std::clamp(std::ceil(at - 0.5f), 0.f, 32768.f)); };
        int l = edge(f[0]), t = edge(f[1]), right = edge(f[0] + f[2]), bottom = edge(f[1] + f[3]);
        if (raster && raster->is.scissor) {
            auto* q = x.scissors.r[i];
            if (i >= x.scissors.count) there = false;
            else l = std::max(l, q[0]), t = std::max(t, q[1]), right = std::min(right, q[2]), bottom = std::min(bottom, q[3]);
        }
        there = there && right > l && bottom > t;
        r[i] = there ? VkRect2D{{l, t}, {u32(right - l), u32(bottom - t)}} : VkRect2D{};
    }
    vkCmdSetViewportWithCount(g_cmd, n, v);
    vkCmdSetScissorWithCount(g_cmd, n, r);
    vkCmdSetBlendConstants(g_cmd, x.factor);
    vkCmdSetCullMode(g_cmd, !raster || raster->is.cull == 3 ? VK_CULL_MODE_BACK_BIT : raster->is.cull == 2 ? VK_CULL_MODE_FRONT_BIT : VK_CULL_MODE_NONE);
    vkCmdSetFrontFace(g_cmd, raster && raster->is.ccw ? VK_FRONT_FACE_COUNTER_CLOCKWISE : VK_FRONT_FACE_CLOCKWISE);
    vkCmdSetDepthBias(g_cmd, raster ? float(raster->is.bias) : 0, raster ? raster->is.clamp : 0, raster ? raster->is.slope : 0);
    auto* d = g_depths.get(x.depth);
    bool has = x.targets.depth != 0;
    vkCmdSetDepthTestEnable(g_cmd, has && (!d || d->is.enable));
    vkCmdSetDepthWriteEnable(g_cmd, has && (!d || d->is.write));
    vkCmdSetDepthCompareOp(g_cmd, d && d->is.func ? VkCompareOp(d->is.func - 1) : VK_COMPARE_OP_LESS);
    vkCmdSetStencilTestEnable(g_cmd, has && d && d->is.stencil);
    vkCmdSetStencilReference(g_cmd, VK_STENCIL_FACE_FRONT_AND_BACK, x.stencil_ref);
    vkCmdSetStencilCompareMask(g_cmd, VK_STENCIL_FACE_FRONT_AND_BACK, d ? d->is.read_mask : 0xFF);
    vkCmdSetStencilWriteMask(g_cmd, VK_STENCIL_FACE_FRONT_AND_BACK, d ? d->is.write_mask : 0xFF);
    for (int back = 0; back < 2; ++back) {
        StencilFace f = d ? (back ? d->is.back : d->is.front) : StencilFace{1, 1, 1, 8};
        static constexpr VkStencilOp kOps[] = {VK_STENCIL_OP_KEEP, VK_STENCIL_OP_KEEP, VK_STENCIL_OP_ZERO, VK_STENCIL_OP_REPLACE, VK_STENCIL_OP_INCREMENT_AND_CLAMP,
                                               VK_STENCIL_OP_DECREMENT_AND_CLAMP, VK_STENCIL_OP_INVERT, VK_STENCIL_OP_INCREMENT_AND_WRAP, VK_STENCIL_OP_DECREMENT_AND_WRAP};
        vkCmdSetStencilOp(g_cmd, back ? VK_STENCIL_FACE_BACK_BIT : VK_STENCIL_FACE_FRONT_BIT, kOps[f.fail % 9], kOps[f.pass % 9], kOps[f.depth_fail % 9],
                          f.func ? VkCompareOp(f.func - 1) : VK_COMPARE_OP_ALWAYS);
    }
    g_rec.state = false;
}

VkBuffer g_zeros;  // reads as nought

void set_vertices() {
    auto& x = *g_ctx;
    VkBuffer b[33];
    VkDeviceSize o[33], stride[33];
    u32 n = 0;
    if (auto* l = g_layouts.get(x.layout))
        for (u32 slot : l->slots) {
            auto& v = x.vertex[slot & 31];
            Buffer* q = g_buffers.get(v.buffer);
            touch(q);
            b[n] = q ? g_arenas[q->at.arena].buffer : g_zeros;
            o[n] = q ? q->at.offset + v.offset : 0;
            stride[n++] = q ? v.stride : 0;
        }
    if (n < g_props.limits.maxVertexInputBindings) b[n] = g_zeros, o[n] = stride[n] = 0, ++n;  // what a shader reads that the layout does not have
    vkCmdBindVertexBuffers2(g_cmd, 0, n, b, o, nullptr, stride);
    if (Buffer* q = g_buffers.get(x.index)) touch(q), vkCmdBindIndexBuffer(g_cmd, g_arenas[q->at.arena].buffer, q->at.offset + x.index_offset, x.index_format == 42 ? VK_INDEX_TYPE_UINT32 : VK_INDEX_TYPE_UINT16);
    g_rec.vertices = false;
}

bool g_streaming = false;

// At the first draw: a query with nothing in it makes PowerVR lose the device.
void start_queries() {
    if (!g_restart) return;
    g_restart = false;
    if (g_queries.empty()) return;
    end_rendering();
    for (auto& q : g_queries) {
        auto& s = g_counting[q.pool()];
        if (!s) {
            if (!g_pools[q.pool()]) continue;
            s = std::make_shared<QuerySlot>(q.pool());
            later([s] {});  // the commands name it, whoever still asks for the result
            vkCmdBeginQuery(g_cmd, g_pools[s->pool], s->at, s->pool == OcclusionPool ? VK_QUERY_CONTROL_PRECISE_BIT : 0);
        }
        q.slots.push_back(s);
    }
}

bool before_draw() {
    if (!g_ctx || !prepare_pipeline()) return false;
    auto& x = *g_ctx;
    // Moving buffers and textures into place may need work outside of rendering: there is none now.
    start_queries();
    begin_rendering();
    if (g_rec.pipeline != g_pipe->pipeline) {
        vkCmdBindPipeline(g_cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_pipe->pipeline);
        g_rec.pipeline = g_pipe->pipeline;
        if (g_rec.layout != g_pipe->layout)
            for (u32 i = 0; i < 5; ++i) x.stage[i].bound = false;
        g_rec.layout = g_pipe->layout;
    }
    static constexpr u8 kSet[] = {1, 0, 2, 3, 4};
    for (u32 i = 0; i < 5; ++i)
        if (g_vs[i]) bind_stage(x.stage[i], g_vs[i], g_pipe->layout, kSet[i], VK_PIPELINE_BIND_POINT_GRAPHICS, x.targets.uav, x.targets.uav_start, x.targets.uav_count);
    if (g_rec.state) set_state();
    if (g_rec.vertices) set_vertices();
    Shader* so = g_shaders.get(x.stage[2].shader);
    g_streaming = false;
    if (p_begin_xfb && so && !so->so.empty()) {
        VkBuffer b[4], c[4];
        VkDeviceSize o[4], z[4], co[4];
        u32 n = 0;
        for (u32 i = 0; i < 4; ++i)
            if (Buffer* q = g_buffers.get(x.streams.buffer[i])) {
                touch_to_write(q);
                if (n != i) break;
                b[n] = g_arenas[q->at.arena].buffer;
                o[n] = q->at.offset;
                z[n] = q->size;
                c[n] = g_arenas[x.streams.counter[i].arena].buffer;
                co[n] = x.streams.counter[i].offset;
                ++n;
            }
        if (n) {
            p_bind_xfb(g_cmd, 0, n, b, o, z);
            p_begin_xfb(g_cmd, 0, n, c, co);
            g_streaming = true;
        }
    }
    return true;
}
void after_draw() {
    if (g_streaming) {
        VkBuffer c[4];
        VkDeviceSize co[4];
        u32 n = 0;
        for (; n < 4 && g_buffers.get(g_ctx->streams.buffer[n]); ++n) c[n] = g_arenas[g_ctx->streams.counter[n].arena].buffer, co[n] = g_ctx->streams.counter[n].offset;
        p_end_xfb(g_cmd, 0, n, c, co);
        end_rendering();  // the next draw may go on where this one stopped
        g_dirty = true;
    }
}

bool before_dispatch() {
    if (!g_ctx) return false;
    auto& s = g_ctx->stage[5];
    Shader* sh = g_shaders.get(s.shader);
    if (!sh) return false;
    dxbc::Key key;
    key.alpha_uavs = alpha_uavs(g_ctx->compute.uav, g_ctx->compute.start, g_ctx->compute.count);
    memcpy(key.large, s.large, sizeof key.large);
    Variant* v = variant(*sh, key);
    if (!v) return false;
    auto& p = compute_pipeline(v);
    if (!p.pipeline) return false;
    outside();
    vkCmdBindPipeline(g_cmd, VK_PIPELINE_BIND_POINT_COMPUTE, p.pipeline);
    s.bound = false;
    bind_stage(s, v, p.layout, 0, VK_PIPELINE_BIND_POINT_COMPUTE, g_ctx->compute.uav, g_ctx->compute.start, g_ctx->compute.count);
    return true;
}

// ---- queries ----

void split_queries() {
    g_restart = true;
    for (auto& s : g_counting)
        if (s) vkCmdEndQuery(g_cmd, g_pools[s->pool], s->at), s = nullptr;
}

void flush(u32 serial) {
    flush_clears();
    end_rendering();
    split_queries();
    barrier();
    VkMemoryBarrier b{VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_HOST_READ_BIT};
    vkCmdPipelineBarrier(g_cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &b, 0, nullptr, 0, nullptr);
    g_dirty = false;
    VK(vkEndCommandBuffer(g_cmd));
    g_now->serial = serial;
    VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    si.commandBufferCount = 1;
    si.pCommandBuffers = &g_cmd;
    for (auto& [at, size] : g_touched) sync_range(at, size, true);
    g_touched.clear();
    if (VkResult r = vkQueueSubmit(g_queue, 1, &si, g_now->fence)) die("vkQueueSubmit", r);
    {
        std::lock_guard lk(g_mu);
        g_running.push_back(g_now);
        g_cv.notify_all();
    }
    start_submission();
    touch_all();
    g_restart = true;
}

// ---- transfers ----

VkBufferImageCopy region(const TransferCmd& c, const Image& im) {
    u32 block = im.format.block;
    VkBufferImageCopy r{};
    r.bufferOffset = c.at.offset;
    r.bufferRowLength = c.row_pitch / im.format.bytes * block;
    r.bufferImageHeight = c.slice_pitch && c.row_pitch ? c.slice_pitch / c.row_pitch * block : 0;
    r.imageSubresource = {im.aspects() & ~VkImageAspectFlags(VK_IMAGE_ASPECT_STENCIL_BIT), c.mip, c.layer, 1};
    r.imageOffset = {int(c.x), int(c.y), int(c.z)};
    r.imageExtent = {c.w, c.h, c.d};
    return r;
}

// Memory of our own for texels on their way to an image. Lives until the submission is done.
std::pair<VkBuffer, void*> scratch(u64 size) {
    VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, nullptr, 0, size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT};
    VkBuffer b;
    VkDeviceMemory m;
    void* p;
    VK(vkCreateBuffer(g_dev, &bi, nullptr, &b));
    VkMemoryRequirements r;
    vkGetBufferMemoryRequirements(g_dev, b, &r);
    VkMemoryAllocateInfo ma{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, r.size, memory_type(r.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)};
    VK(vkAllocateMemory(g_dev, &ma, nullptr, &m));
    VK(vkBindBufferMemory(g_dev, b, m, 0));
    VK(vkMapMemory(g_dev, m, 0, VK_WHOLE_SIZE, 0, &p));
    later([b, m] {
        vkDestroyBuffer(g_dev, b, nullptr);
        vkFreeMemory(g_dev, m, nullptr);
    });
    return {b, p};
}

void upload_decoded(const TransferCmd& k, const Image& im) {
    u32 texel = im.format.decode == 7 ? 4 : 8, bw = (k.w + 3) / 4, bh = (k.h + 3) / 4, row = bw * 4 * texel;
    auto [buffer, p] = scratch(u64(row) * bh * 4 * k.d);
    auto* to = static_cast<u8*>(p);
    std::vector<u8> line(k.row_pitch);
    for (u32 z = 0; z < k.d; ++z)
        for (u32 y = 0; y < bh; ++y) {
            memcpy(line.data(), g_arenas[k.at.arena].map + k.at.offset + u64(z) * k.slice_pitch + u64(y) * k.row_pitch, line.size());
            for (u32 x = 0; x < bw; ++x) {
                u8 a[16][4];
                u16 h[16][4];
                if (texel == 4) bptc::decode_bc7(&line[x * 16], a);
                else bptc::decode_bc6h(&line[x * 16], im.is.format == 96, h);
                for (u32 i = 0; i < 4; ++i)
                    memcpy(to + (u64(z) * bh * 4 + y * 4 + i) * row + x * 4 * texel, texel == 4 ? static_cast<void*>(a[i * 4]) : h[i * 4], 4 * texel);
            }
        }
    VkBufferImageCopy r{};
    r.bufferRowLength = bw * 4;
    r.bufferImageHeight = bh * 4;
    r.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, k.mip, k.layer, 1};
    r.imageOffset = {int(k.x), int(k.y), int(k.z)};
    r.imageExtent = {k.w, k.h, k.d};
    vkCmdCopyBufferToImage(g_cmd, buffer, im.image, VK_IMAGE_LAYOUT_GENERAL, 1, &r);
}

void create_image(const ImageCmd& c) {
    auto im = std::make_shared<Image>();
    im->is = c;
    im->format = format_of(c.format);
    im->deep = (c.bind & 0x40) && im->format.depth;  // D3D11_BIND_DEPTH_STENCIL
    if (!im->vk()) im->deep = im->format.depth != VK_FORMAT_UNDEFINED;
    if (!im->vk()) {
        log("[gpu] an image of format %u", c.format);
        return;
    }
    VkImageCreateInfo i{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    i.flags = im->deep ? 0 : VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT | VK_IMAGE_CREATE_EXTENDED_USAGE_BIT;
    if (im->format.block > 1 && !im->format.decode) i.flags = VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT;
    if (c.misc & 4) i.flags |= VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;  // D3D11_RESOURCE_MISC_TEXTURECUBE
    if (c.dimension == 3 && (c.bind & 0x20)) i.flags |= VK_IMAGE_CREATE_2D_ARRAY_COMPATIBLE_BIT;
    i.imageType = c.dimension == 1 ? VK_IMAGE_TYPE_1D : c.dimension == 3 ? VK_IMAGE_TYPE_3D : VK_IMAGE_TYPE_2D;
    i.format = im->vk();
    i.extent = {c.width, std::max(1u, c.height), std::max(1u, c.depth)};
    i.mipLevels = c.mips;
    i.arrayLayers = c.dimension == 3 ? 1 : c.layers;
    i.samples = samples_of(c.samples);
    i.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    if (c.bind & 0x8) i.usage |= VK_IMAGE_USAGE_SAMPLED_BIT;
    if (c.bind & 0x20) i.usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    if (im->deep && (c.bind & 0x40)) i.usage |= VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    if (c.bind & 0x80) i.usage |= VK_IMAGE_USAGE_STORAGE_BIT;
    if (VkResult r = vkCreateImage(g_dev, &i, nullptr, &im->image)) {
        log("[gpu] an image of format %u, %ux%u, bind %x cannot be made (%d)", c.format, c.width, c.height, c.bind, r);
        return;
    }
    VkMemoryRequirements r;
    vkGetImageMemoryRequirements(g_dev, im->image, &r);
    im->memory = take_memory(r);
    VK(vkBindImageMemory(g_dev, im->image, g_blocks[im->memory.block].memory, im->memory.offset));
    end_rendering();
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr, 0, VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                           VK_IMAGE_LAYOUT_GENERAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, im->image, {im->aspects(), 0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS}};
    vkCmdPipelineBarrier(g_cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
    g_images[c.id] = im;
}

// An image like this one, of one level and layer, that lives until the submission is done.
std::shared_ptr<Image> passing_image(const Image& like, u32 w, u32 h, u32 d) {
    ImageCmd r = like.is;
    r.width = w, r.height = h, r.depth = d, r.mips = r.layers = 1, r.misc = 0, r.id = 0;
    create_image(r);
    auto im = g_images[0];
    g_images[0] = nullptr;
    if (im)
        later([im] {
            vkDestroyImage(g_dev, im->image, nullptr);
            give_memory(im->memory);
        });
    return im;
}

void generate_mips(const View& v) {
    if (!v.image) return;
    outside();
    auto& im = *v.image;
    u32 layers = std::max(1u, v.is.count), first = im.is.dimension == 3 ? 0 : v.is.first;
    if (im.is.dimension == 3) layers = 1;
    for (u32 m = v.is.mip + 1; m < v.is.mip + v.is.mips; ++m) {
        VkImageBlit b{};
        b.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, m - 1, first, layers};
        b.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, m, first, layers};
        b.srcOffsets[1] = {int(im.width(m - 1)), int(im.height(m - 1)), int(im.depth(m - 1))};
        b.dstOffsets[1] = {int(im.width(m)), int(im.height(m)), int(im.depth(m))};
        vkCmdBlitImage(g_cmd, im.image, VK_IMAGE_LAYOUT_GENERAL, im.image, VK_IMAGE_LAYOUT_GENERAL, 1, &b, VK_FILTER_LINEAR);
        barrier();
    }
}

void present(const PresentCmd& c) {
    Image* im = g_images.get(c.image);
    if (!im) return;
    outside();
    VkImage from = im->image;
    if (im->is.samples > 1) {
        ImageCmd r = im->is;
        r.samples = 1, r.mips = r.layers = 1, r.bind = 0x28, r.id = 0;
        create_image(r);
        auto flat = g_images[0];
        g_images[0] = nullptr;
        if (!flat) return;
        VkImageResolve q{{VK_IMAGE_ASPECT_COLOR_BIT, 0, c.layer, 1}, {}, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {}, {c.width, c.height, 1}};
        vkCmdResolveImage(g_cmd, from, VK_IMAGE_LAYOUT_GENERAL, flat->image, VK_IMAGE_LAYOUT_GENERAL, 1, &q);
        barrier();
        from = flat->image;
        later([flat] {
            vkDestroyImage(g_dev, flat->image, nullptr);
            give_memory(flat->memory);
        });
    }
    VkBufferImageCopy r{};
    r.bufferOffset = c.to.offset;
    r.bufferRowLength = c.pitch / im->format.bytes;
    r.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, im->is.samples > 1 ? 0 : c.layer, 1};
    r.imageExtent = {c.width, c.height, 1};
    u64 bytes = u64(c.pitch) * c.height;
    if (!g_arenas[c.to.arena].back) sync_range(c.to, bytes, true);  // copied, it holds nothing yet that anybody wants
    vkCmdCopyImageToBuffer(g_cmd, from, VK_IMAGE_LAYOUT_GENERAL, g_arenas[c.to.arena].buffer, 1, &r);
    g_dirty = true;
    g_now->read_at.push_back(c.to);
    g_now->read_size.push_back(bytes);
}

void clear_uav(const ClearCmd& c) {
    View* v = g_views.get(c.view);
    if (!v) return;
    outside();
    g_dirty = true;
    Format f = format_of(v->is.format);
    if (v->image) {
        VkClearColorValue x;
        memcpy(&x, c.u, 16);
        if ((c.flags & 1) && f.type == 0) {  // the bits of a format with numbers: only for what a uint view would be
            for (int i = 0; i < 4; ++i) x.float32[i] = float(c.u[i]) / 255.f;
        }
        if (f.view == 4) x.float32[0] = x.float32[3];
        VkImageSubresourceRange r{VK_IMAGE_ASPECT_COLOR_BIT, v->is.mip, 1, v->image->is.dimension == 3 ? 0 : v->is.first, v->image->is.dimension == 3 ? 1 : std::max(1u, v->is.count)};
        vkCmdClearColorImage(g_cmd, v->image->image, VK_IMAGE_LAYOUT_GENERAL, &x, 1, &r);
        return;
    }
    Buffer* b = g_buffers.get(v->is.resource);
    if (!b) return;
    bool raw = (v->is.flags & 1) || !f.color;
    u32 unit = raw ? ((v->is.flags & 1) || !b->stride ? 4 : b->stride) : f.bytes;
    if (!raw && f.bytes != 4) {
        // The texel, written out over a few hundred bytes at a time.
        u32 texel[4] = {c.u[0], c.u[1], c.u[2], c.u[3]};
        if (f.bytes < 4) {
            u32 m = f.bytes == 1 ? c.u[0] & 0xFF : c.u[0] & 0xFFFF;
            for (u32 i = f.bytes * 8; i < 32; i *= 2) m |= m << i;
            vkCmdFillBuffer(g_cmd, g_arenas[b->at.arena].buffer, b->at.offset + v->is.first * u64(unit), (u64(v->is.count) * unit + 3) & ~3ull, m);
            return;
        }
        std::vector<u8> chunk(65536 / f.bytes * f.bytes);
        for (size_t i = 0; i < chunk.size(); i += f.bytes) memcpy(chunk.data() + i, texel, f.bytes);
        for (u64 at = 0, all = u64(v->is.count) * unit; at < all; at += chunk.size())
            vkCmdUpdateBuffer(g_cmd, g_arenas[b->at.arena].buffer, b->at.offset + v->is.first * u64(unit) + at, std::min<u64>(chunk.size(), all - at), chunk.data());
        return;
    }
    vkCmdFillBuffer(g_cmd, g_arenas[b->at.arena].buffer, b->at.offset + v->is.first * u64(unit), u64(v->is.count) * unit, c.u[0]);
}

// Rectangles of a view of any kind (ID3D11DeviceContext1::ClearView); none is all of it.
void clear_rects(const ClearRectsCmd& c) {
    auto v = g_views[c.view];
    if (!v) return;
    const u32 layers = std::max(1u, v->is.count);
    auto* areas = reinterpret_cast<const Area*>(&c + 1);
    if (!v->image) {
        ClearCmd q = c;
        if (const u32 type = format_of(v->is.format).type)  // integers get the number itself
            for (u32 i = 0; i < 4; ++i) q.u[i] = type == 1 ? (c.f[i] > 0 ? u32(c.f[i]) : 0) : u32(int32_t(c.f[i]));
        if (!c.count) return clear_uav(q);
        const auto whole = v->is;
        for (u32 i = 0; i < c.count; ++i) {
            const u32 from = u32(std::max(0, areas[i].left)), to = u32(std::clamp(areas[i].right, 0, int(whole.count)));
            if (from >= to) continue;
            v->is.first = whole.first + from, v->is.count = to - from;
            clear_uav(q);
        }
        v->is = whole;
        return;
    }
    const u32 w = v->image->width(v->is.mip), h = v->image->height(v->is.mip);
    std::vector<VkClearRect> r;
    if (!c.count) r.push_back({{{0, 0}, {w, h}}, 0, layers});
    for (u32 i = 0; i < c.count; ++i) {
        const int left = std::max(0, areas[i].left), top = std::max(0, areas[i].top), right = std::min(int(w), areas[i].right), bottom = std::min(int(h), areas[i].bottom);
        if (right > left && bottom > top) r.push_back({{{left, top}, {u32(right - left), u32(bottom - top)}}, 0, layers});
    }
    if (r.empty()) return;
    const VkClearValue value = clear_value(c, *v);
    if (v->is.kind == ViewKind::Uav) {  // an image of that size in the colour, copied to each place
        u32 most_w = 0, most_h = 0;
        for (auto& x : r) most_w = std::max(most_w, x.rect.extent.width), most_h = std::max(most_h, x.rect.extent.height);
        const bool deep = v->image->is.dimension == 3;
        outside();
        auto plain = passing_image(*v->image, most_w, most_h, 1);
        if (!plain) return;
        const VkImageSubresourceRange all{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        vkCmdClearColorImage(g_cmd, plain->image, VK_IMAGE_LAYOUT_GENERAL, &value.color, 1, &all);
        barrier();
        for (auto& x : r)
            for (u32 l = v->is.first; l < v->is.first + layers; ++l) {
                VkImageCopy k{{VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {}, {VK_IMAGE_ASPECT_COLOR_BIT, v->is.mip, deep ? 0 : l, 1}, {x.rect.offset.x, x.rect.offset.y, deep ? int(l) : 0}, {x.rect.extent.width, x.rect.extent.height, 1}};
                vkCmdCopyImage(g_cmd, plain->image, VK_IMAGE_LAYOUT_GENERAL, v->image->image, VK_IMAGE_LAYOUT_GENERAL, 1, &k);
            }
        g_dirty = true;
        return;
    }
    if (!v->view) return;
    const bool deep = v->is.kind == ViewKind::Depth;
    VkClearAttachment a{deep ? VkImageAspectFlags(VK_IMAGE_ASPECT_DEPTH_BIT) : VkImageAspectFlags(VK_IMAGE_ASPECT_COLOR_BIT), 0, value};
    bool here = g_rec.rendering && deep && g_ctx && g_ctx->targets.depth == c.view;
    for (u32 i = 0; i < 8 && !deep && g_rec.rendering && g_ctx; ++i)
        if (g_ctx->targets.target[i] == c.view) here = true, a.colorAttachment = i;
    if (!here) {
        flush_clears();
        end_rendering();
        if (deep) render_to(nullptr, 0, v, {});
        else render_to(&v, 1, nullptr, {});
    }
    vkCmdClearAttachments(g_cmd, 1, &a, u32(r.size()), r.data());
    if (!here) end_rendering();
}

VkSampler make_sampler(const SamplerCmd& c) {
    VkSamplerCreateInfo i{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    // D3D11_FILTER: mip 0x1, magnification 0x4, minification 0x10, anisotropic 0x40, comparison 0x80
    bool aniso = c.filter & 0x40;
    i.minFilter = (c.filter & 0x10) || aniso ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    i.magFilter = (c.filter & 0x4) || aniso ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    i.mipmapMode = (c.filter & 0x1) || aniso ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
    i.anisotropyEnable = aniso;
    i.maxAnisotropy = std::clamp(float(c.anisotropy), 1.f, g_props.limits.maxSamplerAnisotropy);
    static constexpr VkSamplerAddressMode kModes[] = {VK_SAMPLER_ADDRESS_MODE_REPEAT, VK_SAMPLER_ADDRESS_MODE_REPEAT, VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT,
                                                      VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER, VK_SAMPLER_ADDRESS_MODE_MIRROR_CLAMP_TO_EDGE};
    i.addressModeU = kModes[c.address[0] % 6];
    i.addressModeV = kModes[c.address[1] % 6];
    i.addressModeW = kModes[c.address[2] % 6];
    i.mipLodBias = c.lod_bias;
    i.compareEnable = (c.filter & 0x80) != 0;
    i.compareOp = c.func ? VkCompareOp(c.func - 1) : VK_COMPARE_OP_NEVER;
    i.minLod = std::max(0.f, c.min_lod);
    i.maxLod = std::max(i.minLod, c.max_lod);
    i.borderColor = c.border[0] > 0.5f ? VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE : c.border[3] > 0.5f ? VK_BORDER_COLOR_FLOAT_OPAQUE_BLACK : VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
    VkSamplerCustomBorderColorCreateInfoEXT own{VK_STRUCTURE_TYPE_SAMPLER_CUSTOM_BORDER_COLOR_CREATE_INFO_EXT};
    bool rgb = c.border[0] == c.border[1] && c.border[1] == c.border[2], plain = rgb && ((c.border[0] == 0 && (c.border[3] == 0 || c.border[3] == 1)) || (c.border[0] == 1 && c.border[3] == 1));
    if (!plain && g_custom_border && (c.address[0] == 4 || c.address[1] == 4 || c.address[2] == 4)) {
        memcpy(own.customBorderColor.float32, c.border, 16);
        i.borderColor = VK_BORDER_COLOR_FLOAT_CUSTOM_EXT;
        i.pNext = &own;
    }
    VkSampler s;
    VK(vkCreateSampler(g_dev, &i, nullptr, &s));
    return s;
}

template <typename T>
void destroy_later(Table<T>& t, u32 id) {
    if (id < t.at.size() && t.at[id]) {
        later([o = std::move(t.at[id])] {});
        t.at[id] = nullptr;
    }
}

// ---- the commands ----

template <typename T>
const T& as(const Command* c) { return *static_cast<const T*>(c); }


void run(const Command* c) {
    auto& x = *g_ctx;
    switch (c->op) {
    case Op::Pad: break;
    case Op::Flush: flush(as<FlushCmd>(c).serial); break;
    case Op::Context: {
        auto& k = as<ContextCmd>(c);
        flush_clears();
        end_rendering();
        if (k.end) {
            g_contexts.erase(k.id);
            g_ctx = nullptr;
            if (g_contexts.empty()) g_contexts[0] = std::make_unique<Context>();
            g_ctx = g_contexts.begin()->second.get();
        } else {
            auto& p = g_contexts[k.id];
            if (!p) p = std::make_unique<Context>();
            g_ctx = p.get();
        }
        touch_all();
        break;
    }
    case Op::Present: present(as<PresentCmd>(c)); break;

    case Op::CreateImage: create_image(as<ImageCmd>(c)); break;
    case Op::DestroyImage: {
        u32 id = as<ObjectCmd>(c).id;
        flush_clears();
        if (auto im = g_images[id]) {
            g_images[id] = nullptr;
            later([im] {
                vkDestroyImage(g_dev, im->image, nullptr);
                give_memory(im->memory);
            });
        }
        break;
    }
    case Op::CreateBuffer: {
        auto& k = as<BufferCmd>(c);
        auto b = std::make_shared<Buffer>();
        *b = {k.at, k.size_bytes, k.bind, k.stride};
        g_buffers[k.id] = b;
        break;
    }
    case Op::MoveBuffer: {
        auto& k = as<BufferCmd>(c);
        if (Buffer* b = g_buffers.get(k.id)) {
            b->at = k.at;
            b->by_gpu = false;
            if (b->bind & 3) g_rec.vertices = true;  // vertices or indices; constants are looked up for every draw
            if (b->bind & 0x88)
                for (auto& s : x.stage) s.dirty = true;
        }
        break;
    }
    case Op::DestroyBuffer: destroy_later(g_buffers, as<ObjectCmd>(c).id); break;
    case Op::CreateView: create_view(as<ViewCmd>(c)); break;
    case Op::DestroyView: {
        u32 id = as<ObjectCmd>(c).id;
        flush_clears();
        if (auto v = g_views[id]) {
            g_views[id] = nullptr;
            later([v] {
                if (v->view) vkDestroyImageView(g_dev, v->view, nullptr);
                if (v->texels) vkDestroyBufferView(g_dev, v->texels, nullptr);
                for (auto& [d, o] : v->other) vkDestroyImageView(g_dev, o, nullptr);
            });
        }
        break;
    }
    case Op::CreateShader: {
        auto& k = as<ShaderCmd>(c);
        auto s = std::make_shared<Shader>();
        auto* code = reinterpret_cast<const u32*>(&k + 1);
        s->code.assign(code, code + k.words);
        auto* so = reinterpret_cast<const StreamEntry*>(code + k.words);
        for (u32 i = 0; i < k.so_count; ++i) s->so.push_back({so[i].stream, so[i].reg, so[i].first, so[i].count, so[i].slot, so[i].offset});
        memcpy(s->so_stride, k.so_stride, sizeof k.so_stride);
        s->stage = dxbc::Stage(s->code[0] >> 16);
        g_shaders[k.id] = s;
        break;
    }
    case Op::DestroyShader: {  // its pipelines stay in the table: they are few, and their keys must not come back
        u32 id = as<ObjectCmd>(c).id;
        static std::vector<std::shared_ptr<Shader>> kept;
        if (g_shaders.get(id)) kept.push_back(g_shaders[id]);
        g_shaders[id] = nullptr;
        break;
    }
    case Op::CreateLayout: {
        auto& k = as<LayoutCmd>(c);
        auto l = std::make_shared<InputLayout>();
        auto* e = reinterpret_cast<const LayoutElement*>(&k + 1);
        l->elements.assign(e, e + k.count);
        for (auto& x : l->elements)
            if (l->binding(x.slot) == l->slots.size()) l->slots.push_back(x.slot);
        g_layouts[k.id] = l;
        break;
    }
    case Op::DestroyLayout: break;  // the driver does not give the number out again: pipelines are kept by it
    case Op::CreateBlend: g_blends[as<BlendCmd>(c).id] = std::make_shared<State<BlendCmd>>(State<BlendCmd>{as<BlendCmd>(c)}); break;
    case Op::DestroyBlend: g_blends[as<ObjectCmd>(c).id] = nullptr; break;
    case Op::CreateDepth: g_depths[as<DepthCmd>(c).id] = std::make_shared<State<DepthCmd>>(State<DepthCmd>{as<DepthCmd>(c)}); break;
    case Op::DestroyDepth: g_depths[as<ObjectCmd>(c).id] = nullptr; break;
    case Op::CreateRaster: g_rasters[as<RasterCmd>(c).id] = std::make_shared<State<RasterCmd>>(State<RasterCmd>{as<RasterCmd>(c)}); break;
    case Op::DestroyRaster: g_rasters[as<ObjectCmd>(c).id] = nullptr; break;
    case Op::CreateSampler: {
        auto s = std::make_shared<SamplerState>();
        s->sampler = make_sampler(as<SamplerCmd>(c));
        g_samplers[as<SamplerCmd>(c).id] = s;
        break;
    }
    case Op::DestroySampler: {
        u32 id = as<ObjectCmd>(c).id;
        if (auto s = g_samplers[id]) later([s] { vkDestroySampler(g_dev, s->sampler, nullptr); });
        g_samplers[id] = nullptr;
        break;
    }

    case Op::ImageUpload:
    case Op::ImageReadback: {
        auto& k = as<TransferCmd>(c);
        Image* im = g_images.get(k.image);
        if (!im) break;
        bool up = c->op == Op::ImageUpload;
        outside();
        if (im->format.decode) {
            if (up) upload_decoded(k, *im), g_dirty = true;
            else log("[gpu] reading back format %u is not implemented", im->is.format);
            break;
        }
        auto r = region(k, *im);
        u64 bytes = u64(k.slice_pitch ? k.slice_pitch : k.row_pitch) * k.d;
        sync_range(k.at, bytes, true);
        VkBuffer b = g_arenas[k.at.arena].buffer;
        VkBufferImageCopy rs[2] = {r, r};
        u32 n = 1;
        if (im->aspects() & VK_IMAGE_ASPECT_STENCIL_BIT) log("[gpu] a transfer of a depth and stencil buffer has only its depth");
        if (up) vkCmdCopyBufferToImage(g_cmd, b, im->image, VK_IMAGE_LAYOUT_GENERAL, n, rs);
        else {
            vkCmdCopyImageToBuffer(g_cmd, im->image, VK_IMAGE_LAYOUT_GENERAL, b, n, rs);
            g_now->read_at.push_back(k.at);
            g_now->read_size.push_back(bytes);
        }
        g_dirty = true;
        break;
    }
    case Op::CopyBuffer: {
        auto& k = as<CopyBufferCmd>(c);
        Buffer *to = g_buffers.get(k.to), *from = g_buffers.get(k.from);
        if (!to || !k.bytes) break;
        outside();
        Place src = from ? Place{from->at.arena, from->at.offset + k.from_offset} : k.place, dst{to->at.arena, to->at.offset + k.to_offset};
        // Copied memory: a staging buffer's is right on both sides once results are back, of another one the GPU's may be newer.
        auto plain = [](const Place& p) { return !g_arenas[p.arena].gpu || g_arenas[p.arena].back; };
        if (!from || plain(src)) sync_range(src, k.bytes, true);
        else touch(from);
        if (plain(dst)) sync_range(dst, k.bytes, true);
        else touch_to_write(to);
        VkBuffer source = g_arenas[src.arena].buffer;
        if (to == from && k.from_offset < k.to_offset + k.bytes && k.to_offset < k.from_offset + k.bytes) {  // the parts overlap
            VkBuffer between = scratch(k.bytes).first;
            VkBufferCopy r{src.offset, 0, k.bytes};
            vkCmdCopyBuffer(g_cmd, source, between, 1, &r);
            barrier();
            source = between, src.offset = 0;
        }
        VkBufferCopy r{src.offset, dst.offset, k.bytes};
        vkCmdCopyBuffer(g_cmd, source, g_arenas[dst.arena].buffer, 1, &r);
        if (g_arenas[dst.arena].cached || g_arenas[dst.arena].gpu) g_now->read_at.push_back(dst), g_now->read_size.push_back(k.bytes);
        g_dirty = true;
        break;
    }
    case Op::CopyImage: {
        auto& k = as<CopyImageCmd>(c);
        Image *to = g_images.get(k.to), *from = g_images.get(k.from);
        if (!to || !from) break;
        outside();
        VkImageCopy r{{from->aspects(), k.from_mip, k.from_layer, 1}, {int(k.fx), int(k.fy), int(k.fz)}, {to->aspects(), k.to_mip, k.to_layer, 1}, {int(k.x), int(k.y), int(k.z)}, {k.w, k.h, k.d}};
        auto meet = [](u32 a, u32 b, u32 n) { return a < b + n && b < a + n; };
        VkImage source = from->image;
        if (to == from && k.to_mip == k.from_mip && k.to_layer == k.from_layer && meet(k.x, k.fx, k.w) && meet(k.y, k.fy, k.h) && meet(k.z, k.fz, k.d)) {
            if (k.x == k.fx && k.y == k.fy && k.z == k.fz) break;
            // The parts overlap, as when a program scrolls a picture: by way of another image.
            auto between = passing_image(*from, k.w, k.h, k.d);
            if (!between) break;
            VkImageCopy q = r;
            q.dstSubresource = {from->aspects(), 0, 0, 1}, q.dstOffset = {};
            vkCmdCopyImage(g_cmd, source, VK_IMAGE_LAYOUT_GENERAL, between->image, VK_IMAGE_LAYOUT_GENERAL, 1, &q);
            barrier();
            source = between->image;
            r.srcSubresource = q.dstSubresource, r.srcOffset = {};
        }
        vkCmdCopyImage(g_cmd, source, VK_IMAGE_LAYOUT_GENERAL, to->image, VK_IMAGE_LAYOUT_GENERAL, 1, &r);
        g_dirty = true;
        break;
    }
    case Op::Resolve: {
        auto& k = as<CopyImageCmd>(c);
        Image *to = g_images.get(k.to), *from = g_images.get(k.from);
        if (!to || !from) break;
        outside();
        VkImageResolve r{{VK_IMAGE_ASPECT_COLOR_BIT, k.from_mip, k.from_layer, 1}, {}, {VK_IMAGE_ASPECT_COLOR_BIT, k.to_mip, k.to_layer, 1}, {}, {to->width(k.to_mip), to->height(k.to_mip), 1}};
        vkCmdResolveImage(g_cmd, from->image, VK_IMAGE_LAYOUT_GENERAL, to->image, VK_IMAGE_LAYOUT_GENERAL, 1, &r);
        g_dirty = true;
        break;
    }
    case Op::GenerateMips:
        if (View* v = g_views.get(as<ObjectCmd>(c).id)) generate_mips(*v);
        break;

    case Op::VertexBuffers: {
        auto& k = as<VertexBuffersCmd>(c);
        memcpy(x.vertex + k.start, &k + 1, k.count * sizeof(VertexBuffer));
        g_rec.vertices = true;
        break;
    }
    case Op::IndexBuffer: {
        auto& k = as<IndexBufferCmd>(c);
        x.index = k.buffer, x.index_format = k.format, x.index_offset = k.offset;
        g_rec.vertices = true;
        break;
    }
    case Op::Topology: x.topology = as<ObjectCmd>(c).id; g_rec.pipeline_dirty = true; break;
    case Op::Layout: x.layout = as<ObjectCmd>(c).id; g_rec.pipeline_dirty = g_rec.vertices = true; break;
    case Op::Shader: {
        auto& k = as<ObjectCmd>(c);
        x.stage[k.value].shader = k.id;
        g_rec.pipeline_dirty = true;
        break;
    }
    case Op::Constants: {
        auto& k = as<BindCmd>(c);
        memcpy(x.stage[k.stage].constants + k.start, &k + 1, k.count * 4);
        memset(x.stage[k.stage].constants_at + k.start, 0, k.count * 4);
        break;
    }
    case Op::ConstantRanges: {
        auto& k = as<BindCmd>(c);
        auto* p = reinterpret_cast<const u32*>(&k + 1);
        memcpy(x.stage[k.stage].constants + k.start, p, k.count * 4);
        memcpy(x.stage[k.stage].constants_at + k.start, p + k.count, k.count * 4);
        break;
    }
    case Op::Textures: {
        auto& k = as<BindCmd>(c);
        auto& s = x.stage[k.stage];
        memcpy(s.textures + k.start, &k + 1, k.count * 4);
        s.dirty = true;
        for (u32 i = k.start; i < k.start + k.count && i < 16; ++i)
            if (const u8 f = large_format(g_views.get(s.textures[i])); f != s.large[i]) s.large[i] = f, g_rec.pipeline_dirty = true;
        break;
    }
    case Op::Samplers: {
        auto& k = as<BindCmd>(c);
        memcpy(x.stage[k.stage].samplers + k.start, &k + 1, k.count * 4);
        x.stage[k.stage].dirty = true;
        break;
    }
    case Op::Targets: {
        auto& k = as<TargetsCmd>(c);
        bool same = !memcmp(k.target, x.targets.target, sizeof k.target) && k.depth == x.targets.depth;
        if (!same) end_rendering();
        if (k.uav_count || x.targets.uav_count) {
            end_rendering();
            g_dirty = true;
            for (int i = 0; i < 5; ++i) x.stage[i].dirty = true;
        }
        x.targets = k;
        for (u32 i = 0; i < k.uav_count; ++i)
            if (View* v = g_views.get(k.uav[i]); v && v->is.counter.arena && k.counts[i] != ~0u) {
                outside();
                vkCmdUpdateBuffer(g_cmd, g_arenas[v->is.counter.arena].buffer, v->is.counter.offset, 4, &k.counts[i]);
                g_dirty = true;
            }
        g_rec.pipeline_dirty = g_rec.state = true;
        break;
    }
    case Op::ComputeUavs: {
        auto& k = as<UavsCmd>(c);
        x.compute = k;
        x.stage[5].dirty = true;
        for (u32 i = 0; i < k.count; ++i)
            if (View* v = g_views.get(k.uav[i]); v && v->is.counter.arena && k.counts[i] != ~0u) {
                outside();
                vkCmdUpdateBuffer(g_cmd, g_arenas[v->is.counter.arena].buffer, v->is.counter.offset, 4, &k.counts[i]);
                g_dirty = true;
            }
        break;
    }
    case Op::Viewports: x.viewports = as<ViewportsCmd>(c); g_rec.state = true; break;
    case Op::Scissors: x.scissors = as<ScissorsCmd>(c); g_rec.state = true; break;
    case Op::Blend: {
        auto& k = as<BlendStateCmd>(c);
        x.blend = k.id, x.blend_mask = k.mask;
        memcpy(x.factor, k.factor, sizeof k.factor);
        g_rec.pipeline_dirty = g_rec.state = true;
        break;
    }
    case Op::DepthState: x.depth = as<ObjectCmd>(c).id, x.stencil_ref = as<ObjectCmd>(c).value; g_rec.state = true; break;
    case Op::Raster: x.raster = as<ObjectCmd>(c).id; g_rec.pipeline_dirty = g_rec.state = true; break;
    case Op::StreamTargets: {
        auto& k = as<StreamTargetsCmd>(c);
        x.streams = k;
        for (u32 i = 0; i < 4; ++i)
            if (k.buffer[i] && k.offset[i] != ~0u) {
                outside();
                vkCmdUpdateBuffer(g_cmd, g_arenas[k.counter[i].arena].buffer, k.counter[i].offset, 4, &k.offset[i]);
                g_dirty = true;
            }
        break;
    }

    case Op::ClearTarget:
    case Op::ClearDepth: {
        auto& k = as<ClearCmd>(c);
        auto v = g_views[k.view];
        if (!v || !v->view) break;
        bool deep = c->op == Op::ClearDepth;
        if (g_rec.rendering) {  // a target of the rendering that is on can be cleared there
            VkClearAttachment a{};
            bool here = deep && x.targets.depth == k.view;
            for (u32 i = 0; i < 8 && !deep; ++i)
                if (x.targets.target[i] == k.view) here = true, a.colorAttachment = i;
            if (here) {
                a.aspectMask = deep ? ((k.flags & 1 ? VK_IMAGE_ASPECT_DEPTH_BIT : 0) | (k.flags & 2 ? VK_IMAGE_ASPECT_STENCIL_BIT : 0)) & v->image->aspects() : VkImageAspectFlags(VK_IMAGE_ASPECT_COLOR_BIT);
                a.clearValue = clear_value(k, *v);
                VkClearRect r{{{0, 0}, {v->width, v->height}}, 0, std::max(1u, v->is.count)};
                if (a.aspectMask) vkCmdClearAttachments(g_cmd, 1, &a, 1, &r);
                break;
            }
            end_rendering();
        }
        // A clear of all replaces those before it.
        std::erase_if(g_clears, [&](auto& o) { return o.view == v && (!deep || !(o.is.flags & ~k.flags)); });
        g_clears.push_back({v, k});
        break;
    }
    case Op::ClearUav: clear_uav(as<ClearCmd>(c)); break;
    case Op::ClearRects: clear_rects(as<ClearRectsCmd>(c)); break;

    case Op::Draw: {
        auto& k = as<DrawCmd>(c);
        if (before_draw()) vkCmdDraw(g_cmd, k.count, k.instances, k.start, k.first_instance), after_draw();
        break;
    }
    case Op::DrawIndexed: {
        auto& k = as<DrawCmd>(c);
        if (x.index && before_draw()) vkCmdDrawIndexed(g_cmd, k.count, k.instances, k.start, k.base, k.first_instance), after_draw();
        break;
    }
    case Op::DrawIndirect: {
        auto& k = as<IndirectCmd>(c);
        Buffer* b = g_buffers.get(k.buffer);
        touch(b);
        if (g_dirty) end_rendering();
        if (!b || !before_draw()) break;
        VkBuffer q = g_arenas[b->at.arena].buffer;
        if (k.indexed) vkCmdDrawIndexedIndirect(g_cmd, q, b->at.offset + k.offset, 1, 20);
        else vkCmdDrawIndirect(g_cmd, q, b->at.offset + k.offset, 1, 16);
        after_draw();
        break;
    }
    case Op::DrawAuto: {
        auto& k = as<CopyCountCmd>(c);  // the counter, the vertices' stride, and where they start
        end_rendering();
        if (p_draw_xfb && before_draw()) p_draw_xfb(g_cmd, 1, 0, g_arenas[k.counter.arena].buffer, k.counter.offset, k.to, std::max(1u, k.offset)), after_draw();
        break;
    }
    case Op::Dispatch: {
        auto& k = as<DispatchCmd>(c);
        if (before_dispatch()) vkCmdDispatch(g_cmd, k.x, k.y, k.z), g_dirty = true;
        break;
    }
    case Op::DispatchIndirect: {
        auto& k = as<IndirectCmd>(c);
        Buffer* b = g_buffers.get(k.buffer);
        touch(b);
        if (b && before_dispatch()) vkCmdDispatchIndirect(g_cmd, g_arenas[b->at.arena].buffer, b->at.offset + k.offset), g_dirty = true;
        break;
    }
    case Op::CopyCount: {
        auto& k = as<CopyCountCmd>(c);
        Buffer* b = g_buffers.get(k.to);
        if (!b || !k.counter.arena) break;
        outside();
        touch_to_write(b);
        VkBufferCopy r{k.counter.offset, b->at.offset + k.offset, 4};
        vkCmdCopyBuffer(g_cmd, g_arenas[k.counter.arena].buffer, g_arenas[b->at.arena].buffer, 1, &r);
        g_dirty = true;
        break;
    }

    case Op::BeginQuery: {
        auto& k = as<QueryCmd>(c);
        flush_clears();
        end_rendering();
        split_queries();
        std::erase_if(g_queries, [&](auto& q) { return q.id == k.id; });
        g_queries.push_back({k.id, QueryType(k.type), {}});
        g_restart = true;
        break;
    }
    case Op::EndQuery: {
        auto& k = as<QueryCmd>(c);
        Finished f{QueryType(k.type), k.result, {}};
        if (f.type == QueryType::Timestamp) {
            f.slots.push_back(std::make_shared<QuerySlot>(TimestampPool));
            vkCmdWriteTimestamp(g_cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, g_pools[TimestampPool], f.slots[0]->at);
        } else {
            flush_clears();
            end_rendering();
            split_queries();
            for (auto& q : g_queries)
                if (q.id == k.id) f.slots = q.slots;
            std::erase_if(g_queries, [&](auto& q) { return q.id == k.id; });
            g_restart = true;
        }
        g_now->queries.push_back(f);
        break;
    }
    case Op::Predicate: case Op::CreateQuery: case Op::DestroyQuery: break;
    }
}

[[noreturn]] void ring_loop() {
    u32 tail = g_header->tail;
    for (;;) {
        u32 head = __atomic_load_n(&g_header->head, __ATOMIC_ACQUIRE);
        if (head == tail) {
            // A little patience first: waking takes longer than most waits.
            for (int i = 0; i < 2000 && head == tail; ++i) {
                asm volatile("yield");
                head = __atomic_load_n(&g_header->head, __ATOMIC_ACQUIRE);
            }
            while (head == tail) {
                g_header->sleeping = 1;
                __atomic_thread_fence(__ATOMIC_SEQ_CST);
                head = __atomic_load_n(&g_header->head, __ATOMIC_ACQUIRE);
                if (head != tail) break;
                const timespec quiet{2, 0};
                const bool unsaved = g_pipelines_built != g_pipelines_saved;
                if (syscall(SYS_futex, &g_header->sleeping, FUTEX_WAIT, 1, unsaved ? &quiet : nullptr, nullptr, 0) && errno == ETIMEDOUT) save_pipeline_cache();
                head = __atomic_load_n(&g_header->head, __ATOMIC_ACQUIRE);
            }
            g_header->sleeping = 0;
        }
        while (tail != head) {
            auto* c = reinterpret_cast<const Command*>(g_ring + (tail & (kRingSize - 1)));
            if (c->size < sizeof(Command) || c->size > kRingSize || (c->size & 7)) die("a broken command", int(c->op));
            if (g_verbose) log("[gpu] command %u, %u bytes", u32(c->op), c->size);
            run(c);
            tail += c->size;
            __atomic_store_n(&g_header->tail, tail, __ATOMIC_RELEASE);
        }
    }
}

// Fills a picture with a colour and reads it back through memory that another process could share: this takes the
// device, a queue, rendering, and the export of memory, all of which every program needs. False: that memory did not
// come out right on the other side.
bool draws_and_shares() {
    constexpr u32 kSide = 64, kColor = 0xFF8040C0;  // A, B, G, R
    int fd = make_arena({Readback, 0, kSide * kSide * 4});
    if (fd < 0) return false;
    void* shared = mmap(nullptr, kSide * kSide * 4, PROT_READ, MAP_SHARED, fd, 0);
    close(fd);
    if (shared == MAP_FAILED) return false;
    Arena& arena = g_arenas[g_arena_count];

    VkImageCreateInfo ic{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ic.imageType = VK_IMAGE_TYPE_2D;
    ic.format = VK_FORMAT_R8G8B8A8_UNORM;
    ic.extent = {kSide, kSide, 1};
    ic.mipLevels = ic.arrayLayers = 1;
    ic.samples = VK_SAMPLE_COUNT_1_BIT;
    ic.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    VkImage image;
    VK(vkCreateImage(g_dev, &ic, nullptr, &image));
    VkMemoryRequirements need;
    vkGetImageMemoryRequirements(g_dev, image, &need);
    VkMemoryAllocateInfo ma{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, need.size, memory_type(need.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)};
    VkDeviceMemory memory;
    VK(vkAllocateMemory(g_dev, &ma, nullptr, &memory));
    VK(vkBindImageMemory(g_dev, image, memory, 0));
    VkImageViewCreateInfo vc{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vc.image = image;
    vc.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vc.format = ic.format;
    vc.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    VkImageView view;
    VK(vkCreateImageView(g_dev, &vc, nullptr, &view));

    VkCommandPoolCreateInfo pc{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pc.queueFamilyIndex = g_queue_family;
    VkCommandPool pool;
    VK(vkCreateCommandPool(g_dev, &pc, nullptr, &pool));
    VkCommandBufferAllocateInfo ca{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
    VkCommandBuffer cb;
    VK(vkAllocateCommandBuffers(g_dev, &ca, &cb));
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    VK(vkBeginCommandBuffer(cb, &bi));
    auto turn = [&](VkImageLayout from, VkImageLayout to, VkAccessFlags before, VkAccessFlags after, VkPipelineStageFlags a, VkPipelineStageFlags b) {
        VkImageMemoryBarrier m{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr, before, after, from, to, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, image, vc.subresourceRange};
        vkCmdPipelineBarrier(cb, a, b, 0, 0, nullptr, 0, nullptr, 1, &m);
    };
    turn(VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, 0, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
         VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
    VkRenderingAttachmentInfo at{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    at.imageView = view;
    at.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    at.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    at.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    for (int i = 0; i < 4; ++i) at.clearValue.color.float32[i] = float(kColor >> i * 8 & 255) / 255;
    VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
    ri.renderArea.extent = {kSide, kSide};
    ri.layerCount = ri.colorAttachmentCount = 1;
    ri.pColorAttachments = &at;
    vkCmdBeginRendering(cb, &ri);
    vkCmdEndRendering(cb);
    turn(VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT,
         VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
    VkBufferImageCopy copy{};
    copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    copy.imageExtent = ic.extent;
    vkCmdCopyImageToBuffer(cb, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, arena.buffer, 1, &copy);
    VkMemoryBarrier read{VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_HOST_READ_BIT};
    vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &read, 0, nullptr, 0, nullptr);
    VK(vkEndCommandBuffer(cb));
    VkFenceCreateInfo fc{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    VkFence fence;
    VK(vkCreateFence(g_dev, &fc, nullptr, &fence));
    VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    si.commandBufferCount = 1;
    si.pCommandBuffers = &cb;
    VK(vkQueueSubmit(g_queue, 1, &si, fence));
    VK(vkWaitForFences(g_dev, 1, &fence, VK_TRUE, 5000000000ull));
    if (arena.cached) {
        VkMappedMemoryRange all{VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE, nullptr, arena.memory, 0, VK_WHOLE_SIZE};
        VK(vkInvalidateMappedMemoryRanges(g_dev, 1, &all));
    }
    if (arena.gpu) memcpy(arena.map, arena.gpu, arena.size);
    const u32* here = reinterpret_cast<const u32*>(arena.map);
    bool same = true;
    for (u32 i = 0; i < kSide * kSide; ++i) {
        if (here[i] != kColor) die("the picture is wrong", int(i));
        if (static_cast<const u32*>(shared)[i] != kColor) same = false;
    }
    munmap(shared, kSide * kSide * 4);
    vkDestroyFence(g_dev, fence, nullptr);
    vkDestroyCommandPool(g_dev, pool, nullptr);
    vkDestroyImageView(g_dev, view, nullptr);
    vkDestroyImage(g_dev, image, nullptr);
    vkFreeMemory(g_dev, memory, nullptr);
    return same;
}

// Before anybody relies on it. Both ways of sharing memory are tried, the GPU's own memory first, unless
// POCKETNT_GPU_MEMORY=copy. What Direct3D 11.0 needs and is not there ends it. An exempt program (the kernel says which)
// may go without what Lack names; POCKETNT_GPU_LACKS=ok, for tests, lets every program go without anything.
void self_test() {
    init_device();
    const char* way = getenv("POCKETNT_GPU_MEMORY");
    if (way && !strcmp(way, "copy")) p_fd = nullptr;
    if (!g_probe && g_header && g_header->skip_self_test) {
        if (g_header->use_copy) p_fd = nullptr;
    } else {
        if (p_fd && !draws_and_shares()) {
            log("[gpu] the GPU's memory cannot be shared here");
            p_fd = nullptr;
        }
        if (!p_fd) {
            log("[gpu] memory is copied");
            if (!draws_and_shares()) die("memory cannot be shared", errno);
        } else if (g_probe) {
            printf("memory shared via VK_KHR_external_memory_fd\n");
            fflush(stdout);
        }
        if (g_header) g_header->use_copy = p_fd ? 0 : 1;
    }
    const char* lacks = getenv("POCKETNT_GPU_LACKS");
    const std::string& too_much = g_header->exempt ? g_lacks_more : g_lacks;
    if (!too_much.empty() && !(lacks && !strcmp(lacks, "ok"))) die(("the GPU lacks " + too_much).c_str());
}

[[noreturn]] void probe() {
    static Header own;  // nobody else looks at it
    g_header = &own;
    self_test();
    printf("ok\n");
    fflush(stdout);
    _exit(0);
}

}  // namespace

int main(int argc, char** argv) {
    prctl(PR_SET_NAME, "pntgpu");
    if (argc > 1 && !strcmp(argv[1], "--probe")) {
        g_probe = true;
        probe();
    }
    signal(SIGPIPE, SIG_IGN);
    g_verbose = getenv("POCKETNT_GPU_LOG") != nullptr;
    void* m = mmap(nullptr, kHeader + kRingSize, PROT_READ | PROT_WRITE, MAP_SHARED, 1, 0);
    if (m == MAP_FAILED) return 1;
    g_header = static_cast<Header*>(m);
    g_ring = static_cast<u8*>(m) + kHeader;
    self_test();
    create_pipeline_cache();
    VkDescriptorSetLayoutCreateInfo el{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    VK(vkCreateDescriptorSetLayout(g_dev, &el, nullptr, &g_empty_set));
    for (int kind = 0; kind < kPools; ++kind) {
        static constexpr VkQueryType kTypes[] = {VK_QUERY_TYPE_OCCLUSION, VK_QUERY_TYPE_TIMESTAMP, VK_QUERY_TYPE_TRANSFORM_FEEDBACK_STREAM_EXT};
        if (kind == StreamPool && !g_stream_queries) continue;
        VkQueryPoolCreateInfo qi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO, nullptr, 0, kTypes[kind], kQuerySlots, 0};
        VK(vkCreateQueryPool(g_dev, &qi, nullptr, &g_pools[kind]));
        for (u32 i = kQuerySlots; i--;) g_free_slots[kind].push_back(i);
    }
    SamplerCmd plain{};
    plain.filter = 0x15;
    for (u32& a : plain.address) a = 3;
    plain.max_lod = 1000;
    g_plain_sampler = make_sampler(plain);
    g_contexts[0] = std::make_unique<Context>();
    g_ctx = g_contexts[0].get();
    start_submission();
    if (!g_null) make_nothing();
    {
        VkBufferCreateInfo zi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, nullptr, 0, 65536, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT};
        VK(vkCreateBuffer(g_dev, &zi, nullptr, &g_zeros));
        VkMemoryRequirements r;
        vkGetBufferMemoryRequirements(g_dev, g_zeros, &r);
        VkMemoryAllocateInfo ma{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, r.size, memory_type(r.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)};
        VkDeviceMemory m;
        void* p;
        VK(vkAllocateMemory(g_dev, &ma, nullptr, &m));
        VK(vkBindBufferMemory(g_dev, g_zeros, m, 0));
        VK(vkMapMemory(g_dev, m, 0, VK_WHOLE_SIZE, 0, &p));
        memset(p, 0, 65536);
    }
    std::thread(completion_thread).detach();
    std::thread(socket_thread).detach();
    g_header->ready = 1;
    wake(&g_header->ready);
    ring_loop();
}
