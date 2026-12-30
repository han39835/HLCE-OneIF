#include <vulkan/vulkan.h>
#include <GLFW/glfw3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <sys/stat.h>

#define W 1920
#define H 1080
#define PI 3.14159265358979
#define PLATE_FLOATS 147456
/* CPU-side mirror of the 37-frame VLM window (i8, downsampled to 240x135 to keep it small)*/
#define MIRROR_W 240
#define MIRROR_H 135
#define MIRROR_FRAME (MIRROR_W * MIRROR_H)          /* 32,400 bytes */
#define MIRROR_SLOTS 37
static uint8_t cpu_ring[MIRROR_SLOTS][MIRROR_FRAME];
static volatile int cpu_ring_ready = 0;

typedef VkResult (VKAPI_PTR *PFN_vkCreateSwapchainKHR)(VkDevice, const VkSwapchainCreateInfoKHR*, const VkAllocationCallbacks*, VkSwapchainKHR*);
typedef VkResult (VKAPI_PTR *PFN_vkGetSwapchainImagesKHR)(VkDevice, VkSwapchainKHR, uint32_t*, VkImage*);
typedef VkResult (VKAPI_PTR *PFN_vkAcquireNextImageKHR)(VkDevice, VkSwapchainKHR, uint64_t, VkSemaphore, VkFence, uint32_t*);
typedef VkResult (VKAPI_PTR *PFN_vkQueuePresentKHR)(VkQueue, const VkPresentInfoKHR*);

static void vkc(VkResult r) { if (r != VK_SUCCESS) { fprintf(stderr, "VK error %d at line %d\n", (int)r, __LINE__); exit(1); } }

static float cam_az = 0.0f, cam_el = 0.3f;
static double last_mx, last_my;
static int dragging = 0;
static int p_busy = 0;

