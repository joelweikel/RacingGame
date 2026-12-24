#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>

#include "path_tracing.hpp"
#include "course.hpp"
#include "shader.hpp"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>

#include <path_Trace.h>
#include <path_Reproject.h>
#include <path_Filter.h>
#include <path_Resolve.h>

namespace {

using Microsoft::WRL::ComPtr;
using Resource = ComPtr<ID3D12Resource>;

constexpr GLenum dedicatedMemory = 0x9581; // GL_DEDICATED_MEMORY_OBJECT_EXT
constexpr GLenum deviceLuid = 0x9599;       // GL_DEVICE_LUID_EXT
constexpr GLenum d3d12Texture = 0x958a;    // GL_HANDLE_TYPE_D3D12_RESOURCE_EXT
constexpr GLenum d3d12Fence = 0x9594;      // GL_HANDLE_TYPE_D3D12_FENCE_EXT
constexpr GLenum d3d12FenceValue = 0x9595; // GL_D3D12_FENCE_VALUE_EXT
constexpr GLenum generalLayout = 0x958d;   // GL_LAYOUT_GENERAL_EXT
constexpr unsigned descriptorCount = 32768;
constexpr unsigned firstGeometryDescriptor = 32;
constexpr unsigned frameCount = 2;
constexpr unsigned noTexture = 0xffffffffu;
bool backendFailed = false;

struct WinHandle {
    HANDLE value = nullptr;
    ~WinHandle() { if (value) CloseHandle(value); }
    WinHandle() = default;
    WinHandle(const WinHandle&) = delete;
    WinHandle& operator=(const WinHandle&) = delete;
};

void check(HRESULT result, const char* operation)
{
    if (FAILED(result)) {
        char hex[16];
        std::snprintf(hex, sizeof(hex), "0x%08lx", static_cast<unsigned long>(result));
        throw std::runtime_error(std::string(operation) + " (" + hex + ")");
    }
}

void checkGL(const char* operation)
{
    const auto error = glGetError();
    if (error != GL_NO_ERROR) throw std::runtime_error(std::string(operation) + " (GL " + std::to_string(error) + ")");
}

template<class T>
T loadGL(const char* name)
{
    auto function = reinterpret_cast<T>(glfwGetProcAddress(name));
    if (!function) throw std::runtime_error(std::string("Missing OpenGL entry point ") + name);
    return function;
}

struct ExternalGL {
    using ObjectList = void (APIENTRY*)(GLsizei, GLuint*);
    using DeleteList = void (APIENTRY*)(GLsizei, const GLuint*);
    using Import = void (APIENTRY*)(GLuint, GLenum, void*);
    using Barrier = void (APIENTRY*)(GLuint, GLuint, const GLuint*, GLuint, const GLuint*, const GLenum*);
    ObjectList createMemory = loadGL<ObjectList>("glCreateMemoryObjectsEXT");
    DeleteList deleteMemory = loadGL<DeleteList>("glDeleteMemoryObjectsEXT");
    void (APIENTRY* memoryParameter)(GLuint, GLenum, const GLint*) =
        loadGL<decltype(memoryParameter)>("glMemoryObjectParameterivEXT");
    void (APIENTRY* importMemory)(GLuint, GLuint64, GLenum, void*) =
        loadGL<decltype(importMemory)>("glImportMemoryWin32HandleEXT");
    void (APIENTRY* textureStorage)(GLenum, GLsizei, GLenum, GLsizei, GLsizei, GLuint, GLuint64) =
        loadGL<decltype(textureStorage)>("glTexStorageMem2DEXT");
    ObjectList genSemaphores = loadGL<ObjectList>("glGenSemaphoresEXT");
    DeleteList deleteSemaphores = loadGL<DeleteList>("glDeleteSemaphoresEXT");
    Import importSemaphore = loadGL<Import>("glImportSemaphoreWin32HandleEXT");
    void (APIENTRY* semaphoreParameter)(GLuint, GLenum, const GLuint64*) =
        loadGL<decltype(semaphoreParameter)>("glSemaphoreParameterui64vEXT");
    Barrier wait = loadGL<Barrier>("glWaitSemaphoreEXT");
    Barrier signal = loadGL<Barrier>("glSignalSemaphoreEXT");
};

ComPtr<ID3D12Device5> createDevice()
{
    if (!glfwExtensionSupported("GL_EXT_memory_object_win32") ||
        !glfwExtensionSupported("GL_EXT_semaphore_win32")) {
        throw std::runtime_error("OpenGL Win32 texture and fence sharing are unavailable");
    }
    using ReadLuid = void (APIENTRY*)(GLenum, GLubyte*);
    LUID luid{};
    loadGL<ReadLuid>("glGetUnsignedBytevEXT")(deviceLuid, reinterpret_cast<GLubyte*>(&luid));
    checkGL("Read the OpenGL adapter LUID");
    ComPtr<IDXGIFactory4> factory;
    check(CreateDXGIFactory1(IID_PPV_ARGS(&factory)), "Create DXGI factory");
    ComPtr<IDXGIAdapter> adapter;
    check(factory->EnumAdapterByLuid(luid, IID_PPV_ARGS(&adapter)), "Find the OpenGL adapter in DXGI");
    ComPtr<ID3D12Device5> device;
    check(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device)), "Create D3D12 device");
    D3D12_FEATURE_DATA_D3D12_OPTIONS5 rayTracing{};
    check(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5, &rayTracing, sizeof(rayTracing)), "Query DXR tier");
    D3D12_FEATURE_DATA_SHADER_MODEL shaderModel{D3D_SHADER_MODEL_6_6};
    check(device->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &shaderModel, sizeof(shaderModel)), "Query shader model");
    D3D12_FEATURE_DATA_D3D12_OPTIONS bindings{};
    check(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &bindings, sizeof(bindings)), "Query resource bindings");
    if (rayTracing.RaytracingTier < D3D12_RAYTRACING_TIER_1_1 || shaderModel.HighestShaderModel < D3D_SHADER_MODEL_6_6 ||
        bindings.ResourceBindingTier < D3D12_RESOURCE_BINDING_TIER_3) {
        throw std::runtime_error("DXR 1.1, Shader Model 6.6 and resource binding tier 3 are required");
    }
    return device;
}

