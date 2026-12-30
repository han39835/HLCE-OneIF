#include <vulkan/vulkan.h>
#include <GLFW/glfw3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <sys/stat.h>
#include <pthread.h>
#include <unistd.h>
#include <stdint.h>
#include <stdatomic.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <fcntl.h>

static uint32_t left_4b_global = 0, right_4b_global = 0;
static volatile int vlm_trigger = 0;
static volatile int vlm_busy = 0;
static _Atomic uint32_t vlm_hash = 0;
static pthread_t vlm_t;
static int term_spawned = 0;

#define W 1920
#define H 1080
#define W2 (W/2)
#define PI 3.14159265358979
#define PLATE_FLOATS 147456
#define OUT_W (W / 2)
#define OUT_H (H / 2)
#define RING_TOTAL 144
#define RING_VRAM  37
#define FRAME_SIZE ((VkDeviceSize)W * H * 4)
#define HALF_SIZE  ((VkDeviceSize)W2 * H * 4)

#define MIRROR_W 240
#define MIRROR_H 135
#define MIRROR_FRAME (MIRROR_W * MIRROR_H)
#define MIRROR_SLOTS 37
static uint8_t cpu_ring[MIRROR_SLOTS][MIRROR_FRAME];

VkBuffer ring_vram; VkDeviceMemory ring_vram_mem;
int ring_idx = 0;

typedef VkResult (VKAPI_PTR *PFN_vkCreateSwapchainKHR)(VkDevice, const VkSwapchainCreateInfoKHR*, const VkAllocationCallbacks*, VkSwapchainKHR*);
typedef VkResult (VKAPI_PTR *PFN_vkGetSwapchainImagesKHR)(VkDevice, VkSwapchainKHR, uint32_t*, VkImage*);
typedef VkResult (VKAPI_PTR *PFN_vkAcquireNextImageKHR)(VkDevice, VkSwapchainKHR, uint64_t, VkSemaphore, VkFence, uint32_t*);
typedef VkResult (VKAPI_PTR *PFN_vkQueuePresentKHR)(VkQueue, const VkPresentInfoKHR*);

static void vkc(VkResult r) { if (r != VK_SUCCESS) { fprintf(stderr, "VK error %d at line %d\n", (int)r, __LINE__); exit(1); } }

static float cam_az = 2.34f, cam_el = -1.11f;
static double last_mx, last_my;
static int dragging = 0;
static volatile int p_busy = 0;

static void cb_cursor(GLFWwindow *w, double x, double y) {
    (void)w;
    if (dragging == 1) {
        cam_az -= (float)(x - last_mx) * 0.005f;
        cam_el += (float)(y - last_my) * 0.005f;
        if (cam_el > 50.0f) cam_el = 50.0f;
        if (cam_el < -50.0f) cam_el = -50.0f;
    }
    last_mx = x; last_my = y;
}
static void cb_mouse(GLFWwindow *w, int b, int a, int m) {
    (void)w; (void)b; (void)m;
    if (a == GLFW_PRESS) dragging = 1;
    else if (a == GLFW_RELEASE) dragging = 0;
}
static void cb_key(GLFWwindow *w, int key, int sc, int action, int mods) {
    (void)w; (void)sc; (void)mods;
    if (action == GLFW_PRESS && key == GLFW_KEY_ESCAPE)
        glfwSetWindowShouldClose(w, 1);
    if (action == GLFW_PRESS && key == GLFW_KEY_P && !p_busy)
        dragging = 99;
    if (action == GLFW_PRESS && key == GLFW_KEY_R)
        dragging = 98;
}

static uint32_t *load_spv(const char *path, size_t *out_size) {
    FILE *f = fopen(path, "rb");
    if (!f) { fprintf(stderr, "MISSING: %s\n", path); exit(1); }
    fseek(f, 0, SEEK_END); *out_size = ftell(f); fseek(f, 0, SEEK_SET);
    uint32_t *data = malloc(*out_size);
    if (fread(data, 1, *out_size, f) != *out_size) { fclose(f); exit(1); }
    fclose(f); return data;
}

 static void *vlm_thread(void *arg) {
    (void)arg;
    while (1) {
        if (!vlm_trigger) { usleep(100000); continue; }
        vlm_trigger = 0;
        if (vlm_busy) continue;
        vlm_busy = 1;

        char prompt[8192];
        int off = 0;
        off += snprintf(prompt + off, sizeof(prompt) - off,
            "left=0x%08x right=0x%08x. 37-frame window, 6x6 grid per frame (0-255 luminance):\n",
            left_4b_global, right_4b_global);
        for (int f = 0; f < 37; f++) {
            int src = (ring_idx - 37 + f + 144) % 144;
            uint8_t *frame = cpu_ring[src % MIRROR_SLOTS];
            off += snprintf(prompt + off, sizeof(prompt) - off, "f%d:", f);
            for (int gy = 0; gy < 6; gy++)
                for (int gx = 0; gx < 6; gx++) {
                    int sum = 0;
                    for (int dy = 0; dy < 22; dy++)
                        for (int dx = 0; dx < 40; dx++)
                            sum += frame[(gy*22+dy) * MIRROR_W + gx*40+dx];
                    off += snprintf(prompt + off, sizeof(prompt) - off, " %3d", sum / 880);
                }
            off += snprintf(prompt + off, sizeof(prompt) - off, "\n");
        }
        off += snprintf(prompt + off, sizeof(prompt) - off,
            "Describe the pattern. What changes frame to frame?");

        int fd = socket(AF_INET, SOCK_STREAM, 0);
        struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(8080), .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
        if (connect(fd, (struct sockaddr*)&a, sizeof(a)) == 0) {
            char req[8192];
            int rlen = snprintf(req, sizeof(req), "{\"prompt\":\"%s\"}", prompt);
            send(fd, req, rlen, 0);
            char resp[4096] = {0}; int total = 0;
            while (total < 4095) { int n = recv(fd, resp+total, 4095-total, 0); if (n<=0) break; total+=n; }
            close(fd);
            char *s = strstr(resp, "\"r\":\"");
            if (s) { s += 5; char *e = strchr(s, '"'); if (e) *e = 0;
                printf("[vlm] %s\n", s);

                uint32_t h = 0; for (int i = 0; s[i]; i++) h = h*31 + (unsigned char)s[i];
                vlm_hash = h;
            }
        } else { printf("[vlm] server not running\n"); }
        vlm_busy = 0; p_busy = 0;
    }
    return NULL;
}

