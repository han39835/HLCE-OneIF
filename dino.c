#include <vulkan/vulkan.h>
#include <GLFW/glfw3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define W 1920
#define H 1080
#define PLANES 144
#define PI 3.14159265358979

static void vkc(VkResult r) { if (r != VK_SUCCESS) { fprintf(stderr, "VK error %d\n", (int)r); exit(1); } }

static float cam_az = 0.0f, cam_el = 0.3f, cam_dist = 80.0f;
static double last_mx, last_my;
static int dragging = 0;

static void cb_cursor(GLFWwindow *w, double x, double y) {
    (void)w;
    if (dragging) {
        cam_az -= (float)(x - last_mx) * 0.005f;
        cam_el += (float)(y - last_my) * 0.005f;
        if (cam_el > 1.5f) cam_el = 1.5f;
        if (cam_el < -1.5f) cam_el = -1.5f;
    }
    last_mx = x; last_my = y;
}
static void cb_mouse(GLFWwindow *w, int b, int a, int m) {
    (void)w; (void)b; (void)m;
    dragging = (a == GLFW_PRESS);
}
static void cb_scroll(GLFWwindow *w, double x, double y) {
    (void)w; (void)x;
    cam_dist *= (1.0f - (float)y * 0.1f);
    if (cam_dist < 5) cam_dist = 5;
    if (cam_dist > 500) cam_dist = 500;
}
static void cb_key(GLFWwindow *w, int key, int sc, int action, int mods) {
    (void)w; (void)sc; (void)mods;
    if (action == GLFW_PRESS && key == GLFW_KEY_ESCAPE)
        glfwSetWindowShouldClose(w, 1);
}

static void load_ppm(const char *path, unsigned char *rgb) {
    FILE *f = fopen(path, "rb");
    if (!f) { fprintf(stderr, "MISSING: %s\n", path); exit(1); }
    char magic[3];
    if (fscanf(f, "%2s", magic) != 1 || strcmp(magic, "P6") != 0) { fprintf(stderr, "not P6: %s\n", path); fclose(f); exit(1); }
    int w, h, maxv;
    if (fscanf(f, "%d %d %d", &w, &h, &maxv) != 3) { fclose(f); exit(1); }
    fgetc(f);
    if (w != W || h != H) { fprintf(stderr, "wrong size %dx%d: %s\n", w, h, path); fclose(f); exit(1); }
    if (fread(rgb, 1, (size_t)w * h * 3, f) != (size_t)w * h * 3) { fprintf(stderr, "short read: %s\n", path); fclose(f); exit(1); }
    fclose(f);
}

static uint32_t *load_spv(const char *path, size_t *out_size) {
    FILE *f = fopen(path, "rb");
    if (!f) { fprintf(stderr, "MISSING: %s\n", path); exit(1); }
    fseek(f, 0, SEEK_END); *out_size = ftell(f); fseek(f, 0, SEEK_SET);
    uint32_t *data = malloc(*out_size);
    if (fread(data, 1, *out_size, f) != *out_size) { fclose(f); exit(1); }
    fclose(f); return data;
}