D3D12_RESOURCE_DESC bufferDesc(UINT64 bytes, D3D12_RESOURCE_FLAGS flags = D3D12_RESOURCE_FLAG_NONE)
{
    return {D3D12_RESOURCE_DIMENSION_BUFFER, 0, bytes, 1, 1, 1, DXGI_FORMAT_UNKNOWN,
            {1, 0}, D3D12_TEXTURE_LAYOUT_ROW_MAJOR, flags};
}

void transition(ID3D12GraphicsCommandList* list, ID3D12Resource* resource,
                D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to)
{
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition = {resource, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, from, to};
    list->ResourceBarrier(1, &barrier);
}

void orderBuilds(ID3D12GraphicsCommandList* list)
{
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    list->ResourceBarrier(1, &barrier);
}

glm::vec4 row(const glm::mat4& matrix, std::size_t r)
{
    return {matrix[0][r], matrix[1][r], matrix[2][r], matrix[3][r]};
}

struct GpuInstance {
    glm::vec4 color, emission, surface, mask;
    glm::uvec4 geometry;
    glm::vec4 previousX, previousY, previousZ;
};

struct Constants {
    glm::mat4 clipToWorld, worldToClip, previousClip;
    glm::vec4 eyeDistance, sunNight, lampDirection;
    std::array<glm::vec4, 4> lamps;
    CampLights streetlights;
    glm::vec4 oval;
    glm::vec4 autobahn;
    glm::vec4 autobahnOrigin;
    glm::vec4 zone;
    glm::uvec4 frame, mode;
};

static_assert(sizeof(Vertex) == 32 && offsetof(Vertex, normal) == 12 && offsetof(Vertex, uv) == 24);
static_assert(sizeof(GpuInstance) == 128 && sizeof(Constants) == 400 + 16 * campLightCount);

constexpr const char* compositeVertex = R"glsl(
void main() {
    vec2 position = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    gl_Position = vec4(position * 2.0 - 1.0, 0.0, 1.0);
}
)glsl";

constexpr const char* compositeFragment = R"glsl(
uniform sampler2D uPath;
out vec4 pixelColor;

void main() {
    vec4 path = texelFetch(uPath, ivec2(gl_FragCoord.xy), 0);
    if (path.a < 0.5) discard;
    pixelColor = path;
}
)glsl";

} // namespace

class PathTracer::State {
public:
    State();
    ~State();

    void trace(const PathView& view, const std::vector<PathInstance>& instances, int width, int height);
    void composite();
    void resetHistory() { validHistory_ = false; }

private:
    struct Frame {
        ComPtr<ID3D12CommandAllocator> allocator;
        Resource constants, instances, descriptors, tlas, scratch;
        std::vector<Resource> uploads;
        UINT64 ready = 0;
    };

    struct Mesh {
        std::shared_ptr<const MeshPart> source;
        Resource geometry, blas;
        unsigned slot = 0;
        unsigned indexOffset = 0;
        UINT64 used = 0;
        std::array<glm::mat4, 8> transforms{};
        std::array<UINT64, 8> transformFrames{};
    };

    struct Image {
        std::shared_ptr<const MeshPart::Image> source;
        Resource texture;
        unsigned slot = 0;
        UINT64 used = 0;
    };

