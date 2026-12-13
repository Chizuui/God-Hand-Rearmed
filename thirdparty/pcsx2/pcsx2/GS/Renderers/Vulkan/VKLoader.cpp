// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#include "GS/Renderers/Vulkan/VKLoader.h"

#include "common/Assertions.h"
#include "common/Console.h"
#include "common/DynamicLibrary.h"
#include "common/Error.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#ifdef __ANDROID__
#include <adrenotools/driver.h>
#include <dlfcn.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <fstream>
#endif

extern "C" {

#define VULKAN_MODULE_ENTRY_POINT(name, required) PFN_##name name;
#define VULKAN_INSTANCE_ENTRY_POINT(name, required) PFN_##name name;
#define VULKAN_DEVICE_ENTRY_POINT(name, required) PFN_##name name;
#include "VKEntryPoints.inl"
#undef VULKAN_DEVICE_ENTRY_POINT
#undef VULKAN_INSTANCE_ENTRY_POINT
#undef VULKAN_MODULE_ENTRY_POINT
}

void Vulkan::ResetVulkanLibraryFunctionPointers()
{
#define VULKAN_MODULE_ENTRY_POINT(name, required) name = nullptr;
#define VULKAN_INSTANCE_ENTRY_POINT(name, required) name = nullptr;
#define VULKAN_DEVICE_ENTRY_POINT(name, required) name = nullptr;
#include "VKEntryPoints.inl"
#undef VULKAN_DEVICE_ENTRY_POINT
#undef VULKAN_INSTANCE_ENTRY_POINT
#undef VULKAN_MODULE_ENTRY_POINT
}

static DynamicLibrary s_vulkan_library;

