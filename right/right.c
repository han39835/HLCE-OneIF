/* right.c - Figure8 RIGHT hemisphere: 4-byte frame sum
 * Reads: wave_0001.ppm or plate_data.bin
 * Writes: right_cycle.txt (4 bytes)
 * Build:
 *   taskset -c 1 glslangValidator -V -o right/right.comp.spv right/right.comp
 *   taskset -c 1 gcc -O2 -o right/right right/right.c -lvulkan -lm
 * Run:
 *   taskset -c 1,13 ./right/right
 * Env:
 *   FIG8_GPU = 7600 or 6600
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <vulkan/vulkan.h>
#include <math.h>

static uint32_t *load_spv(const char *path, size_t *out_size) {
    FILE *f = fopen(path, "rb");
    if (!f) { fprintf(stderr, "Cannot open %s\n", path); exit(1); }
    fseek(f, 0, SEEK_END);
    *out_size = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint32_t *data = malloc(*out_size);
    if (fread(data, 1, *out_size, f) != *out_size) { fclose(f); exit(1); }
    fclose(f);
    return data;
}

static uint32_t find_mem_type(const VkPhysicalDeviceMemoryProperties *mem,
                              uint32_t bits, uint32_t required_props) {
    for (uint32_t i = 0; i < mem->memoryTypeCount; i++) {
        if ((bits & (1u << i)) &&
            (mem->memoryTypes[i].propertyFlags & required_props) == required_props)
            return i;
    }
    fprintf(stderr, "NO MEM TYPE\n");
    exit(1);
}

static void mkbuf(VkDevice d, VkPhysicalDeviceMemoryProperties *m,
                  VkDeviceSize sz, VkBufferUsageFlags u,
                  VkMemoryPropertyFlags p, VkBuffer *b, VkDeviceMemory *mm) {
    VkBufferCreateInfo bc = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
                               .size = sz, .usage = u };
    vkCreateBuffer(d, &bc, NULL, b);
    VkMemoryRequirements mr;
    vkGetBufferMemoryRequirements(d, *b, &mr);
    VkMemoryAllocateInfo ai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
                                 .allocationSize = mr.size,
                                 .memoryTypeIndex = find_mem_type(m, mr.memoryTypeBits, p) };
    if (vkAllocateMemory(d, &ai, NULL, mm) != VK_SUCCESS) {
        fprintf(stderr, "alloc FAIL\n"); exit(1);
    }
    vkBindBufferMemory(d, *b, *mm, 0);
}

int main(void) {
    /* Load input data */
    FILE *f = fopen("wave_0001.ppm", "rb");
    int is_ppm = 1;
    if (!f) {
        f = fopen("plate_data.bin", "rb");
        if (!f) { printf("no wave_0001.ppm or plate_data.bin\n"); return 1; }
        is_ppm = 0;
        printf("using plate_data.bin\n");
    } else {
        char buf[256];
        fgets(buf, 256, f);
        fgets(buf, 256, f);
        fgets(buf, 256, f);
        // file pointer is now at start of pixel data
    }

    long data_start = ftell(f);
    fseek(f, 0, SEEK_END);
    long fsize = ftell(f) - data_start;  // pixel bytes only, no header
    fseek(f, data_start, SEEK_SET);

    uint32_t count;
    float *host_data;

    if (is_ppm) {
        uint32_t npix = fsize / 3;
        count = npix;
        host_data = malloc(count * sizeof(float));  // ← was: (already allocated above, wrong size)
        uint8_t *raw = malloc(fsize);
        fread(raw, 1, fsize, f);
        for (uint32_t i = 0; i < npix; i++) {
            host_data[i] = (float)(raw[i*3] + raw[i*3+1] + raw[i*3+2]);
        }
        free(raw);
    } else {
        count = fsize / 4;
        host_data = malloc(count * sizeof(float));
        fread(host_data, 1, fsize, f);
    }
    fclose(f);

    printf("frame source: %u floats\n", count);

    /* Vulkan init */
    VkApplicationInfo app = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
                               .pApplicationName = "figure8_right",
                               .apiVersion = VK_API_VERSION_1_0 };
    VkInstanceCreateInfo ic = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
                                 .pApplicationInfo = &app };
    VkInstance inst;
    if (vkCreateInstance(&ic, NULL, &inst) != VK_SUCCESS) { printf("No Vulkan.\n"); return 1; }

    uint32_t cnt = 0;
    vkEnumeratePhysicalDevices(inst, &cnt, NULL);
    VkPhysicalDevice *devs = malloc(sizeof(VkPhysicalDevice) * cnt);
    vkEnumeratePhysicalDevices(inst, &cnt, devs);

    VkPhysicalDevice gpu = VK_NULL_HANDLE;
    for (uint32_t i = 0; i < cnt; i++) {
        VkPhysicalDeviceProperties p;
        vkGetPhysicalDeviceProperties(devs[i], &p);
        printf("GPU %u: %s\n", i, p.deviceName);
        const char *want = getenv("FIG8_ENGINE");
        if (want && strstr(p.deviceName, want)) { gpu = devs[i]; break; }
    }
    if (!gpu) gpu = devs[0];

    VkPhysicalDeviceProperties props;
    vkGetPhysicalDeviceProperties(gpu, &props);
    VkPhysicalDeviceMemoryProperties mem;
    vkGetPhysicalDeviceMemoryProperties(gpu, &mem);
    printf("Using: %s\n", props.deviceName);

    uint32_t nqf;
    vkGetPhysicalDeviceQueueFamilyProperties(gpu, &nqf, NULL);
    VkQueueFamilyProperties *qf = malloc(sizeof(VkQueueFamilyProperties) * nqf);
    vkGetPhysicalDeviceQueueFamilyProperties(gpu, &nqf, qf);
    uint32_t cf = 0;
    for (uint32_t i = 0; i < nqf; i++)
        if (qf[i].queueFlags & VK_QUEUE_COMPUTE_BIT) { cf = i; break; }

    float pr = 1.0f;
    VkDeviceQueueCreateInfo qc = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
                                    .queueFamilyIndex = cf, .queueCount = 1, .pQueuePriorities = &pr };
    VkDeviceCreateInfo dc = { .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
                               .queueCreateInfoCount = 1, .pQueueCreateInfos = &qc };
    VkDevice dev;
    vkCreateDevice(gpu, &dc, NULL, &dev);
    VkQueue q;
    vkGetDeviceQueue(dev, cf, 0, &q);

    /* Frame buffer (device-local) */
    VkBuffer fb; VkDeviceMemory fm;
    mkbuf(dev, &mem, count * 4,
          VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
          VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, &fb, &fm);

    /* Staging */
    VkBuffer sb; VkDeviceMemory sm;
    mkbuf(dev, &mem, count * 4,
          VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
          VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, &sb, &sm);
    float *mapped;
    vkMapMemory(dev, sm, 0, count * 4, 0, (void **)&mapped);
    memcpy(mapped, host_data, count * 4);
    vkUnmapMemory(dev, sm);

    /* Copy staging -> frame */
    {
        VkCommandPoolCreateInfo cpi = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .queueFamilyIndex = cf };
        VkCommandPool c0; vkCreateCommandPool(dev, &cpi, NULL, &c0);
        VkCommandBufferAllocateInfo ca = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
                                            .commandPool = c0, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
                                            .commandBufferCount = 1 };
        VkCommandBuffer c; vkAllocateCommandBuffers(dev, &ca, &c);
        VkCommandBufferBeginInfo cb = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
                                         .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
        vkBeginCommandBuffer(c, &cb);
        VkBufferCopy r = { .srcOffset = 0, .dstOffset = 0, .size = count * 4 };
        vkCmdCopyBuffer(c, sb, fb, 1, &r);
        vkEndCommandBuffer(c);
        VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &c };
        vkQueueSubmit(q, 1, &si, NULL);
        vkQueueWaitIdle(q);
        vkFreeCommandBuffers(dev, c0, 1, &c);
        vkDestroyCommandPool(dev, c0, NULL);
    }
    vkDestroyBuffer(dev, sb, NULL);
    vkFreeMemory(dev, sm, NULL);

    /* Result buffer (host-visible, 4 bytes) */
    VkBuffer rb; VkDeviceMemory rm;
    mkbuf(dev, &mem, 256,
          VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
          VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, &rb, &rm);
    {
        float *init;
        vkMapMemory(dev, rm, 0, 256, 0, (void **)&init);
        memset(init, 0, 256);
        vkUnmapMemory(dev, rm);
    }

    /* Descriptor set */
    VkDescriptorSetLayoutBinding bl[2] = {
        { .binding = 0, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT },
        { .binding = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT }
    };
    VkDescriptorSetLayoutCreateInfo dslc = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
                                              .bindingCount = 2, .pBindings = bl };
    VkDescriptorSetLayout dsl;
    vkCreateDescriptorSetLayout(dev, &dslc, NULL, &dsl);

    VkDescriptorPoolSize ps = { .type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .descriptorCount = 2 };
    VkDescriptorPoolCreateInfo dpc = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
                                        .maxSets = 1, .poolSizeCount = 1, .pPoolSizes = &ps };
    VkDescriptorPool dp;
    vkCreateDescriptorPool(dev, &dpc, NULL, &dp);

    VkDescriptorSetAllocateInfo dsa = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
                                         .descriptorPool = dp, .descriptorSetCount = 1, .pSetLayouts = &dsl };
    VkDescriptorSet dset;
    vkAllocateDescriptorSets(dev, &dsa, &dset);

    VkDescriptorBufferInfo dbi[2] = {
        { .buffer = fb, .offset = 0, .range = count * 4 },
        { .buffer = rb, .offset = 0, .range = 256 }
    };
    VkWriteDescriptorSet wd[2] = {
        { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = dset, .dstBinding = 0,
          .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &dbi[0] },
        { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = dset, .dstBinding = 1,
          .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &dbi[1] }
    };
    vkUpdateDescriptorSets(dev, 2, wd, 0, NULL);

    /* Pipeline */
    size_t spvs;
    uint32_t *spv = load_spv("right/right.comp.spv", &spvs);
    VkShaderModuleCreateInfo smc = { .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
                                      .codeSize = spvs, .pCode = spv };
    VkShaderModule smod;
    vkCreateShaderModule(dev, &smc, NULL, &smod);

    VkPushConstantRange pcr = { .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT, .offset = 0, .size = 4 };
    VkPipelineLayoutCreateInfo plc = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
                                        .setLayoutCount = 1, .pSetLayouts = &dsl,
                                        .pushConstantRangeCount = 1, .pPushConstantRanges = &pcr };
    VkPipelineLayout pl;
    vkCreatePipelineLayout(dev, &plc, NULL, &pl);

    VkPipelineShaderStageCreateInfo st = { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
                                            .stage = VK_SHADER_STAGE_COMPUTE_BIT, .module = smod, .pName = "main" };
    VkComputePipelineCreateInfo cpc = { .sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
                                         .layout = pl, .stage = st };
    VkPipeline pipe;
    if (vkCreateComputePipelines(dev, VK_NULL_HANDLE, 1, &cpc, NULL, &pipe) != VK_SUCCESS) {
        printf("pipeline FAIL\n"); return 1;
    }

    /* Dispatch */
    VkCommandPoolCreateInfo cpi2 = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .queueFamilyIndex = cf };
    VkCommandPool cp; vkCreateCommandPool(dev, &cpi2, NULL, &cp);
    VkCommandBufferAllocateInfo ca2 = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
                                         .commandPool = cp, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
                                         .commandBufferCount = 1 };
    VkCommandBuffer cmd; vkAllocateCommandBuffers(dev, &ca2, &cmd);
    VkCommandBufferBeginInfo cb2 = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
                                      .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
    vkBeginCommandBuffer(cmd, &cb2);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipe);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pl, 0, 1, &dset, 0, NULL);

    uint32_t pc_data[1] = { count };
    vkCmdPushConstants(cmd, pl, VK_SHADER_STAGE_COMPUTE_BIT, 0, 4, pc_data);

    vkCmdDispatch(cmd, 1, 1, 1);
    vkEndCommandBuffer(cmd);

    VkSubmitInfo si2 = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cmd };
    vkQueueSubmit(q, 1, &si2, NULL);
    vkQueueWaitIdle(q);

    /* Read result */
    float sum;
    vkMapMemory(dev, rm, 0, 4, 0, (void **)&sum);
    uint32_t sum_bits;
    memcpy(&sum_bits, &sum, 4);
    vkUnmapMemory(dev, rm);

    printf("SUM: %.8f (bits: 0x%08x)\n", sum, sum_bits);
    if (isnan(sum) || isinf(sum)) {
        if (fabsf(sum) > 1e6f) { printf("ERROR: overflow (%.2e) — aborting\n", (double)sum); return 1; }
        printf("ERROR: NaN/Inf — aborting, not writing\n");
        return 1;
    }
    printf("RIGHT 4B: 0x%08x\n", sum_bits);

    FILE *out = fopen("right_cycle.txt", "wb");
    if (out) { fwrite(&sum_bits, 4, 1, out); fclose(out); }

    /* Cleanup */
    vkDestroyPipeline(dev, pipe, NULL);
    vkDestroyShaderModule(dev, smod, NULL);
    vkDestroyPipelineLayout(dev, pl, NULL);
    vkDestroyDescriptorSetLayout(dev, dsl, NULL);
    vkDestroyDescriptorPool(dev, dp, NULL);
    vkDestroyBuffer(dev, rb, NULL);
    vkFreeMemory(dev, rm, NULL);
    vkDestroyBuffer(dev, fb, NULL);
    vkFreeMemory(dev, fm, NULL);
    vkFreeCommandBuffers(dev, cp, 1, &cmd);
    vkDestroyCommandPool(dev, cp, NULL);
    vkDestroyDevice(dev, NULL);
    vkDestroyInstance(inst, NULL);
    free(devs);
    free(qf);
    free(spv);
    free(host_data);
    return 0;
}