    Resource allocate(D3D12_RESOURCE_DESC desc, D3D12_RESOURCE_STATES state,
                      D3D12_HEAP_TYPE type = D3D12_HEAP_TYPE_DEFAULT,
                      D3D12_HEAP_FLAGS flags = D3D12_HEAP_FLAG_NONE) const;
    void ensureBuffer(Resource& buffer, UINT64 bytes, D3D12_RESOURCE_STATES state, D3D12_HEAP_TYPE type,
                      D3D12_RESOURCE_FLAGS flags = D3D12_RESOURCE_FLAG_NONE) const;
    void upload(ID3D12Resource* resource, const void* data, std::size_t bytes) const;
    void waitFor(UINT64 fence);
    void releaseTargets();
    void resize(int width, int height);
    void importFence(ID3D12Fence* fence, GLuint semaphore);
    void makeViews(ID3D12Resource* image, DXGI_FORMAT format, unsigned slot, bool shaderReadable = true) const;
    D3D12_CPU_DESCRIPTOR_HANDLE cpuHandle(unsigned slot) const;
    unsigned takeSlot();
    void ensureScratch(Frame& frame, UINT64 bytes);
    Mesh& mesh(const std::shared_ptr<const MeshPart>& source, Frame& frame);
    unsigned texture(const std::shared_ptr<const MeshPart::Image>& source, Frame& frame);
    void collectGarbage(UINT64 completed);

    ComPtr<ID3D12Device5> device_;
    ExternalGL external_;
    ComPtr<ID3D12CommandQueue> queue_;
    ComPtr<ID3D12GraphicsCommandList4> list_;
    ComPtr<ID3D12Fence> computeDone_, graphicsDone_, frameDone_;
    ComPtr<ID3D12RootSignature> root_;
    std::array<ComPtr<ID3D12PipelineState>, 4> pipelines_;
    ComPtr<ID3D12DescriptorHeap> descriptors_;
    std::array<Frame, frameCount> frames_;
    WinHandle event_;
    UINT descriptorSize_ = 0;
    unsigned nextDescriptor_ = firstGeometryDescriptor;
    std::vector<unsigned> freeDescriptors_;
    std::unordered_map<const MeshPart*, Mesh> meshes_;
    std::unordered_map<const MeshPart::Image*, Image> images_;
    std::vector<GpuInstance> gpuInstances_;
    std::vector<D3D12_RAYTRACING_INSTANCE_DESC> gpuTransforms_;
    GLuint readySemaphore_ = 0, doneSemaphore_ = 0, outputTexture_ = 0, outputMemory_ = 0;
    GLuint program_ = 0, array_ = 0;
    Resource samples_, motion_, filtered_, output_;
    std::array<Resource, 2> guides_, history_;
    int width_ = 0, height_ = 0;
    UINT64 serial_ = 0, readSerial_ = 0, submission_ = 0;
    bool validHistory_ = false;
    PathView previous_;
};

PathTracer::State::State() : device_(createDevice())
{
    D3D12_COMMAND_QUEUE_DESC queue{};
    check(device_->CreateCommandQueue(&queue, IID_PPV_ARGS(&queue_)), "Create DXR queue");
    for (auto& frame : frames_) {
        check(device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&frame.allocator)),
              "Create DXR command allocator");
    }
    check(device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, frames_[0].allocator.Get(), nullptr,
                                     IID_PPV_ARGS(&list_)), "Create DXR command list");
    check(list_->Close(), "Close DXR command list");
    check(device_->CreateFence(0, D3D12_FENCE_FLAG_SHARED, IID_PPV_ARGS(&computeDone_)), "Create DXR output fence");
    check(device_->CreateFence(0, D3D12_FENCE_FLAG_SHARED, IID_PPV_ARGS(&graphicsDone_)), "Create OpenGL read fence");
    check(device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&frameDone_)), "Create DXR frame fence");
    event_.value = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!event_.value) throw std::runtime_error("Create DXR fence event");

    D3D12_DESCRIPTOR_HEAP_DESC heap{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, descriptorCount,
                                   D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0};
    check(device_->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&descriptors_)), "Create DXR descriptors");
    descriptorSize_ = device_->GetDescriptorHandleIncrementSize(heap.Type);
    D3D12_ROOT_PARAMETER1 parameters[3]{};
    parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    parameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    parameters[2].Descriptor.ShaderRegister = 1;
    D3D12_STATIC_SAMPLER_DESC sampler{};
    sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
    sampler.MaxAnisotropy = 1;
    sampler.MaxLOD = D3D12_FLOAT32_MAX;
    D3D12_VERSIONED_ROOT_SIGNATURE_DESC root{};
    root.Version = D3D_ROOT_SIGNATURE_VERSION_1_1;
    root.Desc_1_1 = {3, parameters, 1, &sampler, D3D12_ROOT_SIGNATURE_FLAG_CBV_SRV_UAV_HEAP_DIRECTLY_INDEXED};
    ComPtr<ID3DBlob> rootBytes;
    ComPtr<ID3DBlob> errors;
    check(D3D12SerializeVersionedRootSignature(&root, &rootBytes, &errors), "Serialize DXR bindings");
    check(device_->CreateRootSignature(0, rootBytes->GetBufferPointer(), rootBytes->GetBufferSize(),
                                       IID_PPV_ARGS(&root_)), "Create DXR bindings");
    const std::array<D3D12_SHADER_BYTECODE, 4> shaders{{
        {pathTrace, sizeof(pathTrace)}, {pathReproject, sizeof(pathReproject)},
        {pathFilter, sizeof(pathFilter)}, {pathResolve, sizeof(pathResolve)}
    }};
    for (std::size_t i = 0; i < shaders.size(); ++i) {
        D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline{};
        pipeline.pRootSignature = root_.Get();
        pipeline.CS = shaders[i];
        check(device_->CreateComputePipelineState(&pipeline, IID_PPV_ARGS(&pipelines_[i])), "Create path tracing shader pipeline");
    }
    try {
        external_.genSemaphores(1, &readySemaphore_);
        external_.genSemaphores(1, &doneSemaphore_);
        importFence(computeDone_.Get(), readySemaphore_);
        importFence(graphicsDone_.Get(), doneSemaphore_);
        program_ = createShaderProgram(compositeVertex, compositeFragment);
        glGenVertexArrays(1, &array_);
    } catch (...) {
        external_.deleteSemaphores(1, &readySemaphore_);
        external_.deleteSemaphores(1, &doneSemaphore_);
        throw;
    }
}