static void cb_cursor(GLFWwindow *w, double x, double y) {
    (void)w;
    if (dragging == 1) {
        cam_az -= (float)(x - last_mx) * 0.005f;
        cam_el += (float)(y - last_my) * 0.005f;
        if (cam_el > 1.5f) cam_el = 1.5f;
        if (cam_el < -1.5f) cam_el = -1.5f;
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

int main(void) {
    printf("dino - live compute viewer\n");

    if (!glfwInit()) { fprintf(stderr, "glfwInit failed\n"); return 1; }
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    GLFWwindow *win = glfwCreateWindow(W, H, "dino - live", NULL, NULL);
    if (!win) { fprintf(stderr, "GLFW window failed\n"); return 1; }
    glfwSetCursorPosCallback(win, cb_cursor);
    glfwSetMouseButtonCallback(win, cb_mouse);
    glfwSetKeyCallback(win, cb_key);
    glfwGetCursorPos(win, &last_mx, &last_my);
    glfwSetWindowMonitor(win, glfwGetPrimaryMonitor(), 0, 0, W, H, 0);

    VkApplicationInfo ai = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .pApplicationName = "dino", .applicationVersion = 1, .pEngineName = "dino", .engineVersion = 1, .apiVersion = VK_API_VERSION_1_0 };
    uint32_t extCount = 0;
    const char **reqExts = glfwGetRequiredInstanceExtensions(&extCount);
    VkInstanceCreateInfo ici = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &ai, .enabledExtensionCount = extCount, .ppEnabledExtensionNames = reqExts };
    VkInstance inst;
    vkc(vkCreateInstance(&ici, NULL, &inst));
    printf("instance OK\n");

    VkSurfaceKHR surf;
    vkc(glfwCreateWindowSurface(inst, win, NULL, &surf));
    printf("surface OK\n");

    uint32_t n = 0;
    vkEnumeratePhysicalDevices(inst, &n, NULL);
    VkPhysicalDevice *pds = malloc(n * sizeof(VkPhysicalDevice));
    vkEnumeratePhysicalDevices(inst, &n, pds);
    VkPhysicalDevice pd = pds[0];
    VkPhysicalDeviceProperties prop;
    vkGetPhysicalDeviceProperties(pd, &prop);
    printf("GPU: %s\n", prop.deviceName);
    VkPhysicalDeviceMemoryProperties mp;
    vkGetPhysicalDeviceMemoryProperties(pd, &mp);

    uint32_t qf = 0, qfc = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(pd, &qfc, NULL);
    VkQueueFamilyProperties *qfps = malloc(qfc * sizeof(VkQueueFamilyProperties));
    vkGetPhysicalDeviceQueueFamilyProperties(pd, &qfc, qfps);
    for (uint32_t i = 0; i < qfc; i++)
        if (qfps[i].queueFlags & (VK_QUEUE_COMPUTE_BIT | VK_QUEUE_GRAPHICS_BIT)) { qf = i; break; }

    float pq = 1.0f;
    VkDeviceQueueCreateInfo dqci = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = qf, .queueCount = 1, .pQueuePriorities = &pq };
    const char *exts[] = { VK_KHR_SWAPCHAIN_EXTENSION_NAME };
    VkDeviceCreateInfo dci = { .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1, .pQueueCreateInfos = &dqci, .enabledExtensionCount = 1, .ppEnabledExtensionNames = exts };
    VkDevice dev;
    vkc(vkCreateDevice(pd, &dci, NULL, &dev));
    VkQueue q;
    vkGetDeviceQueue(dev, qf, 0, &q);
    printf("device OK\n");

    PFN_vkCreateSwapchainKHR pfnCreateSwapchain = (PFN_vkCreateSwapchainKHR)vkGetDeviceProcAddr(dev, "vkCreateSwapchainKHR");
    PFN_vkGetSwapchainImagesKHR pfnGetSwapchainImages = (PFN_vkGetSwapchainImagesKHR)vkGetDeviceProcAddr(dev, "vkGetSwapchainImagesKHR");
    PFN_vkAcquireNextImageKHR pfnAcquireNextImage = (PFN_vkAcquireNextImageKHR)vkGetDeviceProcAddr(dev, "vkAcquireNextImageKHR");
    PFN_vkQueuePresentKHR pfnQueuePresent = (PFN_vkQueuePresentKHR)vkGetDeviceProcAddr(dev, "vkQueuePresentKHR");
    if (!pfnCreateSwapchain || !pfnGetSwapchainImages || !pfnAcquireNextImage || !pfnQueuePresent) {
        fprintf(stderr, "MISSING swapchain function\n"); return 1;
    }

    VkSurfaceFormatKHR sf = { .format = VK_FORMAT_B8G8R8A8_UNORM, .colorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR };
    VkSwapchainCreateInfoKHR scic = { .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR, .surface = surf, .minImageCount = 2, .imageFormat = sf.format, .imageColorSpace = sf.colorSpace, .imageExtent = {W, H}, .imageArrayLayers = 1, .imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, .imageSharingMode = VK_SHARING_MODE_EXCLUSIVE, .preTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR, .compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR, .presentMode = VK_PRESENT_MODE_FIFO_RELAXED_KHR, .clipped = VK_TRUE };
    VkSwapchainKHR swap;
    vkc(pfnCreateSwapchain(dev, &scic, NULL, &swap));
    uint32_t scN = 0;
    pfnGetSwapchainImages(dev, swap, &scN, NULL);
    VkImage *scImgs = malloc(scN * sizeof(VkImage));
    pfnGetSwapchainImages(dev, swap, &scN, scImgs);
    printf("swapchain OK (%u images)\n", scN);

    /* --- play_buf (device-local) --- */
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

    /* --- out_buf (device-local, GPU writes render here) --- */
    VkBuffer out_buf; VkDeviceMemory out_mem;
    {
        VkBufferCreateInfo bc = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = (VkDeviceSize)W * H * 4, .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, .sharingMode = VK_SHARING_MODE_EXCLUSIVE };
        vkc(vkCreateBuffer(dev, &bc, NULL, &out_buf));
        VkMemoryRequirements mr;
        vkGetBufferMemoryRequirements(dev, out_buf, &mr);
        VkMemoryAllocateInfo ma = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size };
        for (uint32_t i = 0; i < mp.memoryTypeCount; i++)
            if ((mr.memoryTypeBits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) { ma.memoryTypeIndex = i; break; }
        vkc(vkAllocateMemory(dev, &ma, NULL, &out_mem));
        vkc(vkBindBufferMemory(dev, out_buf, out_mem, 0));
    }

    /* --- rb_buf (host-visible, CPU reads flipbook frames) --- */
    VkBuffer rb_buf; VkDeviceMemory rb_mem;
    {
        VkBufferCreateInfo bc = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = (VkDeviceSize)W * H * 4, .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT, .sharingMode = VK_SHARING_MODE_EXCLUSIVE };
        vkc(vkCreateBuffer(dev, &bc, NULL, &rb_buf));
        VkMemoryRequirements mr;
        vkGetBufferMemoryRequirements(dev, rb_buf, &mr);
        VkMemoryAllocateInfo ma = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size };
        for (uint32_t i = 0; i < mp.memoryTypeCount; i++)
            if ((mr.memoryTypeBits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT))) { ma.memoryTypeIndex = i; break; }
        vkc(vkAllocateMemory(dev, &ma, NULL, &rb_mem));
        vkc(vkBindBufferMemory(dev, rb_buf, rb_mem, 0));
    }

    /* --- stage_buf (host-visible, for plate upload + R-key reload) --- */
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

    /* --- Initial plate upload --- */
    {
        FILE *f = fopen("plate_data.bin", "rb");
        if (!f) { fprintf(stderr, "MISSING: plate_data.bin (chord)\n"); return 1; }
        fseek(f, 0, SEEK_END);
        long fsize = ftell(f);
        fseek(f, 0, SEEK_SET);
        printf("plate_data.bin: %ld bytes\n", fsize);

        void *m;
        vkc(vkMapMemory(dev, stage_mem, 0, fsize, 0, &m));
        fread(m, 1, fsize, f);
        vkUnmapMemory(dev, stage_mem);
        fclose(f);

        VkCommandPool cp0;
        vkc(vkCreateCommandPool(dev, &(VkCommandPoolCreateInfo){.sType=VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,.queueFamilyIndex=qf}, NULL, &cp0));
        VkCommandBuffer c0;
        vkc(vkAllocateCommandBuffers(dev, &(VkCommandBufferAllocateInfo){.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,.commandPool=cp0,.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY,.commandBufferCount=1}, &c0));
        vkc(vkBeginCommandBuffer(c0, &(VkCommandBufferBeginInfo){.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT}));
        VkBufferCopy rc = { .srcOffset=0, .dstOffset=0, .size=fsize };
        vkCmdCopyBuffer(c0, stage_buf, play_buf, 1, &rc);
        vkc(vkEndCommandBuffer(c0));
        vkc(vkQueueSubmit(q, 1, &(VkSubmitInfo){.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO,.commandBufferCount=1,.pCommandBuffers=&c0}, NULL));
        vkc(vkQueueWaitIdle(q));
        vkFreeCommandBuffers(dev, cp0, 1, &c0);
        vkDestroyCommandPool(dev, cp0, NULL);
    }
    printf("chord uploaded\n");
    FILE *lf4 = fopen("cycle.txt", "rb");
    if (lf4) {
        uint32_t l4b;
        fread(&l4b, 4, 1, lf4); fclose(lf4);
        cam_az = (float)(l4b & 0xFFFF) / 65535.0f * 6.28318f;
        cam_el = (float)((l4b >> 16) & 0xFFFF) / 65535.0f * 3.0f - 1.5f;
        printf("4byte camera: 0x%08x az=%.2f el=%.2f\n", l4b, cam_az, cam_el);
    }
    FILE *lf = fopen("cycle.txt", "rb");
    if (lf) {
        uint32_t l4b;
        fread(&l4b, 4, 1, lf); fclose(lf);
        cam_az = (float)(l4b & 0xFFFF) / 65535.0f * 6.28318f;
        cam_el = (float)((l4b >> 16) & 0xFFFF) / 65535.0f * 3.0f - 1.5f;
        printf("4byte camera: 0x%08x → az=%.2f el=%.2f\n", l4b, cam_az, cam_el);
    }

    /* --- Shader + pipeline --- */
    size_t spv_sz;
    uint32_t *spv = load_spv("funnel/wave_funnel.comp.spv", &spv_sz);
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
        { .buffer = out_buf, .offset = 0, .range = (VkDeviceSize)W * H * 4 }
    };
    VkWriteDescriptorSet wd[2] = {
        { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = cds, .dstBinding = 0, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &dbi[0] },
        { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = cds, .dstBinding = 1, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &dbi[1] }
    };
    vkUpdateDescriptorSets(dev, 2, wd, 0, NULL);

    VkPushConstantRange pcr = { .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT, .offset = 0, .size = 28 };
    VkPipelineLayout cpl;
    vkc(vkCreatePipelineLayout(dev, &(VkPipelineLayoutCreateInfo){.sType=VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,.setLayoutCount=1,.pSetLayouts=&cdsn,.pushConstantRangeCount=1,.pPushConstantRanges=&pcr}, NULL, &cpl));

    VkPipeline cpipe;
    vkc(vkCreateComputePipelines(dev, VK_NULL_HANDLE, 1,
        &(VkComputePipelineCreateInfo){.sType=VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,.layout=cpl,.stage={.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,.stage=VK_SHADER_STAGE_COMPUTE_BIT,.module=cmod,.pName="main"}},
        NULL, &cpipe));
    printf("compute pipeline OK\n");

    VkCommandPool cp;
    vkc(vkCreateCommandPool(dev, &(VkCommandPoolCreateInfo){.sType=VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,.queueFamilyIndex=qf,.flags=VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT}, NULL, &cp));
    VkCommandBuffer cmd;
    vkc(vkAllocateCommandBuffers(dev, &(VkCommandBufferAllocateInfo){.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,.commandPool=cp,.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY,.commandBufferCount=1}, &cmd));
    VkCommandBufferBeginInfo cbbi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };

    VkFence fence;
    vkc(vkCreateFence(dev, &(VkFenceCreateInfo){.sType=VK_STRUCTURE_TYPE_FENCE_CREATE_INFO,.flags=VK_FENCE_CREATE_SIGNALED_BIT}, NULL, &fence));
    VkSemaphore sem_acq, sem_done;
    vkc(vkCreateSemaphore(dev, &(VkSemaphoreCreateInfo){.sType=VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO}, NULL, &sem_acq));
    vkc(vkCreateSemaphore(dev, &(VkSemaphoreCreateInfo){.sType=VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO}, NULL, &sem_done));

    printf("RUNNING. drag=orbit  P=ask  R=reload plate  ESC=quit\n");

    while (!glfwWindowShouldClose(win)) {
        glfwPollEvents();

        /* --- R key: hot-reload plate_data.bin --- */
        if (dragging == 98) {
            dragging = 0;
            FILE *pf = fopen("plate_data.bin", "rb");
            if (pf) {
                fseek(pf, 0, SEEK_END); long sz = ftell(pf); fseek(pf, 0, SEEK_SET);
                if (sz <= PLATE_FLOATS * 4) {
                    void *m;
                    vkc(vkMapMemory(dev, stage_mem, 0, sz, 0, &m));
                    fread(m, 1, sz, pf);
                    vkUnmapMemory(dev, stage_mem);
                    fclose(pf);

                    vkc(vkWaitForFences(dev, 1, &fence, VK_TRUE, UINT64_MAX));
                    vkc(vkResetFences(dev, 1, &fence));
                    vkc(vkResetCommandPool(dev, cp, 0));
                    vkc(vkBeginCommandBuffer(cmd, &cbbi));
                    VkBufferCopy rc = { .srcOffset=0, .dstOffset=0, .size=sz };
                    vkCmdCopyBuffer(cmd, stage_buf, play_buf, 1, &rc);
                    vkc(vkEndCommandBuffer(cmd));
                    vkc(vkQueueSubmit(q, 1, &(VkSubmitInfo){.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO,.commandBufferCount=1,.pCommandBuffers=&cmd}, NULL));
                    vkc(vkQueueWaitIdle(q));
                    printf("chord reloaded (%ld bytes)\n", sz);
                } else {
                    fprintf(stderr, "chord file too large: %ld\n", sz);
                    fclose(pf);
                }
            } else {
                fprintf(stderr, "R: no chord file\n");
            }
        }

        vkc(vkWaitForFences(dev, 1, &fence, VK_TRUE, UINT64_MAX));
        vkc(vkResetFences(dev, 1, &fence));

        uint32_t imgIdx;
        vkc(pfnAcquireNextImage(dev, swap, UINT64_MAX, sem_acq, VK_NULL_HANDLE, &imgIdx));

        float norm = fmodf(cam_az / (2.0f * PI) + 1.0f, 1.0f);
        if (norm < 0) norm += 1.0f;
        int frame = (int)(norm * 144.0f) % 144;

        /* --- P key: flipbook + ask LLM --- */
        if (dragging == 99) {
            dragging = 0;
            p_busy = 1;

            uint32_t left_4b = 0, right_4b = 0;
            FILE *lf = fopen("cycle.txt", "rb");
            if (lf) { fread(&left_4b, 4, 1, lf); fclose(lf); }
            FILE *rf = fopen("right_cycle.txt", "rb");
            if (rf) { fread(&right_4b, 4, 1, rf); fclose(rf); }

            int f_start = (frame - 37 + 144) % 144;

            system("rm -rf /tmp/dino_frames && mkdir -p /tmp/dino_frames");

            FILE *waitf = fopen("/tmp/dino_wait.sh", "w");
            if (waitf) {
                fprintf(waitf, "#!/bin/sh\n");
                fprintf(waitf, "echo '=== P PRESSED ==='\n");
                fprintf(waitf, "echo 'rendering 38-frame flipbook...'\n");
                fprintf(waitf, "echo 'left:  0x%08x'\n", left_4b);
                fprintf(waitf, "echo 'right: 0x%08x'\n", right_4b);
                fprintf(waitf, "echo 'wait ~10s...'\n");
                fprintf(waitf, "sleep 12\n");
                fprintf(waitf, "echo 'done'\n");
                fclose(waitf);
                chmod("/tmp/dino_wait.sh", 0755);
            }
            system("kitty --title dino-wait sh /tmp/dino_wait.sh &");

            for (int fi = 0; fi < 38; fi++) {
                glfwPollEvents();
                int f = (f_start + fi) % 144;
                float ffill;
                if (f <= 72) {
                    if (f < 30)       ffill = 1.0f - (f / 30.0f) * 0.34f;
                    else if (f < 50)  ffill = 0.66f - ((f - 30) / 20.0f) * 0.33f;
                    else if (f < 62)  ffill = 0.528f - ((f - 50) / 12.0f) * 0.25f;
                    else              ffill = 0.278f - ((f - 62) / 10.0f) * 0.278f;
                } else {
                    int f2 = f - 72;
                    if (f2 < 10)          ffill = (f2 / 10.0f) * 0.278f;
                    else if (f2 < 22)     ffill = 0.278f + ((f2 - 10) / 12.0f) * 0.25f;
                    else if (f2 < 42)     ffill = 0.528f + ((f2 - 22) / 20.0f) * 0.33f;
                    else                  ffill = 0.66f + ((f2 - 42) / 29.0f) * 0.34f;
                }
                float ft = (float)f / 144.0f * PI;
                float fanalytic = 1.0f - 2.0f * fabsf(sinf(ft) * sinf(ft * 0.5f) * sinf(ft * 0.5f));

                vkc(vkResetCommandPool(dev, cp, 0));
                vkc(vkBeginCommandBuffer(cmd, &cbbi));
                vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, cpipe);
                vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, cpl, 0, 1, &cds, 0, NULL);
                float fpush[7] = { ffill, (float)f, 0.04f, 0.0f, fanalytic, cam_az, cam_el };
                vkCmdPushConstants(cmd, cpl, VK_SHADER_STAGE_COMPUTE_BIT, 0, 28, fpush);
                vkCmdDispatch(cmd, W, H, 1);
                VkBufferCopy fbc = { .srcOffset=0, .dstOffset=0, .size=(VkDeviceSize)W*H*4 };
                vkCmdCopyBuffer(cmd, out_buf, rb_buf, 1, &fbc);
                vkc(vkEndCommandBuffer(cmd));
                vkc(vkQueueSubmit(q, 1, &(VkSubmitInfo){.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO,.commandBufferCount=1,.pCommandBuffers=&cmd}, NULL));
                vkc(vkQueueWaitIdle(q));

                void *m;
                vkc(vkMapMemory(dev, rb_mem, 0, (VkDeviceSize)W*H*4, 0, &m));
                char path[256];
                snprintf(path, sizeof(path), "/tmp/dino_frames/f%03d.ppm", fi);
                FILE *pf2 = fopen(path, "wb");
                fprintf(pf2, "P6\n%d %d\n255\n", W, H);
                for (int px = 0; px < W*H; px++) {
                    fputc(((uint8_t*)m)[px*4+2], pf2);
                    fputc(((uint8_t*)m)[px*4+1], pf2);
                    fputc(((uint8_t*)m)[px*4+0], pf2);
                }
                fclose(pf2);
                vkUnmapMemory(dev, rb_mem);
            }

            system("ffmpeg -y -framerate 19 -i /tmp/dino_frames/f%03d.ppm -c:v libx264 -pix_fmt yuv420p /tmp/dino_clip.mp4 2>/dev/null");

            FILE *sf = fopen("/tmp/dino_ask.sh", "w");
            if (sf) {
                fprintf(sf, "#!/bin/sh\n");
                fprintf(sf, "echo \"=== dino flipbook ===\"\n");
                fprintf(sf, "echo \"LEFT:  0x%08x\"\n", left_4b);
                fprintf(sf, "echo \"RIGHT: 0x%08x\"\n", right_4b);
                fprintf(sf, "echo \"frames: %d..%d\"\n", f_start, (f_start+37)%144);
                fprintf(sf, "echo \"clip: /tmp/dino_clip.mp4 (2s @ 19fps)\"\n");
                fprintf(sf, "echo \"\"\n");
                fprintf(sf, "printf \"ask> \"; read q\n");
                fprintf(sf, "if [ -n \"$q\" ]; then\n");
                fprintf(sf, "  echo \"\"\n");
                fprintf(sf, "  %s -m %s --mmproj %s --video /tmp/dino_clip.mp4 -p \"left=0x%08x right=0x%08x. 38-frame flipbook. %%s\" -t 2 -ngl 0 2>/dev/null\n",
                    LLM_BIN, MODEL, MMProj, left_4b, right_4b);
                fprintf(sf, "fi\n");
                fprintf(sf, "echo \"\"\n");
                fprintf(sf, "echo \"[enter to close]\"\n");
                fprintf(sf, "read _\n");
                fclose(sf);
                chmod("/tmp/dino_ask.sh", 0755);
            }
            system("kitty --title dino-ask sh /tmp/dino_ask.sh &");
            p_busy = 0;
            }

        /* --- Normal render --- */
        int shape_frame = (frame + 73) % 144;
        float fill;
        if (shape_frame <= 72) {
            if (shape_frame < 30)       fill = 1.0f - (shape_frame / 30.0f) * 0.34f;
            else if (shape_frame < 50)  fill = 0.66f - ((shape_frame - 30) / 20.0f) * 0.33f;
            else if (shape_frame < 62)  fill = 0.528f - ((shape_frame - 50) / 12.0f) * 0.25f;
            else                  fill = 0.278f - ((shape_frame - 62) / 10.0f) * 0.278f;
        } else {
            int f2 = shape_frame - 72;
            if (f2 < 10)          fill = (f2 / 10.0f) * 0.278f;
            else if (f2 < 22)     fill = 0.278f + ((f2 - 10) / 12.0f) * 0.25f;
            else if (f2 < 42)     fill = 0.528f + ((f2 - 22) / 20.0f) * 0.33f;
            else                  fill = 0.66f + ((f2 - 42) / 29.0f) * 0.34f;
        }
        float t = (float)shape_frame / 144.0f * PI;
        float analytic = 1.0f - 2.0f * fabsf(sinf(t) * sinf(t * 0.5f) * sinf(t * 0.5f));

        vkc(vkResetCommandPool(dev, cp, 0));
        vkc(vkBeginCommandBuffer(cmd, &cbbi));

        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, cpipe);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, cpl, 0, 1, &cds, 0, NULL);
        float push_data[7] = { fill, (float)shape_frame, 0.04f, 0.0f, analytic, cam_az, cam_el };
        vkCmdPushConstants(cmd, cpl, VK_SHADER_STAGE_COMPUTE_BIT, 0, 28, push_data);
        vkCmdDispatch(cmd, W, H, 1);

        VkBufferImageCopy bic;
        bic.bufferOffset = 0;
        bic.bufferRowLength = W;
        bic.bufferImageHeight = 1;
        bic.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        bic.imageSubresource.mipLevel = 0;
        bic.imageSubresource.baseArrayLayer = 0;
        bic.imageSubresource.layerCount = 1;
        bic.imageOffset.x = 0; bic.imageOffset.y = 0; bic.imageOffset.z = 0;
        bic.imageExtent.width = W; bic.imageExtent.height = H; bic.imageExtent.depth = 1;
        vkCmdCopyBufferToImage(cmd, out_buf, scImgs[imgIdx], VK_IMAGE_LAYOUT_UNDEFINED, 1, &bic);

        vkc(vkEndCommandBuffer(cmd));

        VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .waitSemaphoreCount = 1, .pWaitSemaphores = &sem_acq, .pWaitDstStageMask = &waitStage, .commandBufferCount = 1, .pCommandBuffers = &cmd, .signalSemaphoreCount = 1, .pSignalSemaphores = &sem_done };
        vkc(vkQueueSubmit(q, 1, &si, fence));

        VkPresentInfoKHR pi = { .sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR, .waitSemaphoreCount = 1, .pWaitSemaphores = &sem_done, .swapchainCount = 1, .pSwapchains = &swap, .pImageIndices = &imgIdx };
        vkc(pfnQueuePresent(q, &pi));
    }

    /* --- Cleanup --- */
    vkc(vkDeviceWaitIdle(dev));
    vkDestroyPipeline(dev, cpipe, NULL);
    vkDestroyShaderModule(dev, cmod, NULL);
    vkDestroyPipelineLayout(dev, cpl, NULL);
    vkDestroyDescriptorSetLayout(dev, cdsn, NULL);
    vkDestroyDescriptorPool(dev, cdp, NULL);
    vkDestroyBuffer(dev, play_buf, NULL);
    vkFreeMemory(dev, play_mem, NULL);
    vkDestroyBuffer(dev, out_buf, NULL);
    vkFreeMemory(dev, out_mem, NULL);
    vkDestroyBuffer(dev, rb_buf, NULL);
    vkFreeMemory(dev, rb_mem, NULL);
    vkDestroyBuffer(dev, stage_buf, NULL);
    vkFreeMemory(dev, stage_mem, NULL);
    vkDestroySemaphore(dev, sem_acq, NULL);
    vkDestroySemaphore(dev, sem_done, NULL);
    vkDestroyFence(dev, fence, NULL);
    vkFreeCommandBuffers(dev, cp, 1, &cmd);
    vkDestroyCommandPool(dev, cp, NULL);
    vkDestroySwapchainKHR(dev, swap, NULL);
    vkDestroySurfaceKHR(inst, surf, NULL);
    vkDestroyDevice(dev, NULL);
    vkDestroyInstance(inst, NULL);
    glfwDestroyWindow(win);
    glfwTerminate();
    free(spv); free(qfps); free(pds); free(scImgs);
    return 0;
}