int main(int argc, char **argv) {
    if (argc > 1 && strcmp(argv[1], "--help") == 0) {
        printf("dino - 144-plane viewer\n  drag: orbit | scroll: zoom | ESC: quit\n");
        return 0;
    }

    printf("loading %d planes (%dMB)...\n", PLANES, PLANES * W * H * 3 / 1048576);
    unsigned char *ppm_data = malloc((size_t)PLANES * W * H * 3);
    for (int i = 0; i < PLANES; i++) {
        char path[64];
        snprintf(path, sizeof(path), "wave_%04d.ppm", i);
        load_ppm(path, ppm_data + (size_t)i * W * H * 3);
    }
    printf("loaded OK\n");

    if (!glfwInit()) { fprintf(stderr, "glfwInit failed\n"); return 1; }
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_RESIZABLE, GLFW_FALSE);
    GLFWwindow *win = glfwCreateWindow(W, H, "dino - 144 planes", NULL, NULL);
    if (!win) { fprintf(stderr, "GLFW window failed\n"); return 1; }
    glfwSetCursorPosCallback(win, cb_cursor);
    glfwSetMouseButtonCallback(win, cb_mouse);
    glfwSetScrollCallback(win, cb_scroll);
    glfwSetKeyCallback(win, cb_key);
    glfwGetCursorPos(win, &last_mx, &last_my);

    VkApplicationInfo ai = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .pApplicationName = "dino", .applicationVersion = 1, .pEngineName = "dino", .engineVersion = 1, .apiVersion = VK_MAKE_VERSION(1, 2, 0) };
    VkInstanceCreateInfo ici = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &ai };
    VkInstance inst;
    vkc(vkCreateInstance(&ici, NULL, &inst));

    VkSurfaceKHR surf;
    vkc(glfwCreateWindowSurface(inst, win, NULL, &surf));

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
    for (uint32_t i = 0; i < qfc; i++) { if (qfps[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) { qf = i; break; } }

    VkPhysicalDeviceFeatures feats;
    vkGetPhysicalDeviceFeatures(pd, &feats);
    float pq = 1.0f;
    VkDeviceQueueCreateInfo dqci = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = qf, .queueCount = 1, .pQueuePriorities = &pq };
    const char *exts[] = { VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_SWAPCHAIN_EXTENSION_NAME };
    VkDeviceCreateInfo dci = { .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1, .pQueueCreateInfos = &dqci, .enabledExtensionCount = 2, .ppEnabledExtensionNames = exts, .pEnabledFeatures = &feats };
    VkDevice dev;
    vkc(vkCreateDevice(pd, &dci, NULL, &dev));
    VkQueue q;
    vkGetDeviceQueue(dev, qf, 0, &q);

    uint32_t sn = 1;
    VkSurfaceFormatKHR sf;
    vkGetSurfaceFormatsKHR(inst, surf, &sn, &sf);
    VkSwapchainCreateInfoKHR scic = {
        .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
        .surface = surf, .minImageCount = 2,
        .imageFormat = sf.format, .imageColorSpace = sf.colorSpace,
        .imageExtent = {W, H}, .imageArrayLayers = 1,
        .imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
        .imageSharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .preTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR,
        .compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
        .presentMode = VK_PRESENT_MODE_MAILBOX_KHR,
        .clipped = VK_TRUE
    };
    VkSwapchainKHR swap;
    vkc(vkCreateSwapchainKHR(dev, &scic, NULL, &swap));
    uint32_t scN = 0;
    vkGetSwapchainImagesKHR(dev, swap, &scN, NULL);
    VkImage *scImgs = malloc(scN * sizeof(VkImage));
    vkGetSwapchainImagesKHR(dev, swap, &scN, scImgs);
    VkImageView *scViews = malloc(scN * sizeof(VkImageView));
    for (uint32_t i = 0; i < scN; i++) {
        VkImageViewCreateInfo ivci = { .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = scImgs[i], .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = sf.format, .components = {VK_COMPONENT_SWIZZLE_R, VK_COMPONENT_SWIZZLE_G, VK_COMPONENT_SWIZZLE_B, VK_COMPONENT_SWIZZLE_A}, .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1} };
        vkc(vkCreateImageView(dev, &ivci, NULL, &scViews[i]));
    }

    VkImageCreateInfo ici2 = { .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = VK_FORMAT_R8G8B8A8_UNORM, .extent = {W, H, 1}, .mipLevels = 1, .arrayLayers = PLANES, .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL, .usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, .sharingMode = VK_SHARING_MODE_EXCLUSIVE };
    VkImage tex;
    vkc(vkCreateImage(dev, &ici2, NULL, &tex));
    VkMemoryRequirements memreq;
    vkGetImageMemoryRequirements(dev, tex, &memreq);
    VkMemoryAllocateInfo mai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = memreq.size };
    for (uint32_t i = 0; i < mp.memoryTypeCount; i++)
        if ((memreq.memoryTypeBits & (1u << i)) && mp.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) { mai.memoryTypeIndex = i; break; }
    VkDeviceMemory tmem;
    vkc(vkAllocateMemory(dev, &mai, NULL, &tmem));
    vkc(vkBindImageMemory(dev, tex, tmem, 0));

    VkBufferCreateInfo bcic = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = (VkDeviceSize)PLANES*W*H*4, .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT, .sharingMode = VK_SHARING_MODE_EXCLUSIVE };
    VkBuffer sbuf;
    vkc(vkCreateBuffer(dev, &bcic, NULL, &sbuf));
    vkGetBufferMemoryRequirements(dev, sbuf, &memreq);
    mai.allocationSize = memreq.size;
    for (uint32_t i = 0; i < mp.memoryTypeCount; i++)
        if ((memreq.memoryTypeBits & (1u << i)) && mp.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) { mai.memoryTypeIndex = i; break; }
    VkDeviceMemory sbufmem;
    vkc(vkAllocateMemory(dev, &mai, NULL, &sbufmem));
    vkc(vkBindBufferMemory(dev, sbuf, sbufmem, 0));
    void *mapped;
    vkc(vkMapMemory(dev, sbufmem, 0, (VkDeviceSize)PLANES*W*H*4, 0, &mapped));
    for (int p = 0; p < PLANES; p++)
        for (int i = 0; i < W*H; i++) {
            ((uint8_t*)mapped)[((size_t)p*W*H+i)*4+0] = ppm_data[((size_t)p*W*H+i)*3+0];
            ((uint8_t*)mapped)[((size_t)p*W*H+i)*4+1] = ppm_data[((size_t)p*W*H+i)*3+1];
            ((uint8_t*)mapped)[((size_t)p*W*H+i)*4+2] = ppm_data[((size_t)p*W*H+i)*3+2];
            ((uint8_t*)mapped)[((size_t)p*W*H+i)*4+3] = 255;
        }
    vkUnmapMemory(dev, sbufmem);

    VkCommandPoolCreateInfo cpci = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .queueFamilyIndex = qf };
    VkCommandPool cp;
    vkc(vkCreateCommandPool(dev, &cpci, NULL, &cp));
    VkCommandBufferAllocateInfo cbai = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = cp, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1 };
    VkCommandBuffer cmd;
    vkc(vkAllocateCommandBuffers(dev, &cbai, &cmd));

    VkCommandBufferBeginInfo cbbi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
    vkc(vkBeginCommandBuffer(cmd, &cbbi));
    VkBufferImageCopy bic[PLANES];
    for (int i = 0; i < PLANES; i++) {
        bic[i].bufferOffset = (VkDeviceSize)i * W * H * 4;
        bic[i].bufferRowLength = W;
        bic[i].bufferImageHeight = 1;
        bic[i].imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        bic[i].imageSubresource.mipLevel = 0;
        bic[i].imageSubresource.arrayLayer = i;
        bic[i].imageSubresource.layerCount = 1;
        bic[i].imageOffset.x = 0;
        bic[i].imageOffset.y = 0;
        bic[i].imageOffset.z = 0;
        bic[i].imageExtent.width = W;
        bic[i].imageExtent.height = H;
        bic[i].imageExtent.depth = 1;
    }
    vkc(vkCmdCopyBufferToImage(cmd, sbuf, tex, VK_IMAGE_LAYOUT_UNDEFINED, PLANES, bic));
    vkc(vkEndCommandBuffer(cmd));
    {
        VkSubmitInfo s = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cmd };
        vkc(vkQueueSubmit(q, 1, &s, NULL));
        vkc(vkQueueWaitIdle(q));
    }
    vkDestroyBuffer(dev, sbuf, NULL);
    vkFreeMemory(dev, sbufmem, NULL);
    free(ppm_data);

    VkImageView tview;
    vkc(vkCreateImageView(dev, &(VkImageViewCreateInfo){
        .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = tex,
        .viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY, .format = VK_FORMAT_R8G8B8A8_UNORM,
        .components = {VK_COMPONENT_SWIZZLE_R, VK_COMPONENT_SWIZZLE_G, VK_COMPONENT_SWIZZLE_B, VK_COMPONENT_SWIZZLE_A},
        .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, PLANES} }, NULL, &tview));

    VkSampler sampler;
    vkc(vkCreateSampler(dev, &(VkSamplerCreateInfo){
        .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
        .magFilter = VK_FILTER_NEAREST, .minFilter = VK_FILTER_NEAREST,
        .mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST,
        .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .maxAnisotropy = 1.0f, .compareOp = VK_COMPARE_OP_ALWAYS,
        .minLod = 0, .maxLod = 0, .borderColor = VK_BORDER_COLOR_INT_OPAQUE_BLACK
    }, NULL, &sampler));

    VkDescriptorSetLayout dsl;
    {
        VkDescriptorSetLayoutBinding bl[1] = {
            { .binding = 0, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT }
        };
        vkc(vkCreateDescriptorSetLayout(dev, &(VkDescriptorSetLayoutCreateInfo){ .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 1, .pBindings = bl }, NULL, &dsl));
    }
    VkDescriptorPool dp;
    {
        VkDescriptorPoolSize ps[1] = { { .type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .descriptorCount = 1 } };
        vkc(vkCreateDescriptorPool(dev, &(VkDescriptorPoolCreateInfo){ .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = 1, .poolSizeCount = 1, .pPoolSizes = ps }, NULL, &dp));
    }
    VkDescriptorSet dset;
    vkc(vkAllocateDescriptorSets(dev, &(VkDescriptorSetAllocateInfo){ .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = dp, .descriptorSetCount = 1, .pSetLayouts = &dsl }, &dset));
    {
        VkDescriptorImageInfo dii = { .sampler = sampler, .imageView = tview, .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
        VkWriteDescriptorSet wd[1] = {
            { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = dset, .dstBinding = 0, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &dii }
        };
        vkc(vkUpdateDescriptorSets(dev, 1, wd, 0, NULL));
    }

    size_t vsz, fsz;
    uint32_t *vsp = load_spv("dino.vert.spv", &vsz);
    uint32_t *fsp = load_spv("dino.frag.spv", &fsz);
    VkShaderModule vm, fm;
    vkc(vkCreateShaderModule(dev, &(VkShaderModuleCreateInfo){ .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = vsz, .pCode = vsp }, NULL, &vm));
    vkc(vkCreateShaderModule(dev, &(VkShaderModuleCreateInfo){ .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = fsz, .pCode = fsp }, NULL, &fm));

    VkRenderPass rp;
    {
        VkAttachmentDescription a = { .format = sf.format, .samples = VK_SAMPLE_COUNT_1_BIT, .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_STORE, .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE, .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE, .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED, .finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR };
        VkAttachmentReference cr = { .attachment = 0, .layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
        VkSubpassDescription sp = { .pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS, .colorAttachmentCount = 1, .pColorAttachments = &cr };
        vkc(vkCreateRenderPass(dev, &(VkRenderPassCreateInfo){ .sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, .attachmentCount = 1, .pAttachments = &a, .subpassCount = 1, .pSubpasses = &sp }, NULL, &rp));
    }

    VkFramebuffer *fbs = malloc(scN * sizeof(VkFramebuffer));
    for (uint32_t i = 0; i < scN; i++) {
        VkFramebufferCreateInfo fbc = { .sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, .renderPass = rp, .attachmentCount = 1, .pAttachments = &scViews[i], .width = W, .height = H, .layers = 1 };
        vkc(vkCreateFramebuffer(dev, &fbc, NULL, &fbs[i]));
    }

    VkPipelineLayout pl;
    {
        VkPushConstantRange pcr = { .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT, .offset = 0, .size = 4 };
        vkc(vkCreatePipelineLayout(dev, &(VkPipelineLayoutCreateInfo){ .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1, .pSetLayouts = &dsl, .pushConstantRangeCount = 1, .pPushConstantRanges = &pcr }, NULL, &pl));
    }
    VkPipeline pipe;
    {
        VkPipelineVertexInputStateCreateInfo vi = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
        VkPipelineInputAssemblyStateCreateInfo ia = { .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST };
        VkPipelineViewportStateCreateInfo vp = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, .viewportCount = 1, .scissorCount = 1 };
        VkPipelineRasterizationStateCreateInfo ra = { .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO, .polygonMode = VK_POLYGON_MODE_FILL, .cullMode = VK_CULL_MODE_NONE, .frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE };
        VkPipelineMultisampleStateCreateInfo ms = { .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT };
        VkPipelineColorBlendAttachmentState cb = { .colorWriteMask = 0xF };
        VkPipelineColorBlendStateCreateInfo cbs = { .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, .attachmentCount = 1, .pAttachments = &cb };
        VkPipelineShaderStageCreateInfo st[2] = {
            { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = vm, .pName = "main" },
            { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = fm, .pName = "main" }
        };
        vkc(vkCreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1,
            &(VkGraphicsPipelineCreateInfo){ .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .stages = 2, .pStages = st,
                .pVertexInputState = &vi, .pInputAssemblyState = &ia, .pViewportState = &vp,
                .pRasterizationState = &ra, .pMultisampleState = &ms, .pColorBlendState = &cbs,
                .layout = pl, .renderPass = rp }, NULL, &pipe));
    }

    VkFence fence;
    vkc(vkCreateFence(dev, &(VkFenceCreateInfo){ .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, .flags = VK_FENCE_CREATE_SIGNALED_BIT }, NULL, &fence));
    VkSemaphore sem_acq, sem_done;
    vkc(vkCreateSemaphore(dev, &(VkSemaphoreCreateInfo){ .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO }, NULL, &sem_acq));
    vkc(vkCreateSemaphore(dev, &(VkSemaphoreCreateInfo){ .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO }, NULL, &sem_done));

    printf("RUNNING. drag=orbit  scroll=zoom  ESC=quit\n");
    while (!glfwWindowShouldClose(win)) {
        glfwPollEvents();
        vkc(vkWaitForFences(dev, 1, &fence, VK_TRUE, UINT64_MAX));
        vkc(vkResetFences(dev, 1, &fence, NULL));

        uint32_t imgIdx;
        vkc(vkAcquireNextImageKHR(dev, swap, UINT64_MAX, sem_acq, VK_NULL_HANDLE, &imgIdx));

        float norm = fmodf(cam_az / (2.0f * PI) + 1.0f, 1.0f);
        if (norm < 0) norm += 1.0f;
        int layer = (int)(norm * (float)PLANES) % PLANES;

        vkc(vkResetCommandPool(dev, cp, 0));
        vkc(vkBeginCommandBuffer(cmd, &cbbi));

        VkClearValue cv = { .color = { {0,0,0,1} } };
        VkRenderPassBeginInfo rpbi = { .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
            .renderPass = rp, .framebuffer = fbs[imgIdx],
            .renderArea = {{0,0},{W,H}}, .clearValueCount = 1, .pClearValues = &cv };
        vkc(vkCmdBeginRenderPass(cmd, &rpbi, VK_SUBPASS_CONTENTS_INLINE));

        VkViewport vpt = { 0, 0, (float)W, (float)H, 0, 1 };
        VkRect2D scr = { {0,0}, {W,H} };
        vkc(vkCmdSetViewport(cmd, 0, 1, &vpt));
        vkc(vkCmdSetScissor(cmd, 0, 1, &scr));
        vkc(vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe));
        vkc(vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pl, 0, 1, &dset, 0, NULL));
        vkc(vkCmdPushConstants(cmd, pl, VK_SHADER_STAGE_FRAGMENT_BIT, 0, 4, &layer));
        vkc(vkCmdDraw(cmd, 3, 1, 0, 0));

        vkc(vkCmdEndRenderPass(cmd));
        vkc(vkEndCommandBuffer(cmd));

        VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
            .waitSemaphoreCount = 1, .pWaitSemaphores = &sem_acq, .pWaitDstStageMask = &waitStage,
            .commandBufferCount = 1, .pCommandBuffers = &cmd,
            .signalSemaphoreCount = 1, .pSignalSemaphores = &sem_done };
        vkc(vkQueueSubmit(q, 1, &si, fence));

        VkPresentInfoKHR pi = { .sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
            .waitSemaphoreCount = 1, .pWaitSemaphores = &sem_done,
            .swapchainCount = 1, .pSwapchains = &swap, .pImageIndices = &imgIdx };
        vkc(vkQueuePresentKHR(q, &pi));
    }

    vkc(vkDeviceWaitIdle(dev));
    for (uint32_t i = 0; i < scN; i++) vkDestroyFramebuffer(dev, fbs[i], NULL);
    vkDestroyPipeline(dev, pipe, NULL);
    vkDestroyPipelineLayout(dev, pl, NULL);
    vkDestroyRenderPass(dev, rp, NULL);
    vkDestroyShaderModule(dev, vm, NULL);
    vkDestroyShaderModule(dev, fm, NULL);
    vkDestroyDescriptorSetLayout(dev, dsl, NULL);
    vkDestroyDescriptorPool(dev, dp, NULL);
    vkDestroySampler(dev, sampler, NULL);
    vkDestroyImageView(dev, tview, NULL);
    vkDestroyImage(dev, tex, NULL);
    vkFreeMemory(dev, tmem, NULL);
    vkDestroySemaphore(dev, sem_acq, NULL);
    vkDestroySemaphore(dev, sem_done, NULL);
    vkDestroyFence(dev, fence, NULL);
    vkFreeCommandBuffers(dev, cp, 1, &cmd);
    vkDestroyCommandPool(dev, cp, NULL);
    for (uint32_t i = 0; i < scN; i++) vkDestroyImageView(dev, scViews[i], NULL);
    vkDestroySwapchainKHR(dev, swap, NULL);
    vkDestroySurfaceKHR(inst, surf, NULL);
    vkDestroyDevice(dev, NULL);
    vkDestroyInstance(inst, NULL);
    glfwDestroyWindow(win);
    glfwTerminate();
    free(vsp); free(fsp); free(qfps); free(pds);
    return 0;
}