int main(int argc, char **argv) {
    int min_imgs = 2;
    int drv_flag = -1, ovl_flag = -1;
    for (int i = 1; i < argc; i++) {
        if (strncmp(argv[i], "-s", 2) == 0 && i + 1 < argc)
            min_imgs = atoi(argv[++i]);
        else if (strncmp(argv[i], "-d1", 3) == 0 && i + 1 < argc)
            drv_flag = atoi(argv[++i]);
        else if (strncmp(argv[i], "-d2", 3) == 0 && i + 1 < argc)
            ovl_flag = atoi(argv[++i]);
    }
    printf("dino - live compute viewer (split: 6600|7600)\n");

    if (!glfwInit()) { fprintf(stderr, "glfwInit failed\n"); return 1; }

    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);

    GLFWwindow *win = glfwCreateWindow(W, H, "figure8", NULL, NULL);
    if (!win) { fprintf(stderr, "GLFW window failed\n"); return 1; }

    int sw = W, sh = H;
    printf("surface: %dx%d\n", sw, sh);

    glfwSetCursorPosCallback(win, cb_cursor);
    glfwSetMouseButtonCallback(win, cb_mouse);
    glfwSetKeyCallback(win, cb_key);
    glfwGetCursorPos(win, &last_mx, &last_my);

    VkApplicationInfo ai = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .pApplicationName = "dino", .applicationVersion = 1, .pEngineName = "dino", .engineVersion = 1, .apiVersion = VK_API_VERSION_1_0 };
    uint32_t extCount = 0;
    const char **reqExts = glfwGetRequiredInstanceExtensions(&extCount);
    VkInstanceCreateInfo ici = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &ai, .enabledExtensionCount = extCount, .ppEnabledExtensionNames = reqExts };
    VkInstance inst;
    vkc(vkCreateInstance(&ici, NULL, &inst));

    VkSurfaceKHR surf;
    vkc(glfwCreateWindowSurface(inst, win, NULL, &surf));

    uint32_t n = 0;
    vkEnumeratePhysicalDevices(inst, &n, NULL);
    if (n < 2) { fprintf(stderr, "need 2 GPUs\n"); return 1; }
    VkPhysicalDevice *pds = malloc(n * sizeof(VkPhysicalDevice));
    vkEnumeratePhysicalDevices(inst, &n, pds);

    int drv_i = 0, ovl_i = -1;
    if (drv_flag >= 0) {
        drv_i = drv_flag;
        if (ovl_flag >= 0) ovl_i = ovl_flag;
        else if (n >= 2) ovl_i = (drv_i == 0) ? 1 : 0;
    } else {
        for (uint32_t i = 0; i < n; i++) {
            VkPhysicalDeviceProperties pp;
            vkGetPhysicalDeviceProperties(pds[i], &pp);
            if (strstr(pp.deviceName, "NAVI33")) { drv_i = (int)i; break; }
        }
        if (n >= 2) ovl_i = (drv_i == 0) ? 1 : 0;
    }
    VkPhysicalDevice drv_pd = pds[drv_i];
    VkPhysicalDevice ovl_pd = pds[ovl_i];

    VkPhysicalDeviceProperties prop;
    vkGetPhysicalDeviceProperties(drv_pd, &prop);
    printf("ENGINE: %s\n", prop.deviceName);
    VkPhysicalDeviceMemoryProperties mp;
    vkGetPhysicalDeviceMemoryProperties(drv_pd, &mp);

    uint32_t qf = 0, qfc = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(drv_pd, &qfc, NULL);
    VkQueueFamilyProperties *qfps = malloc(qfc * sizeof(VkQueueFamilyProperties));
    vkGetPhysicalDeviceQueueFamilyProperties(drv_pd, &qfc, qfps);
    for (uint32_t i = 0; i < qfc; i++)
        if (qfps[i].queueFlags & (VK_QUEUE_COMPUTE_BIT | VK_QUEUE_GRAPHICS_BIT)) { qf = i; break; }

    float pq = 1.0f;
    VkDeviceQueueCreateInfo dqci = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = qf, .queueCount = 1, .pQueuePriorities = &pq };
    const char *exts[] = { VK_KHR_SWAPCHAIN_EXTENSION_NAME };
    VkDeviceCreateInfo dci = { .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1, .pQueueCreateInfos = &dqci, .enabledExtensionCount = 1, .ppEnabledExtensionNames = exts };
    VkDevice dev;
    vkc(vkCreateDevice(drv_pd, &dci, NULL, &dev));
    VkQueue q;
    vkGetDeviceQueue(dev, qf, 0, &q);

    VkPhysicalDeviceProperties prop_ovl;
    vkGetPhysicalDeviceProperties(ovl_pd, &prop_ovl);
    printf("OVERLAY: %s\n", prop_ovl.deviceName);
    VkPhysicalDeviceMemoryProperties mp_ovl;
    vkGetPhysicalDeviceMemoryProperties(ovl_pd, &mp_ovl);

    uint32_t qf_ovl = 0, qfc_ovl = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(ovl_pd, &qfc_ovl, NULL);
    VkQueueFamilyProperties *qfps_ovl = malloc(qfc_ovl * sizeof(VkQueueFamilyProperties));
    vkGetPhysicalDeviceQueueFamilyProperties(ovl_pd, &qfc_ovl, qfps_ovl);
    for (uint32_t i = 0; i < qfc_ovl; i++)
        if (qfps_ovl[i].queueFlags & VK_QUEUE_COMPUTE_BIT) { qf_ovl = i; break; }

    float pq_ovl = 1.0f;
    VkDeviceQueueCreateInfo dqci_ovl = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = qf_ovl, .queueCount = 1, .pQueuePriorities = &pq_ovl };
    VkDeviceCreateInfo dci_ovl = { .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1, .pQueueCreateInfos = &dqci_ovl, .enabledExtensionCount = 0, .ppEnabledExtensionNames = NULL };
    VkDevice dev_ovl;
    vkc(vkCreateDevice(ovl_pd, &dci_ovl, NULL, &dev_ovl));
    VkQueue q_ovl;
    vkGetDeviceQueue(dev_ovl, qf_ovl, 0, &q_ovl);
    free(qfps_ovl);

    /* --- swapchain (on ENGINE) --- */
    PFN_vkCreateSwapchainKHR pfnCreateSwapchain = (PFN_vkCreateSwapchainKHR)vkGetDeviceProcAddr(dev, "vkCreateSwapchainKHR");
    PFN_vkGetSwapchainImagesKHR pfnGetSwapchainImages = (PFN_vkGetSwapchainImagesKHR)vkGetDeviceProcAddr(dev, "vkGetSwapchainImagesKHR");
    PFN_vkAcquireNextImageKHR pfnAcquireNextImage = (PFN_vkAcquireNextImageKHR)vkGetDeviceProcAddr(dev, "vkAcquireNextImageKHR");
    PFN_vkQueuePresentKHR pfnQueuePresent = (PFN_vkQueuePresentKHR)vkGetDeviceProcAddr(dev, "vkQueuePresentKHR");
    if (!pfnCreateSwapchain || !pfnGetSwapchainImages || !pfnAcquireNextImage || !pfnQueuePresent) {
        fprintf(stderr, "MISSING swapchain function\n"); return 1;
    }

    VkSurfaceCapabilitiesKHR caps;
    vkc(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(drv_pd, surf, &caps));
    uint32_t sc_w, sc_h;
    if (caps.currentExtent.width != 0xFFFFFFFF) {
        sc_w = caps.currentExtent.width;
        sc_h = caps.currentExtent.height;
    } else {
        sc_w = sw;
        sc_h = sh;
    }

    VkSurfaceFormatKHR sf = { .format = VK_FORMAT_B8G8R8A8_UNORM, .colorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR };
    VkSwapchainCreateInfoKHR scic = {
        .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
        .surface = surf,
        .minImageCount = min_imgs,
        .imageFormat = sf.format,
        .imageColorSpace = sf.colorSpace,
        .imageExtent = { W, H },
        .imageArrayLayers = 1,
        .imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
        .imageSharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .preTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR,
        .compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
        .presentMode = VK_PRESENT_MODE_FIFO_RELAXED_KHR,
        .clipped = VK_TRUE
    };
    if (min_imgs > 8) min_imgs = 8;
    VkSwapchainKHR swap;
    vkc(pfnCreateSwapchain(dev, &scic, NULL, &swap));
    uint32_t scN = 0;
    pfnGetSwapchainImages(dev, swap, &scN, NULL);
    VkImage *scImgs = malloc(scN * sizeof(VkImage));
    pfnGetSwapchainImages(dev, swap, &scN, scImgs);
    printf("swapchain OK (%u images)\n", scN);
    VkImageView scViews[8];

    for (uint32_t i = 0; i < scN; i++) {
        VkImageViewCreateInfo ivc = { .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
            .image = scImgs[i], .viewType = VK_IMAGE_VIEW_TYPE_2D,
            .format = sf.format,
            .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
        vkc(vkCreateImageView(dev, &ivc, NULL, &scViews[i]));
    }

    /* === ENGINE buffers === */
    VkBuffer play_buf; VkDeviceMemory play_mem;
    {
        VkBufferCreateInfo bc = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = PLATE_FLOATS * 4, .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, .sharingMode = VK_SHARING_MODE_EXCLUSIVE };
        vkc(vkCreateBuffer(dev, &bc, NULL, &play_buf));
        VkMemoryRequirements mr;
        vkGetBufferMemoryRequirements(dev, play_buf, &mr);
        VkMemoryAllocateInfo ma = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size };
        for (uint32_t i = 0; i < mp.memoryTypeCount; i++)
            if ((mr.memoryTypeBits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) { ma.memoryTypeIndex = i; break; }
        vkc(vkAllocateMemory(dev, &ma, NULL, &play_mem));
        vkc(vkBindBufferMemory(dev, play_buf, play_mem, 0));
    }

    VkBuffer out_buf; VkDeviceMemory out_mem;
    {
        VkBufferCreateInfo bc = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = FRAME_SIZE, .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, .sharingMode = VK_SHARING_MODE_EXCLUSIVE };
        vkc(vkCreateBuffer(dev, &bc, NULL, &out_buf));
        VkMemoryRequirements mr;
        vkGetBufferMemoryRequirements(dev, out_buf, &mr);
        VkMemoryAllocateInfo ma = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size };
        for (uint32_t i = 0; i < mp.memoryTypeCount; i++)
            if ((mr.memoryTypeBits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & (VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT))) { ma.memoryTypeIndex = i; break; }
        vkc(vkAllocateMemory(dev, &ma, NULL, &out_mem));
        vkc(vkBindBufferMemory(dev, out_buf, out_mem, 0));
    }
    VkBuffer rb_buf; VkDeviceMemory rb_mem;
    {
    VkBufferCreateInfo bc = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = FRAME_SIZE, .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT, .sharingMode = VK_SHARING_MODE_EXCLUSIVE };
    vkc(vkCreateBuffer(dev, &bc, NULL, &rb_buf));
    VkMemoryRequirements mr;
    vkGetBufferMemoryRequirements(dev, rb_buf, &mr);
    VkMemoryAllocateInfo ma = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size };
    for (uint32_t i = 0; i < mp.memoryTypeCount; i++)
        if ((mr.memoryTypeBits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT))) { ma.memoryTypeIndex = i; break; }
    vkc(vkAllocateMemory(dev, &ma, NULL, &rb_mem));
    vkc(vkBindBufferMemory(dev, rb_buf, rb_mem, 0));
    }
    VkBuffer stage_buf; VkDeviceMemory stage_mem;
    {
        VkBufferCreateInfo bc = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = PLATE_FLOATS * 4, .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT, .sharingMode = VK_SHARING_MODE_EXCLUSIVE };
        vkc(vkCreateBuffer(dev, &bc, NULL, &stage_buf));
        VkMemoryRequirements mr;
        vkGetBufferMemoryRequirements(dev, stage_buf, &mr);
        VkMemoryAllocateInfo ma = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size };
        for (uint32_t i = 0; i < mp.memoryTypeCount; i++)
            if ((mr.memoryTypeBits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT)) { ma.memoryTypeIndex = i; break; }
        vkc(vkAllocateMemory(dev, &ma, NULL, &stage_mem));
        vkc(vkBindBufferMemory(dev, stage_buf, stage_mem, 0));
    }

    {
        VkBufferCreateInfo bc = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = (VkDeviceSize)RING_VRAM * FRAME_SIZE, .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, .sharingMode = VK_SHARING_MODE_EXCLUSIVE };
        vkc(vkCreateBuffer(dev, &bc, NULL, &ring_vram));
        VkMemoryRequirements mr;
        vkGetBufferMemoryRequirements(dev, ring_vram, &mr);
        VkMemoryAllocateInfo ma = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size };
        for (uint32_t i = 0; i < mp.memoryTypeCount; i++)
            if ((mr.memoryTypeBits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) { ma.memoryTypeIndex = i; break; }
        vkc(vkAllocateMemory(dev, &ma, NULL, &ring_vram_mem));
        vkc(vkBindBufferMemory(dev, ring_vram, ring_vram_mem, 0));
    }
    printf("ring OK (%d slots x %.1f MB)\n", RING_VRAM, FRAME_SIZE / 1048576.0);

    /* === OVERLAY buffers === */
    VkBuffer play_buf_ovl; VkDeviceMemory play_mem_ovl;
    {
        VkBufferCreateInfo bc = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = PLATE_FLOATS * 4, .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, .sharingMode = VK_SHARING_MODE_EXCLUSIVE };
        vkc(vkCreateBuffer(dev_ovl, &bc, NULL, &play_buf_ovl));
        VkMemoryRequirements mr;
        vkGetBufferMemoryRequirements(dev_ovl, play_buf_ovl, &mr);
        VkMemoryAllocateInfo ma = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size };
        for (uint32_t i = 0; i < mp_ovl.memoryTypeCount; i++)
            if ((mr.memoryTypeBits & (1u << i)) && (mp_ovl.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) { ma.memoryTypeIndex = i; break; }
        vkc(vkAllocateMemory(dev_ovl, &ma, NULL, &play_mem_ovl));
        vkc(vkBindBufferMemory(dev_ovl, play_buf_ovl, play_mem_ovl, 0));
    }

    VkBuffer stage_buf_ovl; VkDeviceMemory stage_mem_ovl;
    {
        VkBufferCreateInfo bc = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = PLATE_FLOATS * 4, .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT, .sharingMode = VK_SHARING_MODE_EXCLUSIVE };
        vkc(vkCreateBuffer(dev_ovl, &bc, NULL, &stage_buf_ovl));
        VkMemoryRequirements mr;
        vkGetBufferMemoryRequirements(dev_ovl, stage_buf_ovl, &mr);
        VkMemoryAllocateInfo ma = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size };
        for (uint32_t i = 0; i < mp_ovl.memoryTypeCount; i++)
            if ((mr.memoryTypeBits & (1u << i)) && (mp_ovl.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT)) { ma.memoryTypeIndex = i; break; }
        vkc(vkAllocateMemory(dev_ovl, &ma, NULL, &stage_mem_ovl));
        vkc(vkBindBufferMemory(dev_ovl, stage_buf_ovl, stage_mem_ovl, 0));
    }

    VkBuffer out_buf_ovl; VkDeviceMemory out_mem_ovl;
    {
        VkBufferCreateInfo bc = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = FRAME_SIZE, .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, .sharingMode = VK_SHARING_MODE_EXCLUSIVE };
        vkc(vkCreateBuffer(dev_ovl, &bc, NULL, &out_buf_ovl));
        VkMemoryRequirements mr;
        vkGetBufferMemoryRequirements(dev_ovl, out_buf_ovl, &mr);
        VkMemoryAllocateInfo ma = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size };
        for (uint32_t i = 0; i < mp_ovl.memoryTypeCount; i++)
            if ((mr.memoryTypeBits & (1u << i)) && (mp_ovl.memoryTypes[i].propertyFlags & (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT))) { ma.memoryTypeIndex = i; break; }
        vkc(vkAllocateMemory(dev_ovl, &ma, NULL, &out_mem_ovl));
        vkc(vkBindBufferMemory(dev_ovl, out_buf_ovl, out_mem_ovl, 0));
    }

    /* --- upload chord to both GPUs --- */
    {
        FILE *f = fopen("plate_data.bin", "rb");
        if (!f) { fprintf(stderr, "MISSING: plate_data.bin\n"); return 1; }
        fseek(f, 0, SEEK_END); long fsize = ftell(f); fseek(f, 0, SEEK_SET);
        printf("chord: %ld bytes\n", fsize);

        void *m;
        vkc(vkMapMemory(dev, stage_mem, 0, fsize, 0, &m));
        fread(m, 1, fsize, f);
        vkUnmapMemory(dev, stage_mem);

        fseek(f, 0, SEEK_SET);
        vkc(vkMapMemory(dev_ovl, stage_mem_ovl, 0, fsize, 0, &m));
        fread(m, 1, fsize, f);
        vkUnmapMemory(dev_ovl, stage_mem_ovl);
        fclose(f);

        VkCommandPool cp0;
        vkc(vkCreateCommandPool(dev, &(VkCommandPoolCreateInfo){.sType=VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,.queueFamilyIndex=qf}, NULL, &cp0));
        VkCommandBuffer c0;
        vkc(vkAllocateCommandBuffers(dev, &(VkCommandBufferAllocateInfo){.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,.commandPool=cp0,.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY,.commandBufferCount=1}, &c0));
        vkc(vkBeginCommandBuffer(c0, &(VkCommandBufferBeginInfo){.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT}));
        vkCmdCopyBuffer(c0, stage_buf, play_buf, 1, &(VkBufferCopy){.srcOffset=0,.dstOffset=0,.size=fsize});
        vkc(vkEndCommandBuffer(c0));
        vkc(vkQueueSubmit(q, 1, &(VkSubmitInfo){.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO,.commandBufferCount=1,.pCommandBuffers=&c0}, NULL));
        vkc(vkQueueWaitIdle(q));
        vkFreeCommandBuffers(dev, cp0, 1, &c0);
        vkDestroyCommandPool(dev, cp0, NULL);

        VkCommandPool cp0o;
        vkc(vkCreateCommandPool(dev_ovl, &(VkCommandPoolCreateInfo){.sType=VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,.queueFamilyIndex=qf_ovl}, NULL, &cp0o));
        VkCommandBuffer c0o;
        vkc(vkAllocateCommandBuffers(dev_ovl, &(VkCommandBufferAllocateInfo){.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,.commandPool=cp0o,.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY,.commandBufferCount=1}, &c0o));
        vkc(vkBeginCommandBuffer(c0o, &(VkCommandBufferBeginInfo){.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT}));
        vkCmdCopyBuffer(c0o, stage_buf_ovl, play_buf_ovl, 1, &(VkBufferCopy){.srcOffset=0,.dstOffset=0,.size=fsize});
        vkc(vkEndCommandBuffer(c0o));
        vkc(vkQueueSubmit(q_ovl, 1, &(VkSubmitInfo){.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO,.commandBufferCount=1,.pCommandBuffers=&c0o}, NULL));
        vkc(vkQueueWaitIdle(q_ovl));
        vkFreeCommandBuffers(dev_ovl, cp0o, 1, &c0o);
        vkDestroyCommandPool(dev_ovl, cp0o, NULL);
    }
    printf("chord uploaded to both\n");

    {
        FILE *lf = fopen("cycle.txt", "rb");
        if (lf) { fread(&left_4b_global, 4, 1, lf); fclose(lf); }
        FILE *rf = fopen("right_cycle.txt", "rb");
        if (rf) { fread(&right_4b_global, 4, 1, rf); fclose(rf); }
        printf("left=0x%08x right=0x%08x\n", left_4b_global, right_4b_global);
    }

    /* === shader + pipelines === */
    size_t spv_sz;
    uint32_t *spv = load_spv("wave_funnel.comp.spv", &spv_sz);

    VkShaderModule cmod;
    vkc(vkCreateShaderModule(dev, &(VkShaderModuleCreateInfo){.sType=VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,.codeSize=spv_sz,.pCode=spv}, NULL, &cmod));
    VkDescriptorSetLayoutBinding bl[2] = {
        { .binding = 0, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT },
        { .binding = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT }
    };
    VkDescriptorSetLayout cdsn;
    vkc(vkCreateDescriptorSetLayout(dev, &(VkDescriptorSetLayoutCreateInfo){.sType=VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,.bindingCount=2,.pBindings=bl}, NULL, &cdsn));
    VkDescriptorPoolSize dps = { .type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .descriptorCount = 2 };
    VkDescriptorPool cdp;
    vkc(vkCreateDescriptorPool(dev, &(VkDescriptorPoolCreateInfo){.sType=VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,.maxSets=1,.poolSizeCount=1,.pPoolSizes=&dps}, NULL, &cdp));
    VkDescriptorSet cds;
    vkc(vkAllocateDescriptorSets(dev, &(VkDescriptorSetAllocateInfo){.sType=VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,.descriptorPool=cdp,.descriptorSetCount=1,.pSetLayouts=&cdsn}, &cds));
    VkDescriptorBufferInfo dbi[2] = {
        { .buffer = play_buf, .offset = 0, .range = PLATE_FLOATS * 4 },
        { .buffer = out_buf, .offset = 0, .range = FRAME_SIZE }
    };
    VkWriteDescriptorSet wd[2] = {
        { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = cds, .dstBinding = 0, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &dbi[0] },
        { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = cds, .dstBinding = 1, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &dbi[1] }
    };
    vkUpdateDescriptorSets(dev, 2, wd, 0, NULL);
    VkPushConstantRange pcr = { .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT, .offset = 0, .size = 32 };
    VkPipelineLayout cpl;
    vkc(vkCreatePipelineLayout(dev, &(VkPipelineLayoutCreateInfo){.sType=VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,.setLayoutCount=1,.pSetLayouts=&cdsn,.pushConstantRangeCount=1,.pPushConstantRanges=&pcr}, NULL, &cpl));
    VkPipeline cpipe;
    vkc(vkCreateComputePipelines(dev, VK_NULL_HANDLE, 1,
        &(VkComputePipelineCreateInfo){.sType=VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,.layout=cpl,.stage={.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,.stage=VK_SHADER_STAGE_COMPUTE_BIT,.module=cmod,.pName="main"}},
        NULL, &cpipe));

    VkShaderModule cmod_ovl;
    vkc(vkCreateShaderModule(dev_ovl, &(VkShaderModuleCreateInfo){.sType=VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,.codeSize=spv_sz,.pCode=spv}, NULL, &cmod_ovl));
    VkDescriptorSetLayoutBinding bl_ovl[2] = {
        { .binding = 0, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT },
        { .binding = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT }
    };
    VkDescriptorSetLayout cdsn_ovl;
    vkc(vkCreateDescriptorSetLayout(dev_ovl, &(VkDescriptorSetLayoutCreateInfo){.sType=VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,.bindingCount=2,.pBindings=bl_ovl}, NULL, &cdsn_ovl));
    VkDescriptorPoolSize dps_ovl = { .type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .descriptorCount = 2 };
    VkDescriptorPool cdp_ovl;
    vkc(vkCreateDescriptorPool(dev_ovl, &(VkDescriptorPoolCreateInfo){.sType=VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,.maxSets=1,.poolSizeCount=1,.pPoolSizes=&dps_ovl}, NULL, &cdp_ovl));
    VkDescriptorSet cds_ovl;
    vkc(vkAllocateDescriptorSets(dev_ovl, &(VkDescriptorSetAllocateInfo){.sType=VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,.descriptorPool=cdp_ovl,.descriptorSetCount=1,.pSetLayouts=&cdsn_ovl}, &cds_ovl));
    VkDescriptorBufferInfo dbi_ovl[2] = {
        { .buffer = play_buf_ovl, .offset = 0, .range = PLATE_FLOATS * 4 },
        { .buffer = out_buf_ovl, .offset = 0, .range = FRAME_SIZE }
    };
    VkWriteDescriptorSet wd_ovl[2] = {
        { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = cds_ovl, .dstBinding = 0, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &dbi_ovl[0] },
        { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = cds_ovl, .dstBinding = 1, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &dbi_ovl[1] }
    };
    vkUpdateDescriptorSets(dev_ovl, 2, wd_ovl, 0, NULL);
    VkPushConstantRange pcr_ovl = { .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT, .offset = 0, .size = 32 };
    VkPipelineLayout cpl_ovl;
    vkc(vkCreatePipelineLayout(dev_ovl, &(VkPipelineLayoutCreateInfo){.sType=VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,.setLayoutCount=1,.pSetLayouts=&cdsn_ovl,.pushConstantRangeCount=1,.pPushConstantRanges=&pcr_ovl}, NULL, &cpl_ovl));
    VkPipeline cpipe_ovl;
    vkc(vkCreateComputePipelines(dev_ovl, VK_NULL_HANDLE, 1,
        &(VkComputePipelineCreateInfo){.sType=VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,.layout=cpl_ovl,.stage={.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,.stage=VK_SHADER_STAGE_COMPUTE_BIT,.module=cmod_ovl,.pName="main"}},
        NULL, &cpipe_ovl));

    printf("pipelines OK (both)\n");

    pthread_create(&vlm_t, NULL, vlm_thread, NULL);
    int tlog_fd = open("/tmp/figure8_term.log", O_WRONLY|O_CREAT|O_TRUNC, 0644);
    if (tlog_fd < 0) exit(1);
    dup2(tlog_fd, 1);
        /* Real terminal: tee stdout to a log, spawn xterm on P */
    FILE *term_log = fopen("/tmp/figure8_term.log", "w");
    if (!term_log) exit(1);
    int log_fd = fileno(term_log);
    int orig_stdout = dup(1);
        /* Override printf to tee */
    int orig_fd = dup(1);
    int pipe_fds[2];
    pipe(pipe_fds);
    /* Actually simplest: just freopen to a pty... no. Just use a wrapper. */

    /* When P is pressed, spawn xterm showing live tail */
    int term_spawned = 0;

    VkCommandPool cp;
    vkc(vkCreateCommandPool(dev, &(VkCommandPoolCreateInfo){.sType=VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,.queueFamilyIndex=qf,.flags=VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT}, NULL, &cp));
    VkCommandBuffer cmd;
    vkc(vkAllocateCommandBuffers(dev, &(VkCommandBufferAllocateInfo){.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,.commandPool=cp,.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY,.commandBufferCount=1}, &cmd));
    VkCommandBufferBeginInfo cbbi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };

    VkCommandPool cp_ovl;
    vkc(vkCreateCommandPool(dev_ovl, &(VkCommandPoolCreateInfo){.sType=VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,.queueFamilyIndex=qf_ovl,.flags=VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT}, NULL, &cp_ovl));
    VkCommandBuffer cmd_ovl;
    vkc(vkAllocateCommandBuffers(dev_ovl, &(VkCommandBufferAllocateInfo){.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,.commandPool=cp_ovl,.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY,.commandBufferCount=1}, &cmd_ovl));
    VkCommandBufferBeginInfo cbbi_ovl = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };

    VkFence fence;
    vkc(vkCreateFence(dev, &(VkFenceCreateInfo){.sType=VK_STRUCTURE_TYPE_FENCE_CREATE_INFO,.flags=VK_FENCE_CREATE_SIGNALED_BIT}, NULL, &fence));
    VkFence fence_ovl;
    vkc(vkCreateFence(dev_ovl, &(VkFenceCreateInfo){.sType=VK_STRUCTURE_TYPE_FENCE_CREATE_INFO,.flags=VK_FENCE_CREATE_SIGNALED_BIT}, NULL, &fence_ovl));


    printf("RUNNING. drag=orbit  P=ask  R=reload  ESC=quit\n");
    vlm_trigger = 1;  // pre-load model before main loop

    while (!glfwWindowShouldClose(win)) {
        glfwPollEvents();
        while (vlm_busy) usleep(10000);
        //if (!dragging) cam_az -= 0.05f;
        //cam_el = -1.5f + (float)(fmodf((double)glfwGetTime() * 0.3, 1.0)) * 3.0f;

        /* R-key: reload chord */
//        if (0 && dragging == 98) {
//            dragging = 0;
//            FILE *pf = fopen("plate_data.bin", "rb");
//            if (pf) {
//                fseek(pf, 0, SEEK_END); long sz = ftell(pf); fseek(pf, 0, SEEK_SET);
//                if (sz <= PLATE_FLOATS * 4) {
//                    void *m2;
//                    vkc(vkMapMemory(dev, stage_mem, 0, sz, 0, &m2));
//                    fread(m2, 1, sz, pf);
//                    vkUnmapMemory(dev, stage_mem);
//                    fseek(pf, 0, SEEK_SET);
//                    vkc(vkMapMemory(dev_ovl, stage_mem_ovl, 0, sz, 0, &m2));
//                    fread(m2, 1, sz, pf);
//                    vkUnmapMemory(dev_ovl, stage_mem_ovl);
//                    fclose(pf);
//
//                    vkc(vkWaitForFences(dev, 1, &fence, VK_TRUE, UINT64_MAX));
//                    vkc(vkResetFences(dev, 1, &fence));
//                    vkc(vkResetCommandPool(dev, cp, 0));
//                    vkc(vkBeginCommandBuffer(cmd, &cbbi));
//                    vkCmdCopyBuffer(cmd, stage_buf, play_buf, 1, &(VkBufferCopy){.srcOffset=0,.dstOffset=0,.size=sz});
//                    vkc(vkEndCommandBuffer(cmd));
//                    vkc(vkQueueSubmit(q, 1, &(VkSubmitInfo){.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO,.commandBufferCount=1,.pCommandBuffers=&cmd}, NULL));
//                    vkc(vkQueueWaitIdle(q));
//
//                    vkc(vkWaitForFences(dev_ovl, 1, &fence_ovl, VK_TRUE, UINT64_MAX));
//                    vkc(vkResetFences(dev_ovl, 1, &fence_ovl));
////                   vkc(vkResetCommandPool(dev_ovl, cp_ovl, 0));
////                   vkc(vkBeginCommandBuffer(cmd_ovl, &cbbi_ovl));
////                   vkCmdCopyBuffer(cmd_ovl, stage_buf_ovl, play_buf_ovl, 1, &(VkBufferCopy){.srcOffset=0,.dstOffset=0,.size=sz});
////                   vkc(vkEndCommandBuffer(cmd_ovl));
////                   vkc(vkQueueSubmit(q_ovl, 1, &(VkSubmitInfo){.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO,.commandBufferCount=1,.pCommandBuffers=&cmd_ovl}, NULL));
////                   vkc(vkQueueWaitIdle(q_ovl));
//                    printf("chord reloaded (%ld bytes)\n", sz);
//                } else {
//                    fprintf(stderr, "chord file too large: %ld\n", sz);
//                    fclose(pf);
//                }
//            } else {
//                fprintf(stderr, "R: no chord file\n");
//            }
//        }


        float norm = fmodf(cam_az / (2.0f * PI) + 1.0f, 1.0f);
        if (norm < 0) norm += 1.0f;
        int frame = (int)(norm * 144.0f) % 144;

        if (dragging == 99) {
            dragging = 0;
            if (!term_spawned) {
                pid_t pid = fork();
                if (pid == 0) {
                    execlp("kitty", "kitty",
                        "--title", "figure8-term",
                        "--override", "initial_window_width=160",
                        "--override", "initial_window_height=25",
                        "-e", "tail", "-f", "/tmp/figure8_term.log",
                        (char*)NULL);
                }
                term_spawned = 1;
            }
            p_busy = 1;
            uint32_t left_4b = 0, right_4b = 0;
            FILE *lf = fopen("cycle.txt", "rb");
            if (lf) { fread(&left_4b, 4, 1, lf); fclose(lf); }
            FILE *rf = fopen("right_cycle.txt", "rb");
            if (rf) { fread(&right_4b, 4, 1, rf); fclose(rf); }
            int f_start = (frame - 37 + 144) % 144;
            left_4b_global = left_4b;
            right_4b_global = right_4b;
            vlm_trigger = 1;
            printf("frames %d..%d, model thinking...\n", f_start, (f_start+37)%144);
            fflush(stdout);

            /* Spawn xterm at bottom if not already running */
            if (!term_spawned) {
                pid_t pid = fork();
                if (pid == 0) {
                    execlp("xterm", "xterm",
                        "-geometry", "1920x50+0+1080",
                        "-bg", "black", "-fg", "green",
                        "-e", "tail", "-f", "/tmp/figure8_term.log",
                        (char*)NULL);
                    _exit(1);
                }
                term_spawned = 1;
            }
        }
        int shape_frame = (frame + 73) % 144;
        float fill;
        if (shape_frame <= 72) {
            if (shape_frame < 30)       fill = 1.0f - (shape_frame / 30.0f) * 0.34f;
            else if (shape_frame < 50)  fill = 0.66f - ((shape_frame - 30) / 20.0f) * 0.33f;
            else if (shape_frame < 62)  fill = 0.528f - ((shape_frame - 50) / 12.0f) * 0.25f;
            else                        fill = 0.278f - ((shape_frame - 62) / 10.0f) * 0.278f;
        } else {
            int f2 = shape_frame - 72;
            if (f2 < 10)          fill = (f2 / 10.0f) * 0.278f;
            else if (f2 < 22)     fill = 0.278f + ((f2 - 10) / 12.0f) * 0.25f;
            else if (f2 < 42)     fill = 0.528f + ((f2 - 22) / 20.0f) * 0.33f;
            else                  fill = 0.66f + ((f2 - 42) / 29.0f) * 0.34f;
        }
        float t = (float)shape_frame / 144.0f * PI;
        float analytic = 1.0f - 2.0f * fabsf(sinf(t) * sinf(t * 0.5f) * sinf(t * 0.5f));

        // 4-byte cursor: center = 0x8000, range = ±1.0
        float lx = ((float)(left_4b_global & 0xFFFF) - 32768.0f) / 32768.0f;
        float ly = ((float)((left_4b_global >> 16) & 0xFFFF) - 32768.0f) / 32768.0f;
        float rx = ((float)(right_4b_global & 0xFFFF) - 32768.0f) / 32768.0f;
        float ry = ((float)((right_4b_global >> 16) & 0xFFFF) - 32768.0f) / 32768.0f;

        float cam_az_final = cam_az + lx * 0.5f + rx * 0.25f;
        float cam_el_final = cam_el + ly * 0.3f + ry * 0.15f;

        float pd_drv[8] = { fill, (float)shape_frame, 0.04f, 0.0f, analytic, cam_az_final, cam_el_final, 0.0f };

        vkc(vkResetCommandPool(dev, cp, 0));
        vkc(vkBeginCommandBuffer(cmd, &cbbi));
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, cpipe);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, cpl, 0, 1, &cds, 0, NULL);
        vkCmdPushConstants(cmd, cpl, VK_SHADER_STAGE_COMPUTE_BIT, 0, 32, pd_drv);
        vkCmdDispatch(cmd, W, H, 1);
        vkc(vkEndCommandBuffer(cmd));
        vkc(vkQueueSubmit(q, 1, &(VkSubmitInfo){.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO,.commandBufferCount=1,.pCommandBuffers=&cmd}, fence));
        vkc(vkWaitForFences(dev, 1, &fence, VK_TRUE, UINT64_MAX));
        vkc(vkResetFences(dev, 1, &fence));