PathTracer::State::~State()
{
    glFlush();
    try { waitFor(submission_); } catch (const std::runtime_error&) {}
    if (outputTexture_) glFinish();
    releaseTargets();
    external_.deleteSemaphores(1, &readySemaphore_);
    external_.deleteSemaphores(1, &doneSemaphore_);
    glDeleteVertexArrays(1, &array_);
    glDeleteProgram(program_);
}

void PathTracer::State::importFence(ID3D12Fence* fence, GLuint semaphore)
{
    WinHandle handle;
    check(device_->CreateSharedHandle(fence, nullptr, GENERIC_ALL, nullptr, &handle.value), "Share DXR fence");
    external_.importSemaphore(semaphore, d3d12Fence, handle.value);
    checkGL("Import DXR fence in OpenGL");
}

Resource PathTracer::State::allocate(D3D12_RESOURCE_DESC desc, D3D12_RESOURCE_STATES state,
                                    D3D12_HEAP_TYPE type, D3D12_HEAP_FLAGS flags) const
{
    D3D12_HEAP_PROPERTIES heap{type, D3D12_CPU_PAGE_PROPERTY_UNKNOWN, D3D12_MEMORY_POOL_UNKNOWN, 1, 1};
    Resource resource;
    check(device_->CreateCommittedResource(&heap, flags, &desc, state, nullptr, IID_PPV_ARGS(&resource)),
          "Allocate DXR resource");
    return resource;
}

void PathTracer::State::ensureBuffer(Resource& buffer, UINT64 bytes, D3D12_RESOURCE_STATES state, D3D12_HEAP_TYPE type,
                                     D3D12_RESOURCE_FLAGS flags) const
{
    if (buffer && buffer->GetDesc().Width >= bytes) return;
    buffer = allocate(bufferDesc((bytes + 255) & ~UINT64{255}, flags), state, type);
}

void PathTracer::State::upload(ID3D12Resource* resource, const void* data, std::size_t bytes) const
{
    const D3D12_RANGE read{0, 0};
    void* target = nullptr;
    check(resource->Map(0, &read, &target), "Map DXR upload");
    std::memcpy(target, data, bytes);
    resource->Unmap(0, nullptr);
}

void PathTracer::State::waitFor(UINT64 fence)
{
    if (frameDone_->GetCompletedValue() >= fence) return;
    check(frameDone_->SetEventOnCompletion(fence, event_.value), "Wait for DXR frame");
    if (WaitForSingleObject(event_.value, 5000) != WAIT_OBJECT_0) {
        throw std::runtime_error("DXR frame fence timed out");
    }
}

D3D12_CPU_DESCRIPTOR_HANDLE PathTracer::State::cpuHandle(unsigned slot) const
{
    auto handle = descriptors_->GetCPUDescriptorHandleForHeapStart();
    handle.ptr += static_cast<SIZE_T>(slot) * descriptorSize_;
    return handle;
}

void PathTracer::State::makeViews(ID3D12Resource* image, DXGI_FORMAT format, unsigned slot, bool shaderReadable) const
{
    D3D12_UNORDERED_ACCESS_VIEW_DESC writable{};
    writable.Format = format;
    writable.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
    device_->CreateUnorderedAccessView(image, nullptr, &writable, cpuHandle(slot));
    if (shaderReadable) {
        D3D12_SHADER_RESOURCE_VIEW_DESC readable{};
        readable.Format = format;
        readable.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        readable.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        readable.Texture2D.MipLevels = 1;
        device_->CreateShaderResourceView(image, &readable, cpuHandle(slot + 1));
    }
}

void PathTracer::State::releaseTargets()
{
    glDeleteTextures(1, &outputTexture_);
    if (outputMemory_) external_.deleteMemory(1, &outputMemory_);
    outputTexture_ = outputMemory_ = 0;
}