static bool LoadModuleEntryPoints()
{
	bool required_functions_missing = false;
#define VULKAN_MODULE_ENTRY_POINT(name, required) \
	if (!s_vulkan_library.GetSymbol(#name, &name)) \
	{ \
		ERROR_LOG("Vulkan: Failed to load required module function {}", #name); \
		required_functions_missing = true; \
	}

#include "VKEntryPoints.inl"
#undef VULKAN_MODULE_ENTRY_POINT

	if (required_functions_missing)
	{
		Vulkan::ResetVulkanLibraryFunctionPointers();
		s_vulkan_library.Close();
		return false;
	}

	return true;
}

#ifdef __ANDROID__
// GHR, Android: GRAPHICS > GPU Driver. A custom Vulkan driver (an adrenotools driver pack: Turnip for Adreno, malisx2
// for Mali), unpacked by the port into its private folder (PS2X_VULKAN_DRIVER_DIR, ending in '/') with its library's
// name (PS2X_VULKAN_DRIVER_LIB), loaded through libadrenotools' hooked copy of the system loader. Its hook libraries sit
// beside this one (the APK's native library folder). The driver must create an instance, show a GPU and be mapped in
// the process (a hook that did not take loads the system driver silently); else the system driver is opened as usual.
// The maps name a file by the path it was opened through (the app's folder comes as /data/user/0/<package>, a bind
// mount of /data the maps show as /data/data/<package>): the driver's file is matched by its device and inode.
static bool CustomDriverMapped(const char* dir, const char* lib)
{
	struct stat file = {};
	if (stat((std::string(dir) + lib).c_str(), &file) != 0)
		return false;
	std::ifstream maps("/proc/self/maps");
	for (std::string line; std::getline(maps, line);)
	{
		unsigned int high = 0, low = 0;
		unsigned long long inode = 0;
		if (std::sscanf(line.c_str(), "%*s %*s %*s %x:%x %llu", &high, &low, &inode) == 3 && inode == file.st_ino &&
			high == major(file.st_dev) && low == minor(file.st_dev))
			return true;
	}
	return false;
}

static bool CustomDriverWorks(const char* dir, const char* lib)
{
	VkApplicationInfo app = {VK_STRUCTURE_TYPE_APPLICATION_INFO};
	app.apiVersion = VK_API_VERSION_1_1;
	VkInstanceCreateInfo info = {VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
	info.pApplicationInfo = &app;
	VkInstance instance = VK_NULL_HANDLE;
	const VkResult created = vkCreateInstance(&info, nullptr, &instance);
	if (created != VK_SUCCESS)
	{
		std::fprintf(stderr, "[pcsx2-gs] GPU driver %s: vkCreateInstance failed (VkResult %d)\n", lib, static_cast<int>(created));
		return false;
	}
	const auto enumerate = reinterpret_cast<PFN_vkEnumeratePhysicalDevices>(vkGetInstanceProcAddr(instance, "vkEnumeratePhysicalDevices"));
	const auto properties = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties>(vkGetInstanceProcAddr(instance, "vkGetPhysicalDeviceProperties"));
	uint32_t count = 1;
	VkPhysicalDevice gpu = VK_NULL_HANDLE;
	const VkResult result = enumerate ? enumerate(instance, &count, &gpu) : VK_ERROR_INITIALIZATION_FAILED;
	bool works = (result == VK_SUCCESS || result == VK_INCOMPLETE) && count > 0 && gpu != VK_NULL_HANDLE;
	if (!works)
		std::fprintf(stderr, "[pcsx2-gs] GPU driver %s shows no GPU (VkResult %d, %u GPU(s))\n", lib, static_cast<int>(result), count);
	else if (!CustomDriverMapped(dir, lib))
	{
		std::fprintf(stderr, "[pcsx2-gs] GPU driver %s was not loaded (the hook did not take)\n", lib);
		works = false;
	}
	else if (properties)
	{
		VkPhysicalDeviceProperties p = {};
		properties(gpu, &p);
		std::fprintf(stderr, "[pcsx2-gs] GPU driver %s: %s, Vulkan %u.%u.%u, driver version 0x%x\n", lib, p.deviceName,
			VK_API_VERSION_MAJOR(p.apiVersion), VK_API_VERSION_MINOR(p.apiVersion), VK_API_VERSION_PATCH(p.apiVersion),
			p.driverVersion);
	}
	vkDestroyInstance(instance, nullptr);
	return works;
}

static bool s_custom_driver = false; // pcsx2gs (Kamite): Vulkan::IsCustomDriverLoaded

static bool OpenAndroidCustomDriver()
{
	const char* dir = std::getenv("PS2X_VULKAN_DRIVER_DIR");
	const char* lib = std::getenv("PS2X_VULKAN_DRIVER_LIB");
	if (!dir || !*dir || !lib || !*lib)
		return false;
	Dl_info self = {};
	if (!dladdr(reinterpret_cast<void*>(&OpenAndroidCustomDriver), &self) || !self.dli_fname)
		return false;
	std::string hookDir = self.dli_fname;
	hookDir.erase(hookDir.rfind('/') + 1);
	void* handle = adrenotools_open_libvulkan(RTLD_NOW, ADRENOTOOLS_DRIVER_CUSTOM, nullptr, hookDir.c_str(), dir, lib, nullptr, nullptr);
	if (!handle)
	{
		const char* why = dlerror();
		std::fprintf(stderr, "[pcsx2-gs] GPU driver %s could not be loaded (%s): the system driver is used\n", lib,
			why ? why : "libadrenotools gave no reason");
		return false;
	}
	s_vulkan_library.Adopt(handle);
	if (!LoadModuleEntryPoints())
	{
		std::fprintf(stderr, "[pcsx2-gs] GPU driver %s: the loader lacks an entry point: the system driver is used\n", lib);
		return false;
	}
	if (!CustomDriverWorks(dir, lib))
	{
		Vulkan::ResetVulkanLibraryFunctionPointers();
		s_vulkan_library.Close();
		std::fprintf(stderr, "[pcsx2-gs] GPU driver %s: back on the system driver\n", lib);
		return false;
	}
	s_custom_driver = true;
	return true;
}
#endif

bool Vulkan::IsCustomDriverLoaded()
{
#ifdef __ANDROID__
	return s_custom_driver && s_vulkan_library.IsOpen();
#else
	return false;
#endif
}

bool Vulkan::IsVulkanLibraryLoaded()
{
	return s_vulkan_library.IsOpen();
}

bool Vulkan::LoadVulkanLibrary(Error* error)
{
	pxAssertRel(!s_vulkan_library.IsOpen(), "Vulkan module is not loaded.");

#ifdef __APPLE__
	// Check if a path to a specific Vulkan library has been specified.
	char* libvulkan_env = getenv("LIBVULKAN_PATH");
	if (libvulkan_env)
		s_vulkan_library.Open(libvulkan_env, error);
	if (!s_vulkan_library.IsOpen() &&
		!s_vulkan_library.Open(DynamicLibrary::GetVersionedFilename("MoltenVK").c_str(), error))
	{
		return false;
	}
#else
#ifdef __ANDROID__
	if (OpenAndroidCustomDriver())
		return true;
#endif
	// try versioned first, then unversioned.
	if (!s_vulkan_library.Open(DynamicLibrary::GetVersionedFilename("vulkan", 1).c_str(), error) &&
		!s_vulkan_library.Open(DynamicLibrary::GetVersionedFilename("vulkan").c_str(), error))
	{
		return false;
	}
#endif

	return LoadModuleEntryPoints();
}

void Vulkan::UnloadVulkanLibrary()
{
	ResetVulkanLibraryFunctionPointers();
	s_vulkan_library.Close();
#ifdef __ANDROID__
	s_custom_driver = false;
#endif
}

bool Vulkan::LoadVulkanInstanceFunctions(VkInstance instance)
{
	bool required_functions_missing = false;
	auto LoadFunction = [&required_functions_missing, instance](PFN_vkVoidFunction* func_ptr, const char* name, bool is_required) {
		*func_ptr = vkGetInstanceProcAddr(instance, name);
		if (!(*func_ptr) && is_required)
		{
			std::fprintf(stderr, "Vulkan: Failed to load required instance function %s\n", name);
			required_functions_missing = true;
		}
	};

#define VULKAN_INSTANCE_ENTRY_POINT(name, required) \
	LoadFunction(reinterpret_cast<PFN_vkVoidFunction*>(&name), #name, required);
#include "VKEntryPoints.inl"
#undef VULKAN_INSTANCE_ENTRY_POINT

	return !required_functions_missing;
}

bool Vulkan::LoadVulkanDeviceFunctions(VkDevice device)
{
	bool required_functions_missing = false;
	auto LoadFunction = [&required_functions_missing, device](PFN_vkVoidFunction* func_ptr, const char* name, bool is_required) {
		*func_ptr = vkGetDeviceProcAddr(device, name);
		if (!(*func_ptr) && is_required)
		{
			std::fprintf(stderr, "Vulkan: Failed to load required device function %s\n", name);
			required_functions_missing = true;
		}
	};

#define VULKAN_DEVICE_ENTRY_POINT(name, required) \
	LoadFunction(reinterpret_cast<PFN_vkVoidFunction*>(&name), #name, required);
#include "VKEntryPoints.inl"
#undef VULKAN_DEVICE_ENTRY_POINT

	return !required_functions_missing;
}
