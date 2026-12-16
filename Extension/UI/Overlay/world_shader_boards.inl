// Included by world_shader.cpp. Use its picture, depth, command list, resource
// retirement and camera on both paths. No vertex/index bindings to disturb on
// the game's list. Each immutable mesh is uploaded once, even for a full lobby.
constexpr const char* board_source = R"hlsl(
Texture2D<float> depth : register(t1);
// Models are static in deck space. Read the validated RSVM buffers directly
// so an injected draw never changes the game's vertex or index bindings.
cbuffer Board : register(b1) {
    float4 boardRight, boardUp, boardBack, boardEye;
    float4 rowX, rowY, rowZ;
};
ByteAddressBuffer vertices : register(t8);
ByteAddressBuffer indices : register(t9);
struct BoardPixel {
    float4 position : SV_Position;
    float3 normal : NORMAL;
    float3 colour : COLOR0;
};
BoardPixel vs_board(uint id : SV_VertexID) {
    uint offset = 76 * indices.Load(4 * id);
    float4 p = float4(asfloat(vertices.Load3(offset)), 1);
    float3 n = asfloat(vertices.Load3(offset + 12));
    uint rgba = vertices.Load(offset + 56);
    float3 rgb = float3(rgba & 255, (rgba >> 8) & 255, (rgba >> 16) & 255) / 255.0;
    float3 d = float3(dot(rowX,p), dot(rowY,p), dot(rowZ,p)) - boardEye.xyz;
    BoardPixel o;
    o.position = float4(dot(boardRight.xyz,d) * boardRight.w, dot(boardUp.xyz,d) * boardUp.w, boardBack.w, -dot(boardBack.xyz,d));
    o.normal = float3(dot(rowX.xyz,n), dot(rowY.xyz,n), dot(rowZ.xyz,n));
    o.colour = rgb * rgb * clamp(boardEye.w * 3.0, 0.15, 8.0);
    return o;
}
float4 ps_board(BoardPixel i) : SV_Target {
    // Reversed depth, same near plane as the game's picture. Our own depth
    // orders all instances against one another without touching game depth.
    if (depth.Load(int3(int2(i.position.xy), 0)) > i.position.z * 1.001) discard;
    float3 n = i.normal * rsqrt(max(dot(i.normal, i.normal), 1e-8));
    float diffuse = 0.48 + 0.65 * saturate(dot(n, float3(-0.35, 0.87, 0.34)));
    return float4(i.colour * diffuse, 1);
}
)hlsl";

// Compile only on the first request. An unavailable stage must not interrupt
// a different plugin's world effects, including during a device reset.
struct BoardShaders {
    std::atomic<bool> started{}, ready{};
    ComPtr<ID3DBlob> vertex, pixel;
};
BoardShaders& board_shaders() {
    static auto* shaders = new BoardShaders;
    return *shaders;
}
void compile_boards() {
    auto& shaders = board_shaders();
    if (shaders.started.exchange(true)) return;
    try {
        std::thread([] {
            auto& stages = board_shaders();
            const auto compile = [](const char* entry, const char* target, ComPtr<ID3DBlob>& blob) {
                ComPtr<ID3DBlob> error;
                if (SUCCEEDED(D3DCompile(board_source, std::strlen(board_source), "board", nullptr, nullptr,
                                         entry, target, 0, 0, &blob, &error)) && blob) return true;
                logging::write(logging::Level::warning, logging::Channel::graphics,
                               error ? static_cast<const char*>(error->GetBufferPointer()) : "Board shader compilation failed.");
                return false;
            };
            if (compile("vs_board", "vs_5_0", stages.vertex) && compile("ps_board", "ps_5_0", stages.pixel))
                stages.ready.store(true);
        }).detach();
    } catch (...) {
        shaders.started.store(false);
    }
}

bool board_root(Shared& s) {
    auto& g = s.boards;
    if (g.root) return true;
    // Use just the world's depth view (slot 1 of the table used by begin_layers).
    D3D12_DESCRIPTOR_RANGE depth{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 1, 0, 1};
    std::array<D3D12_ROOT_PARAMETER, 4> parameters{};
    parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    parameters[0].DescriptorTable = {1, &depth};
    parameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    parameters[1].Constants = {1, 0, 28};
    parameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
    for (UINT i = 0; i < 2; ++i) {
        parameters[2 + i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
        parameters[2 + i].Descriptor.ShaderRegister = 8 + i;
        parameters[2 + i].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
    }
    D3D12_ROOT_SIGNATURE_DESC desc{};
    desc.NumParameters = static_cast<UINT>(parameters.size());
    desc.pParameters = parameters.data();
    ComPtr<ID3DBlob> blob, error;
    return SUCCEEDED(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &error)) && blob &&
           SUCCEEDED(s.device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&g.root)));
}

