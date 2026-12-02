// Minimal Vulkan explicit layer that records the host time of every vkQueuePresentKHR call.
// It changes nothing the application sees, so the same measurement applies to any build.
//
// Enable for one process only:
//   set VK_ADD_LAYER_PATH=<folder with VkLayer_present_logger.json>
//   set VK_INSTANCE_LAYERS=VK_LAYER_KYTY_present_logger
//   set KYTY_PRESENT_LOG=<output .csv>
//
// Output: one line per present, "qpc_ns" (nanoseconds since the layer started). Lines are
// buffered and flushed every 64 presents and at exit.

#define VK_USE_PLATFORM_WIN32_KHR
#include <vulkan/vk_layer.h>
#include <vulkan/vulkan.h>

#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <unordered_map>

#define EXPORT extern "C" __declspec(dllexport)

namespace {

std::mutex                                            g_lock;
std::unordered_map<void*, PFN_vkGetInstanceProcAddr> g_instance_gipa;
std::unordered_map<void*, PFN_vkGetDeviceProcAddr>   g_device_gdpa;
std::unordered_map<void*, PFN_vkQueuePresentKHR>     g_device_present;
FILE*                                                 g_file = nullptr;
LARGE_INTEGER                                         g_freq {};
LARGE_INTEGER                                         g_start {};
unsigned                                              g_count = 0;

void* Key(const void* dispatchable) {
	return *reinterpret_cast<void* const*>(dispatchable);
}

void OpenLog() {
	if (g_file != nullptr) {
		return;
	}
	const char* path = std::getenv("KYTY_PRESENT_LOG");
	if (path == nullptr || *path == '\0') {
		return;
	}
	g_file = std::fopen(path, "w");
	QueryPerformanceFrequency(&g_freq);
	QueryPerformanceCounter(&g_start);
	if (g_file != nullptr) {
		std::fputs("qpc_ns\n", g_file);
		std::atexit([] {
			std::lock_guard lock(g_lock);
			if (g_file != nullptr) {
				std::fflush(g_file);
			}
		});
	}
}

VKAPI_ATTR VkResult VKAPI_CALL QueuePresentKHR(VkQueue queue, const VkPresentInfoKHR* info) {
	LARGE_INTEGER now;
	QueryPerformanceCounter(&now);
	PFN_vkQueuePresentKHR next = nullptr;
	{
		std::lock_guard lock(g_lock);
		next = g_device_present[Key(queue)];
		if (g_file != nullptr) {
			const long long ns = static_cast<long long>(
			    static_cast<double>(now.QuadPart - g_start.QuadPart) * 1e9 /
			    static_cast<double>(g_freq.QuadPart));
			std::fprintf(g_file, "%lld\n", ns);
			if (++g_count % 64 == 0) {
				std::fflush(g_file);
			}
		}
	}
	return next(queue, info);
}

VKAPI_ATTR VkResult VKAPI_CALL CreateInstance(const VkInstanceCreateInfo*  info,
                                              const VkAllocationCallbacks* alloc,
                                              VkInstance*                  instance) {
	auto* chain = static_cast<VkLayerInstanceCreateInfo*>(const_cast<void*>(info->pNext));
	while (chain != nullptr && !(chain->sType == VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO &&
	                             chain->function == VK_LAYER_LINK_INFO)) {
		chain = static_cast<VkLayerInstanceCreateInfo*>(const_cast<void*>(chain->pNext));
	}
	if (chain == nullptr) {
		return VK_ERROR_INITIALIZATION_FAILED;
	}
	const PFN_vkGetInstanceProcAddr next_gipa = chain->u.pLayerInfo->pfnNextGetInstanceProcAddr;
	chain->u.pLayerInfo                        = chain->u.pLayerInfo->pNext;
	auto create = reinterpret_cast<PFN_vkCreateInstance>(next_gipa(nullptr, "vkCreateInstance"));
	const VkResult result = create(info, alloc, instance);
	if (result == VK_SUCCESS) {
		std::lock_guard lock(g_lock);
		g_instance_gipa[Key(*instance)] = next_gipa;
		OpenLog();
	}
	return result;
}

VKAPI_ATTR VkResult VKAPI_CALL CreateDevice(VkPhysicalDevice physical, const VkDeviceCreateInfo* info,
                                            const VkAllocationCallbacks* alloc, VkDevice* device) {
	auto* chain = static_cast<VkLayerDeviceCreateInfo*>(const_cast<void*>(info->pNext));
	while (chain != nullptr && !(chain->sType == VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO &&
	                             chain->function == VK_LAYER_LINK_INFO)) {
		chain = static_cast<VkLayerDeviceCreateInfo*>(const_cast<void*>(chain->pNext));
	}
	if (chain == nullptr) {
		return VK_ERROR_INITIALIZATION_FAILED;
	}
	const PFN_vkGetInstanceProcAddr next_gipa = chain->u.pLayerInfo->pfnNextGetInstanceProcAddr;
	const PFN_vkGetDeviceProcAddr   next_gdpa = chain->u.pLayerInfo->pfnNextGetDeviceProcAddr;
	chain->u.pLayerInfo                        = chain->u.pLayerInfo->pNext;
	auto create = reinterpret_cast<PFN_vkCreateDevice>(next_gipa(nullptr, "vkCreateDevice"));
	const VkResult result = create(physical, info, alloc, device);
	if (result == VK_SUCCESS) {
		std::lock_guard lock(g_lock);
		g_device_gdpa[Key(*device)] = next_gdpa;
		g_device_present[Key(*device)] =
		    reinterpret_cast<PFN_vkQueuePresentKHR>(next_gdpa(*device, "vkQueuePresentKHR"));
	}
	return result;
}

} // namespace