//       vkc(vkResetCommandPool(dev_ovl, cp_ovl, 0));
//       vkc(vkBeginCommandBuffer(cmd_ovl, &cbbi_ovl));
//       vkCmdBindPipeline(cmd_ovl, VK_PIPELINE_BIND_POINT_COMPUTE, cpipe_ovl);
//       vkCmdBindDescriptorSets(cmd_ovl, VK_PIPELINE_BIND_POINT_COMPUTE, cpl_ovl, 0, 1, &cds_ovl, 0, NULL);
//       vkCmdPushConstants(cmd_ovl, cpl_ovl, VK_SHADER_STAGE_COMPUTE_BIT, 0, 32, pd_drv);
//       vkCmdDispatch(cmd_ovl, W, H, 1);
//       vkc(vkEndCommandBuffer(cmd_ovl));
//       vkc(vkQueueSubmit(q_ovl, 1, &(VkSubmitInfo){.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO,.commandBufferCount=1,.pCommandBuffers=&cmd_ovl}, fence_ovl));
//       vkc(vkQueueWaitIdle(q_ovl));

        VkDeviceSize ring_off = (VkDeviceSize)(ring_idx % RING_VRAM) * FRAME_SIZE;
        vkc(vkResetCommandPool(dev, cp, 0));
        vkc(vkBeginCommandBuffer(cmd, &cbbi));
        vkCmdCopyBuffer(cmd, out_buf, ring_vram, 1, &(VkBufferCopy){.srcOffset=0,.dstOffset=ring_off,.size=FRAME_SIZE});
        vkc(vkEndCommandBuffer(cmd));
        vkc(vkQueueSubmit(q, 1, &(VkSubmitInfo){.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO,.commandBufferCount=1,.pCommandBuffers=&cmd}, NULL));
        vkc(vkQueueWaitIdle(q));
        ring_idx = (ring_idx + 1) % RING_TOTAL;
        // Readback: out_buf → rb_buf (host-visible) → cpu_ring (240x135 luminance)
        {
            vkc(vkResetCommandPool(dev, cp, 0));
            vkc(vkBeginCommandBuffer(cmd, &cbbi));
            vkCmdCopyBuffer(cmd, out_buf, rb_buf, 1, &(VkBufferCopy){.srcOffset=0,.dstOffset=0,.size=FRAME_SIZE});
            vkc(vkEndCommandBuffer(cmd));
            vkc(vkQueueSubmit(q, 1, &(VkSubmitInfo){.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO,.commandBufferCount=1,.pCommandBuffers=&cmd}, fence));
            vkc(vkWaitForFences(dev, 1, &fence, VK_TRUE, UINT64_MAX));
            vkc(vkResetFences(dev, 1, &fence));

            uint8_t *src;
            vkc(vkMapMemory(dev, rb_mem, 0, FRAME_SIZE, 0, (void**)&src));
            uint8_t *dst = cpu_ring[ring_idx % MIRROR_SLOTS];
            for (int dy = 0; dy < MIRROR_H; dy++) {
                int sy = dy * (H / MIRROR_H);
                for (int dx = 0; dx < MIRROR_W; dx++) {
                    int sx = dx * (W / MIRROR_W);
                    uint8_t *px = src + (sy * W + sx) * 4;
                    dst[dy * MIRROR_W + dx] = (uint8_t)((px[0] + px[1] + px[2]) / 3);
                }
            }
            vkUnmapMemory(dev, rb_mem);
        }

        uint32_t imgIdx;
        VkResult ar = pfnAcquireNextImage(dev, swap, 1000000, VK_NULL_HANDLE, VK_NULL_HANDLE, &imgIdx);
        if (ar != VK_SUCCESS) { usleep(16000); continue; }

        vkc(vkResetCommandPool(dev, cp, 0));
        vkc(vkBeginCommandBuffer(cmd, &cbbi));
        VkBufferImageCopy bic = {
            .bufferOffset = 0, .bufferRowLength = W, .bufferImageHeight = H,
            .imageSubresource = { .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
            .imageOffset = {0,0,0}, .imageExtent = {W, H, 1}
        };
        vkCmdCopyBufferToImage(cmd, out_buf, scImgs[imgIdx], VK_IMAGE_LAYOUT_UNDEFINED, 1, &bic);
        vkc(vkEndCommandBuffer(cmd));
        vkc(vkQueueSubmit(q, 1, &(VkSubmitInfo){.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO,.commandBufferCount=1,.pCommandBuffers=&cmd}, fence));
        vkc(vkWaitForFences(dev, 1, &fence, VK_TRUE, UINT64_MAX));
        vkc(vkResetFences(dev, 1, &fence));

        uint32_t idx = imgIdx;
        VkPresentInfoKHR pi = { .sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR, .swapchainCount = 1, .pSwapchains = &swap, .pImageIndices = &idx };
        vkc(pfnQueuePresent(q, &pi));

    }

    vkc(vkDeviceWaitIdle(dev));
    vkc(vkDeviceWaitIdle(dev_ovl));
    vkDestroyPipeline(dev, cpipe, NULL);
    vkDestroyShaderModule(dev, cmod, NULL);
    vkDestroyPipelineLayout(dev, cpl, NULL);
    vkDestroyDescriptorSetLayout(dev, cdsn, NULL);
    vkDestroyDescriptorPool(dev, cdp, NULL);
    vkDestroyBuffer(dev, play_buf, NULL);
    vkFreeMemory(dev, play_mem, NULL);
    vkDestroyBuffer(dev, out_buf, NULL);
    vkFreeMemory(dev, out_mem, NULL);
    vkDestroyBuffer(dev, stage_buf, NULL);
    vkFreeMemory(dev, stage_mem, NULL);
    vkDestroyBuffer(dev, ring_vram, NULL);
    vkFreeMemory(dev, ring_vram_mem, NULL);
    vkDestroyFence(dev, fence, NULL);
    vkFreeCommandBuffers(dev, cp, 1, &cmd);
    vkDestroyCommandPool(dev, cp, NULL);

    vkDestroyPipeline(dev_ovl, cpipe_ovl, NULL);
    vkDestroyShaderModule(dev_ovl, cmod_ovl, NULL);
    vkDestroyPipelineLayout(dev_ovl, cpl_ovl, NULL);
    vkDestroyDescriptorSetLayout(dev_ovl, cdsn_ovl, NULL);
    vkDestroyDescriptorPool(dev_ovl, cdp_ovl, NULL);
    vkDestroyBuffer(dev_ovl, play_buf_ovl, NULL);
    vkFreeMemory(dev_ovl, play_mem_ovl, NULL);
    vkDestroyBuffer(dev_ovl, out_buf_ovl, NULL);
    vkFreeMemory(dev_ovl, out_mem_ovl, NULL);
    vkDestroyBuffer(dev_ovl, stage_buf_ovl, NULL);
    vkFreeMemory(dev_ovl, stage_mem_ovl, NULL);
    vkDestroyFence(dev_ovl, fence_ovl, NULL);
    vkFreeCommandBuffers(dev_ovl, cp_ovl, 1, &cmd_ovl);
    vkDestroyCommandPool(dev_ovl, cp_ovl, NULL);

    vkDestroySwapchainKHR(dev, swap, NULL);
    vkDestroySurfaceKHR(inst, surf, NULL);
    vkDestroyDevice(dev, NULL);
    vkDestroyDevice(dev_ovl, NULL);
    vkDestroyInstance(inst, NULL);

    glfwDestroyWindow(win);
    glfwTerminate();
    free(spv); free(qfps); free(pds); free(scImgs);
    return 0;
}