bool board_pipeline(Shared& s, UINT64 width, UINT height) {
    auto& g = s.boards;
    if (g.failed) return false;
    if (!g.pipeline || g.format != s.colour_format) {
        if (!board_root(s)) return false;
        const auto& vs = board_shaders().vertex;
        const auto& ps = board_shaders().pixel;
        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature = g.root.Get();
        desc.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
        desc.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
        desc.BlendState.RenderTarget[0].RenderTargetWriteMask =
            D3D12_COLOR_WRITE_ENABLE_RED | D3D12_COLOR_WRITE_ENABLE_GREEN | D3D12_COLOR_WRITE_ENABLE_BLUE;
        desc.SampleMask = UINT_MAX;
        desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        desc.RasterizerState.DepthClipEnable = TRUE;
        desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        desc.NumRenderTargets = 1;
        desc.RTVFormats[0] = s.colour_format;
        desc.SampleDesc.Count = 1;
        desc.DepthStencilState.DepthEnable = TRUE;
        desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
        desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_GREATER;
        desc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
        if (g.pipeline) retire(s, g.pipeline);
        g.pipeline.Reset();
        if (FAILED(s.device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&g.pipeline)))) return false;
        g.format = s.colour_format;
    }
    if (!g.view) {
        D3D12_DESCRIPTOR_HEAP_DESC heap{};
        heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
        heap.NumDescriptors = 1;
        if (FAILED(s.device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&g.view)))) return false;
    }
    if (!g.depth || g.depth->GetDesc().Width != width || g.depth->GetDesc().Height != height) {
        if (g.depth) retire(s, g.depth);
        g.depth.Reset();
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width = width;
        desc.Height = height;
        desc.DepthOrArraySize = desc.MipLevels = 1;
        desc.Format = DXGI_FORMAT_D32_FLOAT;
        desc.SampleDesc.Count = 1;
        desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL | D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE;
        D3D12_CLEAR_VALUE clear{};
        clear.Format = desc.Format;
        if (FAILED(s.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_DEPTH_WRITE,
                                                     &clear, IID_PPV_ARGS(&g.depth)))) return false;
        s.device->CreateDepthStencilView(g.depth.Get(), nullptr, g.view->GetCPUDescriptorHandleForHeapStart());
    }
    return true;
}

void draw_boards(Shared& s, ID3D12GraphicsCommandList* list, D3D12_CPU_DESCRIPTOR_HANDLE target,
                 D3D12_GPU_DESCRIPTOR_HANDLE table, UINT64 width, UINT height) noexcept {
    auto& g = s.boards;
    if (!board_models::drawing() || !board_shaders().ready.load() || !s.depth_view.camera_known || s.view[0] <= 0 || g.failed) return;
    try {
        const auto now = GetTickCount64();
        const auto instances = board_models::instances(g.frame, now);
        if (instances.empty()) return;
        if (!board_pipeline(s, width, height)) {
            g.failed = true;
            logging::write(logging::Level::warning, logging::Channel::graphics, "Board models unavailable. Keeping the game's boards.");
            return;
        }
        const auto dsv = g.view->GetCPUDescriptorHandleForHeapStart();
        list->OMSetRenderTargets(1, &target, FALSE, &dsv);
        list->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAG_DEPTH, 0, 0, 0, nullptr);
        list->SetPipelineState(g.pipeline.Get());
        list->SetGraphicsRootSignature(g.root.Get());
        list->SetGraphicsRootDescriptorTable(0, table);
        const float w = static_cast<float>(width), h = static_cast<float>(height);
        const D3D12_VIEWPORT viewport{0, 0, w, h, 0, 1};
        const D3D12_RECT scissor{0, 0, static_cast<LONG>(width), static_cast<LONG>(height)};
        list->RSSetViewports(1, &viewport);
        list->RSSetScissorRects(1, &scissor);
        const auto& m = s.depth_view.picture.camera;
        const auto focal = s.depth_view.picture.focal;
        const std::array<float, 16> camera{m[0], m[1], m[2], 2 * focal / w, m[3], m[4], m[5], 2 * focal / h,
                                           m[6], m[7], m[8], s.view[0], m[9], m[10], m[11], s.light_known ? s.light : 1.f};
        list->SetGraphicsRoot32BitConstants(1, 16, camera.data(), 0);
        for (const auto& instance : instances) {
            const auto& model = *instance.model;
            auto& buffer = g.meshes[instance.model];
            static_assert(offsetof(viewmodel::Vertex, colour) == 56);
            const auto bytes = model.vertices.size() * sizeof(viewmodel::Vertex);
            const auto indices = (bytes + 15) & ~std::size_t{15}; // raw buffer SRV alignment
            if (!buffer) {
                std::uint8_t* cpu{};
                if (!upload_buffer(s, indices + model.indices.size() * sizeof(std::uint32_t), buffer, &cpu)) {
                    buffer.Reset();
                    continue;
                }
                std::memcpy(cpu, model.vertices.data(), bytes);
                std::memcpy(cpu + indices, model.indices.data(), model.indices.size() * sizeof(std::uint32_t));
                buffer->Unmap(0, nullptr);
            }
            list->SetGraphicsRoot32BitConstants(1, 12, instance.deck.data(), 16);
            list->SetGraphicsRootShaderResourceView(2, buffer->GetGPUVirtualAddress());
            list->SetGraphicsRootShaderResourceView(3, buffer->GetGPUVirtualAddress() + indices);
            list->DrawInstanced(static_cast<UINT>(model.indices.size()), 1, 0, 0);
            board_models::drawn(instance, now);
        }
    } catch (...) {
        g.failed = true;
    }
}