void PathTracer::State::resize(int width, int height)
{
    waitFor(submission_);
    if (outputTexture_) glFinish();
    releaseTargets();
    const auto makeTarget = [&](DXGI_FORMAT format, bool shared = false) {
        D3D12_RESOURCE_DESC desc{D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, static_cast<UINT64>(width),
                                static_cast<UINT>(height), 1, 1, format, {1, 0}, D3D12_TEXTURE_LAYOUT_UNKNOWN,
                                D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS};
        if (shared) desc.Flags |= D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS;
        return allocate(desc, shared ? D3D12_RESOURCE_STATE_COMMON : D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
                        D3D12_HEAP_TYPE_DEFAULT, shared ? D3D12_HEAP_FLAG_SHARED : D3D12_HEAP_FLAG_NONE);
    };
    constexpr auto wide = DXGI_FORMAT_R32G32B32A32_FLOAT;
    constexpr auto hdr = DXGI_FORMAT_R16G16B16A16_FLOAT;
    samples_ = makeTarget(wide);
    motion_ = makeTarget(wide);
    filtered_ = makeTarget(hdr);
    output_ = makeTarget(hdr, true);
    makeViews(samples_.Get(), wide, 0);
    makeViews(motion_.Get(), wide, 2);
    makeViews(output_.Get(), hdr, 4, false);
    makeViews(filtered_.Get(), hdr, 14);
    for (unsigned i = 0; i < 2; ++i) {
        guides_[i] = makeTarget(wide);
        history_[i] = makeTarget(wide);
        makeViews(guides_[i].Get(), wide, 6 + i * 4);
        makeViews(history_[i].Get(), wide, 8 + i * 4);
    }

    WinHandle handle;
    check(device_->CreateSharedHandle(output_.Get(), nullptr, GENERIC_ALL, nullptr, &handle.value), "Share DXR output texture");
    external_.createMemory(1, &outputMemory_);
    const GLint dedicated = GL_TRUE;
    external_.memoryParameter(outputMemory_, dedicatedMemory, &dedicated);
    external_.importMemory(outputMemory_, 0, d3d12Texture, handle.value);
    checkGL("Import DXR output memory in OpenGL");
    glGenTextures(1, &outputTexture_);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, outputTexture_);
    external_.textureStorage(GL_TEXTURE_2D, 1, GL_RGBA16F, width, height, outputMemory_, 0);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    checkGL("Create shared OpenGL texture");
    width_ = width;
    height_ = height;
    validHistory_ = false;
}

unsigned PathTracer::State::takeSlot()
{
    if (!freeDescriptors_.empty()) {
        const auto slot = freeDescriptors_.back();
        freeDescriptors_.pop_back();
        return slot;
    }
    if (nextDescriptor_ >= descriptorCount) throw std::runtime_error("DXR scene exceeds the descriptor heap");
    return nextDescriptor_++;
}