EXPORT VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL PresentLogger_GetDeviceProcAddr(VkDevice    device,
                                                                                const char* name);

EXPORT VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL PresentLogger_GetInstanceProcAddr(VkInstance  instance,
                                                                                  const char* name) {
	if (std::strcmp(name, "vkGetInstanceProcAddr") == 0) {
		return reinterpret_cast<PFN_vkVoidFunction>(&PresentLogger_GetInstanceProcAddr);
	}
	if (std::strcmp(name, "vkGetDeviceProcAddr") == 0) {
		return reinterpret_cast<PFN_vkVoidFunction>(&PresentLogger_GetDeviceProcAddr);
	}
	if (std::strcmp(name, "vkCreateInstance") == 0) {
		return reinterpret_cast<PFN_vkVoidFunction>(&CreateInstance);
	}
	if (std::strcmp(name, "vkCreateDevice") == 0) {
		return reinterpret_cast<PFN_vkVoidFunction>(&CreateDevice);
	}
	if (std::strcmp(name, "vkQueuePresentKHR") == 0) {
		return reinterpret_cast<PFN_vkVoidFunction>(&QueuePresentKHR);
	}
	if (instance == nullptr) {
		return nullptr;
	}
	PFN_vkGetInstanceProcAddr next = nullptr;
	{
		std::lock_guard lock(g_lock);
		next = g_instance_gipa[Key(instance)];
	}
	return next != nullptr ? next(instance, name) : nullptr;
}

EXPORT VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL PresentLogger_GetDeviceProcAddr(VkDevice    device,
                                                                                const char* name) {
	if (std::strcmp(name, "vkGetDeviceProcAddr") == 0) {
		return reinterpret_cast<PFN_vkVoidFunction>(&PresentLogger_GetDeviceProcAddr);
	}
	if (std::strcmp(name, "vkQueuePresentKHR") == 0) {
		return reinterpret_cast<PFN_vkVoidFunction>(&QueuePresentKHR);
	}
	PFN_vkGetDeviceProcAddr next = nullptr;
	{
		std::lock_guard lock(g_lock);
		next = g_device_gdpa[Key(device)];
	}
	return next != nullptr ? next(device, name) : nullptr;
}

EXPORT VKAPI_ATTR VkResult VKAPI_CALL
PresentLogger_NegotiateLoaderLayerInterfaceVersion(VkNegotiateLayerInterface* version) {
	if (version->loaderLayerInterfaceVersion > 2) {
		version->loaderLayerInterfaceVersion = 2;
	}
	version->pfnGetInstanceProcAddr       = &PresentLogger_GetInstanceProcAddr;
	version->pfnGetDeviceProcAddr         = &PresentLogger_GetDeviceProcAddr;
	version->pfnGetPhysicalDeviceProcAddr = nullptr;
	return VK_SUCCESS;
}
