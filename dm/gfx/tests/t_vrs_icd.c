// lavapipe with VK_KHR_fragment_shading_rate on top, as a Vulkan driver of its own for the tests (t_gr_vrs.sh writes its JSON file): the extension is listed, the feature told, the device made
//   without either, and vkCmdSetFragmentShadingRateKHR counts what is asked for (a line on stderr at the end) and does nothing. Every pixel is shaded all the same, so the pictures are lavapipe's:
//   what this shows is what the validation layer above says to the way the renderer uses it.   -DREAL="<lavapipe's library>"
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vulkan/vulkan.h>
#define FSR "VK_KHR_fragment_shading_rate"
#define EXPORT __attribute__((visibility("default")))
static void *g_so; static PFN_vkGetInstanceProcAddr R_gipa; static _Atomic long g_sets[5], g_devs;
static void *so(void) { if (!g_so && (g_so = dlopen(REAL, RTLD_NOW | RTLD_LOCAL))) R_gipa = (PFN_vkGetInstanceProcAddr)dlsym(g_so, "vk_icdGetInstanceProcAddr"); return g_so; }
__attribute__((destructor)) static void said(void) { if (atomic_load(&g_devs)) fprintf(stderr, "[vrs] devices made with the rate: %ld; set to 1x1 %ld times, to 2x2 %ld times, else %ld\n", atomic_load(&g_devs), atomic_load(&g_sets[1]), atomic_load(&g_sets[2]), atomic_load(&g_sets[0]) + atomic_load(&g_sets[3]) + atomic_load(&g_sets[4])); }
static VKAPI_ATTR void VKAPI_CALL w_set(VkCommandBuffer cb, const VkExtent2D *s, const VkFragmentShadingRateCombinerOpKHR ops[2]) { (void)cb; atomic_fetch_add(&g_sets[s->width == s->height && s->width <= 2 && !ops[0] && !ops[1] ? s->width : 0], 1); }
#define REALF(n) static PFN_##n R_##n
REALF(vkEnumerateDeviceExtensionProperties); REALF(vkGetPhysicalDeviceFeatures2); REALF(vkGetPhysicalDeviceProperties2); REALF(vkCreateDevice); REALF(vkGetDeviceProcAddr);
static VKAPI_ATTR VkResult VKAPI_CALL w_ext(VkPhysicalDevice pd, const char *layer, uint32_t *n, VkExtensionProperties *p) {
    uint32_t k = 0; VkResult r = R_vkEnumerateDeviceExtensionProperties(pd, layer, &k, NULL); if (r || layer) { *n = k; return r; }
    if (!p) { *n = k + 1; return VK_SUCCESS; }
    uint32_t cap = *n, m = cap; r = R_vkEnumerateDeviceExtensionProperties(pd, NULL, &m, p); if (m < cap) { memset(&p[m], 0, sizeof *p); strcpy(p[m].extensionName, FSR); p[m].specVersion = 2; m++; } else r = VK_INCOMPLETE;
    *n = m; return r;
}
static VKAPI_ATTR void VKAPI_CALL w_feat(VkPhysicalDevice pd, VkPhysicalDeviceFeatures2 *f) {
    R_vkGetPhysicalDeviceFeatures2(pd, f);
    for (VkBaseOutStructure *s = f->pNext; s; s = s->pNext) if (s->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADING_RATE_FEATURES_KHR) { VkPhysicalDeviceFragmentShadingRateFeaturesKHR *v = (void *)s; v->pipelineFragmentShadingRate = VK_TRUE; v->primitiveFragmentShadingRate = v->attachmentFragmentShadingRate = VK_FALSE; }
}
static VKAPI_ATTR void VKAPI_CALL w_prop(VkPhysicalDevice pd, VkPhysicalDeviceProperties2 *q) {
    R_vkGetPhysicalDeviceProperties2(pd, q);
    for (VkBaseOutStructure *s = q->pNext; s; s = s->pNext) if (s->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADING_RATE_PROPERTIES_KHR) { VkPhysicalDeviceFragmentShadingRatePropertiesKHR *v = (void *)s; void *nx = v->pNext; memset(v, 0, sizeof *v);
        v->sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADING_RATE_PROPERTIES_KHR; v->pNext = nx; v->maxFragmentSize = (VkExtent2D){ 2, 2 }; v->maxFragmentSizeAspectRatio = 2; v->maxFragmentShadingRateCoverageSamples = 16; v->maxFragmentShadingRateRasterizationSamples = VK_SAMPLE_COUNT_4_BIT; }
}
static VKAPI_ATTR VkResult VKAPI_CALL w_rates(VkPhysicalDevice pd, uint32_t *n, VkPhysicalDeviceFragmentShadingRateKHR *r) {
    (void)pd; static const struct { uint32_t px; VkSampleCountFlags s; } K[2] = { { 2, VK_SAMPLE_COUNT_1_BIT | VK_SAMPLE_COUNT_4_BIT }, { 1, ~0u } }; if (!r) { *n = 2; return VK_SUCCESS; }
    uint32_t m = *n < 2 ? *n : 2; for (uint32_t i = 0; i < m; i++) { r[i].sampleCounts = K[i].s; r[i].fragmentSize = (VkExtent2D){ K[i].px, K[i].px }; } *n = m; return m < 2 ? VK_INCOMPLETE : VK_SUCCESS;
}
static VKAPI_ATTR VkResult VKAPI_CALL w_dev(VkPhysicalDevice pd, const VkDeviceCreateInfo *ci, const VkAllocationCallbacks *a, VkDevice *o) {
    VkDeviceCreateInfo c = *ci; const char **x = calloc(c.enabledExtensionCount + 1, sizeof *x); uint32_t n = 0; int ext = 0, feat = 0; for (uint32_t i = 0; i < c.enabledExtensionCount; i++) if (strcmp(c.ppEnabledExtensionNames[i], FSR)) x[n++] = c.ppEnabledExtensionNames[i]; else ext = 1;
    c.ppEnabledExtensionNames = x; c.enabledExtensionCount = n; VkBaseOutStructure *was = NULL, *at = NULL;   // (the feature's structure taken out of the chain for the call)
    for (VkBaseOutStructure *s = (VkBaseOutStructure *)&c; s; s = s->pNext) if (s->pNext && s->pNext->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADING_RATE_FEATURES_KHR) { at = s; was = s->pNext; feat = ((VkPhysicalDeviceFragmentShadingRateFeaturesKHR *)was)->pipelineFragmentShadingRate; s->pNext = was->pNext; break; }
    VkResult r = R_vkCreateDevice(pd, &c, a, o); if (at && at != (VkBaseOutStructure *)&c) at->pNext = was; free(x); if (!r && ext && feat) atomic_fetch_add(&g_devs, 1); return r;
}
static VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL w_gdpa(VkDevice d, const char *n) { return !strcmp(n, "vkCmdSetFragmentShadingRateKHR") ? (PFN_vkVoidFunction)w_set : R_vkGetDeviceProcAddr(d, n); }
EXPORT VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vk_icdGetInstanceProcAddr(VkInstance in, const char *n) {
    PFN_vkVoidFunction r = so() && R_gipa ? R_gipa(in, n) : NULL;
#define W(name, as, w) if (!strcmp(n, name)) { if (r) R_##as = (PFN_##as)r; return r ? (PFN_vkVoidFunction)w : NULL; }
    W("vkEnumerateDeviceExtensionProperties", vkEnumerateDeviceExtensionProperties, w_ext) W("vkGetPhysicalDeviceFeatures2", vkGetPhysicalDeviceFeatures2, w_feat) W("vkGetPhysicalDeviceFeatures2KHR", vkGetPhysicalDeviceFeatures2, w_feat)
    W("vkGetPhysicalDeviceProperties2", vkGetPhysicalDeviceProperties2, w_prop) W("vkGetPhysicalDeviceProperties2KHR", vkGetPhysicalDeviceProperties2, w_prop) W("vkCreateDevice", vkCreateDevice, w_dev) W("vkGetDeviceProcAddr", vkGetDeviceProcAddr, w_gdpa)
    if (!strcmp(n, "vkGetPhysicalDeviceFragmentShadingRatesKHR")) return (PFN_vkVoidFunction)w_rates;
    if (!strcmp(n, "vkCmdSetFragmentShadingRateKHR")) return (PFN_vkVoidFunction)w_set;
    if (!strcmp(n, "vkGetInstanceProcAddr")) return (PFN_vkVoidFunction)vk_icdGetInstanceProcAddr;
    return r;
}
EXPORT VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vk_icdGetPhysicalDeviceProcAddr(VkInstance in, const char *n) { if (!strcmp(n, "vkGetPhysicalDeviceFragmentShadingRatesKHR")) return (PFN_vkVoidFunction)w_rates; PFN_vkGetInstanceProcAddr f = so() ? (PFN_vkGetInstanceProcAddr)dlsym(g_so, "vk_icdGetPhysicalDeviceProcAddr") : NULL; return f ? f(in, n) : NULL; }
EXPORT VKAPI_ATTR VkResult VKAPI_CALL vk_icdNegotiateLoaderICDInterfaceVersion(uint32_t *v) { VkResult (*f)(uint32_t *) = so() ? (VkResult (*)(uint32_t *))dlsym(g_so, "vk_icdNegotiateLoaderICDInterfaceVersion") : NULL; return f ? f(v) : VK_ERROR_INCOMPATIBLE_DRIVER; }