void PathTracer::State::ensureScratch(Frame& frame, UINT64 bytes)
{
    if (frame.scratch && frame.scratch->GetDesc().Width < bytes) frame.uploads.push_back(frame.scratch);
    ensureBuffer(frame.scratch, bytes, D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                 D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
}

PathTracer::State::Mesh& PathTracer::State::mesh(const std::shared_ptr<const MeshPart>& source, Frame& frame)
{
    const auto [entry, fresh] = meshes_.try_emplace(source.get());
    auto& mesh = entry->second;
    mesh.used = serial_;
    if (!fresh) return mesh;

    mesh.source = source;
    mesh.slot = takeSlot();
    mesh.indexOffset = static_cast<unsigned>(source->vertices.size() * sizeof(Vertex));
    const std::size_t bytes = mesh.indexOffset + source->indices.size() * sizeof(std::uint32_t);
    auto staging = allocate(bufferDesc(bytes), D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_HEAP_TYPE_UPLOAD);
    void* mapped = nullptr;
    const D3D12_RANGE read{0, 0};
    check(staging->Map(0, &read, &mapped), "Map DXR mesh upload");
    std::memcpy(mapped, source->vertices.data(), mesh.indexOffset);
    std::memcpy(static_cast<char*>(mapped) + mesh.indexOffset, source->indices.data(), bytes - mesh.indexOffset);
    staging->Unmap(0, nullptr);
    mesh.geometry = allocate(bufferDesc(bytes), D3D12_RESOURCE_STATE_COPY_DEST);
    list_->CopyBufferRegion(mesh.geometry.Get(), 0, staging.Get(), 0, bytes);
    transition(list_.Get(), mesh.geometry.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    frame.uploads.push_back(std::move(staging));

    D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
    srv.Format = DXGI_FORMAT_R32_TYPELESS;
    srv.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
    srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srv.Buffer.NumElements = static_cast<UINT>(bytes / 4);
    srv.Buffer.Flags = D3D12_BUFFER_SRV_FLAG_RAW;
    device_->CreateShaderResourceView(mesh.geometry.Get(), &srv, cpuHandle(mesh.slot));

    D3D12_RAYTRACING_GEOMETRY_DESC geometry{};
    geometry.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;
    if (source->surface.opacity >= 1.0f && source->alphaCutoff < 0.0f) {
        geometry.Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE;
    }
    const auto address = mesh.geometry->GetGPUVirtualAddress();
    geometry.Triangles.IndexBuffer = address + mesh.indexOffset;
    geometry.Triangles.IndexCount = static_cast<UINT>(source->indices.size());
    geometry.Triangles.IndexFormat = DXGI_FORMAT_R32_UINT;
    geometry.Triangles.VertexBuffer = {address, sizeof(Vertex)};
    geometry.Triangles.VertexCount = static_cast<UINT>(source->vertices.size());
    geometry.Triangles.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT;
    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC build{};
    build.Inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
    build.Inputs.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
    build.Inputs.NumDescs = 1;
    build.Inputs.pGeometryDescs = &geometry;
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info{};
    device_->GetRaytracingAccelerationStructurePrebuildInfo(&build.Inputs, &info);
    if (!info.ResultDataMaxSizeInBytes) throw std::runtime_error("Invalid DXR mesh");
    mesh.blas = allocate(bufferDesc(info.ResultDataMaxSizeInBytes, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS),
                         D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE);
    ensureScratch(frame, info.ScratchDataSizeInBytes);
    build.DestAccelerationStructureData = mesh.blas->GetGPUVirtualAddress();
    build.ScratchAccelerationStructureData = frame.scratch->GetGPUVirtualAddress();
    list_->BuildRaytracingAccelerationStructure(&build, 0, nullptr);
    orderBuilds(list_.Get());
    return mesh;
}

unsigned PathTracer::State::texture(const std::shared_ptr<const MeshPart::Image>& source, Frame& frame)
{
    if (!source) return noTexture;
    const auto [entry, fresh] = images_.try_emplace(source.get());
    auto& image = entry->second;
    image.used = serial_;
    if (!fresh) return image.slot;
    image.source = source;
    image.slot = takeSlot();
    const D3D12_RESOURCE_DESC desc{D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, static_cast<UINT64>(source->width),
                                  static_cast<UINT>(source->height), 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB,
                                  {1, 0}, D3D12_TEXTURE_LAYOUT_UNKNOWN, D3D12_RESOURCE_FLAG_NONE};
    image.texture = allocate(desc, D3D12_RESOURCE_STATE_COPY_DEST);
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
    UINT rows = 0;
    UINT64 rowBytes = 0, bytes = 0;
    device_->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, &rows, &rowBytes, &bytes);
    auto staging = allocate(bufferDesc(bytes), D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_HEAP_TYPE_UPLOAD);
    void* mapped = nullptr;
    const D3D12_RANGE read{0, 0};
    check(staging->Map(0, &read, &mapped), "Map DXR texture upload");
    for (UINT y = 0; y < rows; ++y) {
        std::memcpy(static_cast<char*>(mapped) + y * footprint.Footprint.RowPitch, source->rgba.data() + y * rowBytes,
                    static_cast<std::size_t>(rowBytes));
    }
    staging->Unmap(0, nullptr);
    D3D12_TEXTURE_COPY_LOCATION from{};
    from.pResource = staging.Get();
    from.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    from.PlacedFootprint = footprint;
    D3D12_TEXTURE_COPY_LOCATION to{};
    to.pResource = image.texture.Get();
    list_->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    transition(list_.Get(), image.texture.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    frame.uploads.push_back(std::move(staging));
    D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
    srv.Format = desc.Format;
    srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srv.Texture2D.MipLevels = 1;
    device_->CreateShaderResourceView(image.texture.Get(), &srv, cpuHandle(image.slot));
    return image.slot;
}

void PathTracer::State::collectGarbage(UINT64 completed)
{
    for (auto it = meshes_.begin(); it != meshes_.end();) {
        if (it->second.used <= completed && it->second.used + 2 < serial_ && it->second.source.use_count() == 1) {
            freeDescriptors_.push_back(it->second.slot);
            it = meshes_.erase(it);
        } else {
            ++it;
        }
    }
    for (auto it = images_.begin(); it != images_.end();) {
        if (it->second.used <= completed && it->second.source.use_count() == 1) {
            freeDescriptors_.push_back(it->second.slot);
            it = images_.erase(it);
        } else {
            ++it;
        }
    }
}

void PathTracer::State::trace(const PathView& view, const std::vector<PathInstance>& instances, int width, int height)
{
    if (width != width_ || height != height_) resize(width, height);
    ++serial_;
    Frame& frame = frames_[(serial_ - 1) % frames_.size()];
    waitFor(frame.ready);
    frame.uploads.clear();
    collectGarbage(frameDone_->GetCompletedValue());
    check(frame.allocator->Reset(), "Reset DXR command allocator");
    check(list_->Reset(frame.allocator.Get(), nullptr), "Reset DXR command list");

    const glm::dvec2 originDelta = view.origin - previous_.origin;
    const glm::vec3 rebase{static_cast<float>(originDelta.x), 0.0f, static_cast<float>(originDelta.y)};
    const bool useHistory = validHistory_ && previous_.scene == view.scene && previous_.night == view.night &&
                            previous_.studio == view.studio && glm::length(view.eye + rebase - previous_.eye) < 17.0f;
    const bool samePreview = view.viewProjection == previous_.viewProjection &&
        view.setup.paint == previous_.setup.paint && view.setup.engine == previous_.setup.engine &&
        view.setup.hoodIntake == previous_.setup.hoodIntake && view.setup.wing == previous_.setup.wing &&
        view.setup.splitter == previous_.setup.splitter;
    const unsigned historyMode = useHistory ? (view.studio ? (samePreview ? 2u : 0u) : 1u) : 0u;
    gpuInstances_.clear();
    gpuTransforms_.clear();
    gpuInstances_.reserve(instances.size());
    gpuTransforms_.reserve(instances.size());
    for (const auto& item : instances) {
        const auto& source = *item.mesh;
        if (source->indices.empty()) continue;
        auto& geometry = mesh(source, frame);
        auto previous = item.model;
        previous[3] += glm::vec4(rebase, 0);
        if (item.movingSlot > 0) {
            const unsigned slot = item.movingSlot - 1;
            if (useHistory && geometry.transformFrames[slot] == serial_ - 1) previous = geometry.transforms[slot];
            geometry.transforms[slot] = item.model;
            geometry.transformFrames[slot] = serial_;
        }
        const auto& surface = source->surface;
        const bool foliage = surface.foliageTransmission > 0.0f;
        const auto textureIndex = texture(source->baseColor, frame);
        // Each moving mesh has four slots per car. Static meshes have their own descriptors.
        const auto tag = geometry.slot * 8 + (item.movingSlot & 7u);
        D3D12_RAYTRACING_INSTANCE_DESC transform{};
        transform.InstanceID = static_cast<UINT>(gpuInstances_.size());
        transform.InstanceMask = item.ghost ? 2 : 1;
        transform.AccelerationStructure = geometry.blas->GetGPUVirtualAddress();
        for (std::size_t r = 0; r < 3; ++r) {
            const auto values = row(item.model, r);
            std::memcpy(transform.Transform[r], &values, sizeof(values));
        }
        gpuTransforms_.push_back(transform);
        gpuInstances_.push_back({
            glm::vec4(item.color, surface.thinLens ? -1.0f : surface.refractionIndex),
            glm::vec4(item.emission, surface.clearcoatRoughness),
            {surface.metallic, surface.roughness, surface.clearcoat, surface.opacity},
            {source->alphaCutoff, source->alphaFactor, foliage ? surface.foliageTransmission : surface.lensTint,
             static_cast<float>(tag)},
            {geometry.slot, geometry.indexOffset, textureIndex, foliage ? 3u : item.kind},
            row(previous, 0), row(previous, 1), row(previous, 2)
        });
    }
    const auto transformsBytes = gpuTransforms_.size() * sizeof(gpuTransforms_.front());
    const auto instanceBytes = gpuInstances_.size() * sizeof(gpuInstances_.front());
    ensureBuffer(frame.descriptors, transformsBytes, D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_HEAP_TYPE_UPLOAD);
    ensureBuffer(frame.instances, instanceBytes, D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_HEAP_TYPE_UPLOAD);
    upload(frame.descriptors.Get(), gpuTransforms_.data(), transformsBytes);
    upload(frame.instances.Get(), gpuInstances_.data(), instanceBytes);

    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC build{};
    build.Inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;
    build.Inputs.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
    build.Inputs.NumDescs = static_cast<UINT>(gpuTransforms_.size());
    build.Inputs.InstanceDescs = frame.descriptors->GetGPUVirtualAddress();
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info{};
    device_->GetRaytracingAccelerationStructurePrebuildInfo(&build.Inputs, &info);
    ensureBuffer(frame.tlas, info.ResultDataMaxSizeInBytes, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE,
                 D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    ensureScratch(frame, info.ScratchDataSizeInBytes);
    build.DestAccelerationStructureData = frame.tlas->GetGPUVirtualAddress();
    build.ScratchAccelerationStructureData = frame.scratch->GetGPUVirtualAddress();
    list_->BuildRaytracingAccelerationStructure(&build, 0, nullptr);
    orderBuilds(list_.Get());

    const unsigned bank = static_cast<unsigned>(serial_ & 1);
    const Constants constants{
        glm::inverse(view.viewProjection), view.viewProjection, previous_.viewProjection,
        glm::vec4(view.eye, view.distance), glm::vec4(view.sun, view.night ? 1.0f : 0.0f),
        glm::vec4(view.lights.direction, 0), view.lights.lamps, view.streetlights, glm::vec4(view.oval, view.detailedTrack ? 1.f : 0.f), autobahnShape,
        {static_cast<float>(std::remainder(view.origin.x, autobahnRepeat)), static_cast<float>(view.origin.y), 0, 0},
        glm::vec4(view.zone, view.ghostCoverage),
        {static_cast<unsigned>(width), static_cast<unsigned>(height), static_cast<unsigned>(serial_), historyMode},
        {static_cast<unsigned>(view.course), view.studio ? 1u : 0u, bank, view.samples}
    };
    ensureBuffer(frame.constants, sizeof(constants), D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_HEAP_TYPE_UPLOAD);
    upload(frame.constants.Get(), &constants, sizeof(constants));

    ID3D12DescriptorHeap* heaps[]{descriptors_.Get()};
    list_->SetDescriptorHeaps(1, heaps);
    list_->SetComputeRootSignature(root_.Get());
    list_->SetComputeRootConstantBufferView(0, frame.constants->GetGPUVirtualAddress());
    list_->SetComputeRootShaderResourceView(1, frame.tlas->GetGPUVirtualAddress());
    list_->SetComputeRootShaderResourceView(2, frame.instances->GetGPUVirtualAddress());
    const auto dispatch = [&](unsigned pass) {
        list_->SetPipelineState(pipelines_[pass].Get());
        list_->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
    };
    constexpr auto read = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    constexpr auto write = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    const std::array<ID3D12Resource*, 3> primary{samples_.Get(), motion_.Get(), guides_[bank].Get()};
    for (auto* target : primary) transition(list_.Get(), target, read, write);
    dispatch(0);
    for (auto* target : primary) transition(list_.Get(), target, write, read);
    transition(list_.Get(), history_[bank].Get(), read, write);
    dispatch(1);
    transition(list_.Get(), history_[bank].Get(), write, read);
    transition(list_.Get(), filtered_.Get(), read, write);
    dispatch(2);
    transition(list_.Get(), filtered_.Get(), write, read);
    transition(list_.Get(), output_.Get(), D3D12_RESOURCE_STATE_COMMON, write);
    dispatch(3);
    transition(list_.Get(), output_.Get(), write, D3D12_RESOURCE_STATE_COMMON);
    check(list_->Close(), "Finalize DXR frame");
    if (readSerial_) check(queue_->Wait(graphicsDone_.Get(), readSerial_), "Wait for OpenGL read");
    ID3D12CommandList* lists[]{list_.Get()};
    queue_->ExecuteCommandLists(1, lists);
    check(queue_->Signal(computeDone_.Get(), serial_), "Signal DXR texture ready");
    check(queue_->Signal(frameDone_.Get(), serial_), "Signal DXR frame complete");
    submission_ = frame.ready = serial_;
    previous_ = view;
    validHistory_ = true;
}

void PathTracer::State::composite()
{
    const GLuint64 value = serial_;
    external_.semaphoreParameter(readySemaphore_, d3d12FenceValue, &value);
    external_.wait(readySemaphore_, 0, nullptr, 1, &outputTexture_, &generalLayout);
    glUseProgram(program_);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, outputTexture_);
    glBindVertexArray(array_);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glDepthMask(GL_TRUE);
    glEnable(GL_DEPTH_TEST);
    glBindTexture(GL_TEXTURE_2D, 0);
    external_.semaphoreParameter(doneSemaphore_, d3d12FenceValue, &value);
    external_.signal(doneSemaphore_, 0, nullptr, 1, &outputTexture_, &generalLayout);
    glFlush();
    readSerial_ = value;
}

PathTracer::PathTracer() : state_(std::make_unique<State>()) {}
PathTracer::~PathTracer() = default;

bool PathTracer::available()
{
    if (backendFailed || !glfwGetCurrentContext()) return false;
    static const bool supported = [] {
        try {
            createDevice();
            return true;
        } catch (const std::exception&) {
            return false;
        }
    }();
    return supported;
}

std::shared_ptr<PathTracer> PathTracer::acquire(bool secondView)
{
    static std::array<std::weak_ptr<PathTracer>,2> views;
    auto& active = views[secondView];
    if (!available()) return {};
    if (auto renderer = active.lock()) return renderer;
    try {
        auto renderer = std::shared_ptr<PathTracer>(new PathTracer());
        active = renderer;
        return renderer;
    } catch (const std::exception& error) {
        std::cerr << "Path tracing unavailable: " << error.what() << '\n';
        backendFailed = true;
        return {};
    }
}

bool PathTracer::trace(const PathView& view, const std::vector<PathInstance>& instances, int width, int height)
{
    if (!state_ || instances.empty()) return false;
    try {
        state_->trace(view, instances, width, height);
        return true;
    } catch (const std::exception& error) {
        std::cerr << "Path tracing switched to raster: " << error.what() << '\n';
        backendFailed = true;
        state_.reset();
        return false;
    }
}

void PathTracer::composite() { state_->composite(); }
void PathTracer::resetHistory() { if (state_) state_->resetHistory(); }
