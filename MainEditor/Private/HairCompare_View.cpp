#include "HairCompare_View.h"

#include "Client_Constants.h"
#include "Animation.h"
#include "ContainerObject.h"
#include "EditorInstance.h"
#include "Editor_Manager.h"
#include "GameInstance.h"
#include "GameObject.h"
#include "Inspector.h"
#include "ModelCom.h"
#include "Mon_Simon_Hair.h"
#include "Monster_Part.h"
#include "PhysicsModifier.h"
#include "ChainModifier.h"
#include "PreviewObjectHelpers.h"
#include "RenderTarget.h"
#include "SkyBoxFlow.h"
#include "SkyCloudCard.h"
#include "TransformCom.h"
#include <fstream>
#include <iomanip>
#include <sstream>

NS_BEGIN(MainEditor)

namespace
{
    constexpr const char* kWindowTitle = "Hair Compare";
    constexpr int32 kMaxBuildRetries = 10;
    constexpr float kSuiteWarmupSeconds = 0.5f;   // clip held at frame 0, hair settles, not recorded
    constexpr float kSuiteLoops = 3.f;            // clip loops recorded per run
    constexpr float kSuiteHoldSeconds = 2.f;      // clip stopped, hair keeps simulating (settle)
    constexpr float kResidualWindowSeconds = 0.5f;
    constexpr float kReversalSpeed = 0.05f;       // rad/s; slower direction changes are not counted as reversals
    constexpr float kSettleSpeed = 0.1f;          // rad/s; tip below this in Hold counts as settled
    constexpr float kRadToDeg = 57.29577951f;

    ChainModifier::ChainModifierDesc* Verlet_DescOf(Client::Mon_Simon_Hair* hair)
    {
        ChainModifier* modifier = hair ? hair->Get_VerletComparisonModifier() : nullptr;
        return modifier ? static_cast<ChainModifier::ChainModifierDesc*>(modifier->Get_RuntimeReflectionTarget()) : nullptr;
    }

    PhysicsModifier::PhysicsModifierDesc* Physx_DescOf(Client::Mon_Simon_Hair* hair)
    {
        return hair ? static_cast<PhysicsModifier::PhysicsModifierDesc*>(hair->Get_RuntimeReflectionTarget()) : nullptr;
    }
    const Vec3 kSkyCloudLocalOffset = Vec3(28.f, 34.f, 82.f);
    bool g_isExclusivePreviewActive = false;

    // Picks a clip with visible head motion first so the comparison is readable without choosing one.
    int32 Find_DefaultAnimation(const vector<string>& names)
    {
        // Simon_Skill_2 is the agreed comparison clip; the keywords are only a fallback.
        for (size_t i = 0; i < names.size(); ++i)
        {
            if (names[i] == "Simon_Skill_2")
                return static_cast<int32>(i);
        }
        for (const char* keyword : { "Skill_2", "Run", "Walk", "Attack", "Combo", "Idle" })
        {
            for (size_t i = 0; i < names.size(); ++i)
            {
                if (names[i].find(keyword) != string::npos)
                    return static_cast<int32>(i);
            }
        }
        return names.empty() ? -1 : 0;
    }
}

HairCompare_View::HairCompare_View()
    : Editor_Window(L"Hair Compare")
{
}

HairCompare_View::~HairCompare_View()
{
    Release_Simons();
}

Shared<HairCompare_View> HairCompare_View::Create()
{
    return make_shared<HairCompare_View>();
}

bool HairCompare_View::Is_ExclusivePreviewActive()
{
    return g_isExclusivePreviewActive;
}

void HairCompare_View::Log_Status(const string& message)
{
    // Written next to MainEditor.exe so the build state can be checked without looking at the screen.
    _status = message;
    std::ofstream file(Get_OutputDirectory() / L"HairCompare_Status.txt", std::ios::app);
    if (file)
        file << message << "\n";
}

bool HairCompare_View::Build_Slot(SimonSlot& slot, bool useVerlet)
{
    const fs::path prefabPath =
        fs::path(GAME->Get_AssetRoot()) / Constants::Prefab::Monster_Dir / (string(Constants::Prefab::MB_Simon) + ".prefab.json");

    Log_Status(string(useVerlet ? "[chain] " : "[physx] ") + "prefab=" + prefabPath.string() +
        (fs::exists(prefabPath) ? " (exists)" : " (MISSING)"));

    slot.root = GAME->Instantiate_GameObjectJson(prefabPath);
    if (slot.root == nullptr)
    {
        _buildError = "MB_Simon prefab instantiate failed: " + prefabPath.string();
        return false;
    }

    PreviewObjectHelpers::Disable_PreviewAnimNotifyExecution(slot.root);
    PreviewObjectHelpers::Disable_PreviewBehaviorTreeExecution(slot.root);
    PreviewObjectHelpers::Prime_PreviewObject(slot.root);

    Shared<ContainerObject> container = dynamic_pointer_cast<ContainerObject>(slot.root);
    if (container == nullptr)
    {
        _buildError = "MB_Simon is not a ContainerObject.";
        return false;
    }

    slot.body = dynamic_cast<Client::Monster_Part*>(container->Get_PartObject(L"Part_Body"));
    slot.hair = dynamic_cast<Client::Mon_Simon_Hair*>(container->Get_PartObject(L"Part_Hair"));
    if (slot.body == nullptr || slot.hair == nullptr)
    {
        _buildError = "MB_Simon Part_Body or Part_Hair missing.";
        return false;
    }

    slot.hair->Set_VerletComparisonActive(useVerlet);
    Log_Status(string(useVerlet ? "[chain] " : "[physx] ") + "ok, verlet modifier " +
        (slot.hair->Get_VerletComparisonModifier() ? "ready" : "MISSING"));
    return true;
}

bool HairCompare_View::Build_Simons()
{
    Release_Simons();
    _buildAttempted = true;
    _buildError.clear();

    if (!Build_Slot(_chainSlot, true) || !Build_Slot(_physxSlot, false))
    {
        Log_Status("build failed (try " + std::to_string(_buildRetryCount + 1) + "): " + _buildError);
        Release_Simons();
        return false;
    }

    _animationNames.clear();
    if (const Shared<ModelCom> bodyModel = _physxSlot.body->Get_Model())
    {
        for (uint32 i = 0; i < static_cast<uint32>(bodyModel->Get_NumAnimations()); ++i)
        {
            const char* name = bodyModel->Get_AnimationName(i);
            _animationNames.emplace_back(name ? name : "");
        }
    }

    if (_animationIndex < 0 || _animationIndex >= static_cast<int32>(_animationNames.size()))
        _animationIndex = Find_DefaultAnimation(_animationNames);

    Place_Simons();
    if (_animationIndex >= 0)
        Apply_Animation(static_cast<uint32>(_animationIndex));

    string clipList;
    for (const string& name : _animationNames)
        clipList += name + " ";
    Log_Status("clips: " + clipList);
    Log_Status("built: " + std::to_string(_animationNames.size()) + " clips, playing " +
        (_animationIndex >= 0 ? _animationNames[_animationIndex] : string("(none)")));
    return true;
}

void HairCompare_View::Release_Simons()
{
    for (SimonSlot* slot : { &_chainSlot, &_physxSlot })
    {
        if (slot->root)
            PreviewObjectHelpers::Stop_AttachedPreviewEffects(slot->root);
        *slot = SimonSlot{};
    }
}

void HairCompare_View::Apply_Animation(uint32 animIndex)
{
    // Same clip from frame 0 on both bodies; both then advance by the same dt every frame.
    for (SimonSlot* slot : { &_chainSlot, &_physxSlot })
    {
        if (slot->body == nullptr)
            continue;
        slot->body->Set_Animation(animIndex, 0.f, true);
        slot->body->Play_Animation(0.f);
    }
    Reset_HairPoses();
}

void HairCompare_View::Reset_HairPoses()
{
    if (_chainSlot.hair)
        _chainSlot.hair->Reset_VerletComparisonPose();
    if (_physxSlot.hair)
        _physxSlot.hair->RuntimeResetPose();
}

void HairCompare_View::Place_Simons()
{
    // Camera sits on +Z looking at the origin (LookAtLH), so screen left is world +X.
    if (_chainSlot.root)
        _chainSlot.root->Get_Transform()->Set_WorldPosition(Vec3(_halfSpacing, 0.f, 0.f));
    if (_physxSlot.root)
        _physxSlot.root->Get_Transform()->Set_WorldPosition(Vec3(-_halfSpacing, 0.f, 0.f));
}

void HairCompare_View::Update_Slot(const SimonSlot& slot, float simDt, float animDt)
{
    // simDt drives the objects and the hair solvers; animDt only advances the clip
    // (0 while the measurement suite holds the pose to watch the hair settle).
    if (slot.root == nullptr)
        return;

    // Same order as PreviewObjectHelpers::Update_PreviewObject for battle monsters, without stepping the
    // level's PhysX scene: the hair PhysicsModifier simulates in its own scene inside Evaluate_Modifier.
    Shared<ContainerObject> container = dynamic_pointer_cast<ContainerObject>(slot.root);
    if (container == nullptr)
        return;

    container->Try_BeginPlay();
    container->Engine::ContainerObject::Priority_Update(simDt);
    PreviewObjectHelpers::Advance_MonsterPreviewAnimation(slot.root, animDt);
    container->Engine::ContainerObject::Update(simDt);
    PreviewObjectHelpers::Force_VisibleRecursive(slot.root);
    container->Engine::ContainerObject::Late_Update(simDt);
}

void HairCompare_View::Update_Camera()
{
    if (_camera == nullptr)
    {
        _camera = Editor_Camera_Free::Create(GAME->Get_Device(), GAME->Get_Context());
        if (_camera == nullptr)
            return;

        Editor_Camera_Free::EDITOR_CAMERA_DESC desc{};
        desc.eye = XMFLOAT4(0.f, 1.5f, 5.2f, 1.f);
        desc.at = XMFLOAT4(0.f, 1.15f, 0.f, 1.f);
        desc.fovy = XM_PIDIV4;
        desc.nearPlane = 0.1f;
        desc.farPlane = 200.f;
        desc.mouseSensor = 0.15f;
        desc.speedPerSec = 5.f;
        desc.degreePerSec = 180.f;
        if (FAILED(_camera->Initialize(&desc)))
        {
            _camera = nullptr;
            return;
        }
        _camera->Apply_EditorDesc(desc);
    }

    const float yaw = XMConvertToRadians(_cameraYawDeg);
    const float pitch = XMConvertToRadians(_cameraPitchDeg);
    const Vec3 target(0.f, _cameraTargetY, 0.f);
    const Vec3 eye(
        target.x + _cameraDistance * cosf(pitch) * sinf(yaw),
        target.y + _cameraDistance * sinf(pitch),
        target.z + _cameraDistance * cosf(pitch) * cosf(yaw));

    Shared<TransformCom> cameraTransform = _camera->Get_Transform();
    cameraTransform->Set_WorldPosition(eye);
    cameraTransform->LookAt(target);
}

void HairCompare_View::Ensure_RenderTarget()
{
    _previewWidth = max(1u, _previewWidth);
    _previewHeight = max(1u, _previewHeight);

    if (_renderTarget == nullptr)
    {
        _renderTarget = RenderTarget::Create(
            L"RenderTarget", GAME->Get_Device(), GAME->Get_Context(),
            _previewWidth, _previewHeight, DXGI_FORMAT_R8G8B8A8_UNORM, Vec4(0.15f, 0.15f, 0.18f, 1.f), true);
        return;
    }

    _renderTarget->Resize(_previewWidth, _previewHeight, DXGI_FORMAT_R8G8B8A8_UNORM, Vec4(0.15f, 0.15f, 0.18f, 1.f), true);
}

void HairCompare_View::Update(float timeDelta)
{
    UNREFERENCED_PARAMETER(timeDelta);
}

void HairCompare_View::Pre_Render()
{
    // State transitions go to HairCompare_Status.txt once each, so a stuck wait is visible from outside.
    auto logState = [&](const string& state)
    {
        if (state != _lastLoggedState)
        {
            _lastLoggedState = state;
            Log_Status("state: " + state);
        }
    };

    // MainEditor enters Play right after loading; the comparison runs on its own objects and camera,
    // so it does not wait for edit mode.
    if (!Is_Open())
        return;

    // The editor starts in the Loading level; build only after the edit level is up, then retry a few times.
    if (GAME->Current_LevelIndex() == ETOI(LevelType::Loading))
    {
        logState("waiting for level load");
        return;
    }
    logState("level " + std::to_string(GAME->Current_LevelIndex()));

    const bool isBuilt = _chainSlot.root != nullptr && _physxSlot.root != nullptr;
    if (!isBuilt)
    {
        _buildRetryTimer -= ImGui::GetIO().DeltaTime;
        if ((!_buildAttempted || _buildRetryTimer <= 0.f) && _buildRetryCount < kMaxBuildRetries)
        {
            Build_Simons();
            ++_buildRetryCount;
            _buildRetryTimer = 2.f;
        }
        if (_chainSlot.root == nullptr || _physxSlot.root == nullptr)
            return;
    }

    // HairCompare_RunSuite.flag next to the exe starts the suite once without any UI input.
    if (!_autoSuiteChecked)
    {
        _autoSuiteChecked = true;
        std::error_code ec;
        const fs::path flagPath = Get_OutputDirectory() / L"HairCompare_RunSuite.flag";
        if (fs::exists(flagPath, ec))
        {
            fs::remove(flagPath, ec);
            Start_Suite();
        }
    }

    Update_Camera();
    Ensure_RenderTarget();
    if (_camera == nullptr || _renderTarget == nullptr)
    {
        Log_Status(_camera == nullptr ? "camera create failed" : "render target create failed");
        return;
    }

    const Matrix savedView = *GAME->Get_Transform(D3DTS::View);
    const Matrix savedProj = *GAME->Get_Transform(D3DTS::Proj);
    const Shared<Camera> savedActiveCamera = GAME->Get_ActiveCamera();
    const uint32 savedViewportWidth = GAME->Get_ViewportWidth();
    const uint32 savedViewportHeight = GAME->Get_ViewportHeight();
    vector<LIGHT_DESC> savedLightDescs{};
    GAME->Get_LightDescs(savedLightDescs);
    const bool wasPlayerInputBlocked = GAME->Is_PlayerInputBlocked();

    EDITOR->Apply_PreviewViewportSizeImmediate(_previewWidth, _previewHeight);
    GAME->Bind_BackBuffer();
    if (FAILED(GAME->Clear_Buffers(Vec4(0.f, 0.f, 0.f, 1.f))))
    {
        EDITOR->Apply_PreviewViewportSizeImmediate(savedViewportWidth, savedViewportHeight);
        return;
    }

    const Matrix view = _camera->Get_ViewMatrix();
    const float aspect = static_cast<float>(_previewWidth) / static_cast<float>(max(1u, _previewHeight));
    const Matrix proj = XMMatrixPerspectiveFovLH(_camera->Get_FovY(), aspect, _camera->Get_Near(), _camera->Get_Far());

    GAME->Change_ActiveCamera(_camera);
    GAME->Set_Transform(D3DTS::View, const_cast<Matrix&>(view));
    GAME->Set_Transform(D3DTS::Proj, const_cast<Matrix&>(proj));
    GAME->UpdateFrustum(view, proj);

    vector<LIGHT_DESC> lights{};
    LIGHT_DESC keyLight{};
    keyLight.type = LightType::Directional;
    keyLight.direction = Vec4(0.35f, -1.f, -0.45f, 0.f);
    keyLight.diffuse = Vec4(0.6f, 0.6f, 0.6f, 1.f);
    keyLight.ambient = Vec4(0.16f, 0.16f, 0.16f, 1.f);
    keyLight.specular = Vec4(0.18f, 0.18f, 0.18f, 1.f);
    lights.push_back(keyLight);
    LIGHT_DESC fillLight{};
    fillLight.type = LightType::Directional;
    fillLight.direction = Vec4(-0.4f, -0.25f, 0.8f, 0.f);
    fillLight.diffuse = Vec4(0.2f, 0.2f, 0.22f, 1.f);
    fillLight.ambient = Vec4(0.04f, 0.04f, 0.04f, 1.f);
    fillLight.specular = Vec4(0.05f, 0.05f, 0.05f, 1.f);
    lights.push_back(fillLight);
    GAME->Set_Lights(lights);
    GAME->Set_PlayerInputBlocked(true);

    // Both Simons get the identical dt so animation time and solver input match frame for frame.
    const float frameDt = min(ImGui::GetIO().DeltaTime, 1.f / 30.f);
    float simDt = 0.f;
    float animDt = 0.f;
    if (_suiteIndex >= 0)
    {
        // Suite: fixed dt per run, independent of the editor frame time.
        if (_suiteNeedsStart)
            Start_SuiteRun();
        const SuiteRun& run = _suiteRuns[static_cast<size_t>(_suiteIndex)];
        simDt = run.dt;
        if (_suitePhase == SuitePhase::Play)
            animDt = (std::min)(run.dt, (std::max)(0.f, kSuiteLoops * _clipSeconds - 1.e-4f - _animTime));
    }
    else
    {
        constexpr float kFixedSteps[] = { 0.f, 1.f / 30.f, 1.f / 60.f, 1.f / 120.f };
        const float baseDt = (_fixedStepIndex > 0 && _fixedStepIndex < 4) ? kFixedSteps[_fixedStepIndex] : frameDt;
        simDt = _isPaused ? 0.f : baseDt * _playSpeed;
        animDt = simDt;
    }

    if (_showSky)
    {
        Ensure_Backdrop();
        Update_Backdrop(frameDt);
    }

    GAME->Backup_RenderGroup();
    if (_showSky)
        Late_Update_Backdrop(frameDt);
    Place_Simons();
    Update_Slot(_chainSlot, simDt, animDt);
    Update_Slot(_physxSlot, simDt, animDt);
    if (_suiteIndex >= 0)
        Record_SuiteFrame(simDt, animDt);
    if (_positionLogFrames < 2)
    {
        Log_SlotPositions(_positionLogFrames == 0 ? "first frame" : "second frame");
        ++_positionLogFrames;
    }
    GAME->Draw_RendererOnly(true);
    GAME->Restore_RenderGroup();
    Ensure_GridResources();
    Draw_Grid();
    EDITOR->Capture_BackBuffer_ToRenderTarget(_renderTarget);

    GAME->Set_Lights(savedLightDescs);
    GAME->Set_PlayerInputBlocked(wasPlayerInputBlocked);
    GAME->Bind_BackBuffer();
    if (savedActiveCamera != nullptr)
        GAME->Change_ActiveCamera(savedActiveCamera);
    GAME->Set_Transform(D3DTS::View, const_cast<Matrix&>(savedView));
    GAME->Set_Transform(D3DTS::Proj, const_cast<Matrix&>(savedProj));
    GAME->UpdateFrustum(savedView, savedProj);
    EDITOR->Apply_PreviewViewportSizeImmediate(savedViewportWidth, savedViewportHeight);
}

void HairCompare_View::Render()
{
    g_isExclusivePreviewActive = false;
    if (!Is_Open())
        return;

    if (_dockOnFirstRender)
    {
        // Take the main dockspace's central node (Scene/Game tabs) so the comparison is the first thing on screen.
        _dockOnFirstRender = false;
        if (const ImGuiDockNode* centralNode = ImGui::DockBuilderGetCentralNode(Editor_Manager::Get_MainDockSpaceId()))
            ImGui::SetNextWindowDockID(centralNode->ID, ImGuiCond_Always);
        _focusFrames = 10;
    }
    if (_focusFrames > 0)
    {
        ImGui::SetNextWindowFocus();
        --_focusFrames;
    }

    bool isOpen = Is_Open();
    _isVisible = false;
    if (ImGui::Begin(kWindowTitle, &isOpen, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse))
    {
        _isVisible = true;
        _isFocused = ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows);
        g_isExclusivePreviewActive = true;

        if (ImGui::BeginTable("HairCompareLayout", 2, ImGuiTableFlags_Resizable | ImGuiTableFlags_BordersInnerV))
        {
            ImGui::TableSetupColumn("Controls", ImGuiTableColumnFlags_WidthFixed, 300.f);
            ImGui::TableSetupColumn("Preview", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            Draw_ControlPanel();
            ImGui::TableSetColumnIndex(1);
            Draw_Preview();
            ImGui::EndTable();
        }
    }
    ImGui::End();
    Set_Open(isOpen);
}

void HairCompare_View::Log_SlotPositions(const char* when)
{
    auto describe = [](const char* name, const SimonSlot& slot)
    {
        string text = name;
        if (slot.root && slot.root->Get_Transform())
        {
            const Vec3 rootPos = slot.root->Get_Transform()->Get_WorldPosition();
            text += " root=(" + std::to_string(rootPos.x) + "," + std::to_string(rootPos.y) + "," + std::to_string(rootPos.z) + ")";
        }
        if (slot.body)
        {
            const Matrix& bodyWorld = slot.body->Get_CombinedWorldMatrix();
            text += " body=(" + std::to_string(bodyWorld._41) + "," + std::to_string(bodyWorld._42) + "," + std::to_string(bodyWorld._43) + ")";
        }
        return text;
    };
    Log_Status(string("positions ") + when + ": " + describe("chain", _chainSlot) + " | " + describe("physx", _physxSlot));
}

void HairCompare_View::Ensure_Backdrop()
{
    if (_skyBox != nullptr)
        return;

    // Same sky dome and cloud card the Animation view uses for its SkyBox backdrop.
    Shared<Client::SkyBoxFlow> skyBoxPrototype = Client::SkyBoxFlow::Create(GAME->Get_Device(), GAME->Get_Context());
    if (skyBoxPrototype == nullptr)
        return;

    Client::SkyBoxFlow::SKYBOXFLOW_DESC skyBoxDesc{};
    _skyBox = dynamic_pointer_cast<Client::SkyBoxFlow>(skyBoxPrototype->Clone(&skyBoxDesc));
    if (_skyBox != nullptr)
        _skyBox->Set_Visible(true);

    _skyCloudCards.clear();
    Shared<Client::SkyCloudCard> skyCloudPrototype = Client::SkyCloudCard::Create(GAME->Get_Device(), GAME->Get_Context());
    if (skyCloudPrototype == nullptr)
        return;

    Client::SkyCloudCard::SKYCLOUDCARD_DESC cloudDesc{};
    cloudDesc.modelTag = TEXT("Model_Cloud_Mesh");
    cloudDesc.shaderTag = TEXT("Shader_SkyCloudCard");
    cloudDesc.cloudTextureTag = TEXT("Texture_T_Cloud_13_H");
    cloudDesc.position = kSkyCloudLocalOffset;
    cloudDesc.rotation = Vec3(-4.763f, -119.267f, -349.155f);
    cloudDesc.scale = Vec3(1.5f, 0.9f, 0.9f);

    Shared<Client::SkyCloudCard> skyCloudCard = dynamic_pointer_cast<Client::SkyCloudCard>(skyCloudPrototype->Clone(&cloudDesc));
    if (skyCloudCard != nullptr)
    {
        skyCloudCard->Set_Visible(true);
        _skyCloudCards.push_back(skyCloudCard);
    }
}

void HairCompare_View::Update_Backdrop(float timeDelta)
{
    if (_skyBox == nullptr)
        return;

    if (_camera != nullptr && _camera->Get_Transform() != nullptr)
    {
        const Vec3 cameraPos = _camera->Get_Transform()->Get_WorldPosition();
        for (const Shared<Client::SkyCloudCard>& card : _skyCloudCards)
        {
            if (card && card->Get_Transform())
                card->Get_Transform()->Set_WorldPosition(cameraPos + kSkyCloudLocalOffset);
        }
    }

    if (!_skyBegunPlay)
    {
        _skyBox->Try_BeginPlay();
        for (const Shared<Client::SkyCloudCard>& card : _skyCloudCards)
        {
            if (card)
                card->Try_BeginPlay();
        }
        _skyBegunPlay = true;
    }

    _skyBox->Set_Visible(true);
    _skyBox->Priority_Update(timeDelta);
    _skyBox->Update(timeDelta);
    for (const Shared<Client::SkyCloudCard>& card : _skyCloudCards)
    {
        if (card == nullptr)
            continue;
        card->Set_Visible(true);
        card->Priority_Update(timeDelta);
        card->Update(timeDelta);
    }
}

void HairCompare_View::Late_Update_Backdrop(float timeDelta)
{
    if (_skyBox)
        _skyBox->Late_Update(timeDelta);
    for (const Shared<Client::SkyCloudCard>& card : _skyCloudCards)
    {
        if (card)
            card->Late_Update(timeDelta);
    }
}

void HairCompare_View::Ensure_GridResources()
{
    if (_gridBatch && _gridEffect && _gridInputLayout && _gridDepthState)
        return;

    static constexpr D3D11_INPUT_ELEMENT_DESC kGridInputElements[] =
    {
        { "SV_Position", 0, DXGI_FORMAT_R32G32B32_FLOAT,    0, 0,  D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "COLOR",       0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 },
    };

    _gridBatch = make_shared<DirectX::PrimitiveBatch<DirectX::VertexPositionColor>>(GAME->Get_Context().Get());
    _gridEffect = make_shared<DirectX::BasicEffect>(GAME->Get_Device().Get());
    _gridEffect->SetVertexColorEnabled(true);

    const void* shaderByteCode = nullptr;
    size_t shaderByteCodeLength = 0;
    _gridEffect->GetVertexShaderBytecode(&shaderByteCode, &shaderByteCodeLength);

    D3D11_DEPTH_STENCIL_DESC depthDesc{};
    depthDesc.DepthEnable = TRUE;
    depthDesc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    depthDesc.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;

    if (FAILED(GAME->Get_Device()->CreateInputLayout(kGridInputElements, static_cast<UINT>(_countof(kGridInputElements)),
            shaderByteCode, shaderByteCodeLength, _gridInputLayout.ReleaseAndGetAddressOf())) ||
        FAILED(GAME->Get_Device()->CreateDepthStencilState(&depthDesc, _gridDepthState.ReleaseAndGetAddressOf())))
    {
        _gridBatch.reset();
        _gridEffect.reset();
        _gridInputLayout.Reset();
        _gridDepthState.Reset();
    }
}

void HairCompare_View::Draw_Grid() const
{
    if (!_showGrid || !_gridBatch || !_gridEffect || !_gridInputLayout || !_gridDepthState)
        return;

    ComPtr<Context> context = GAME->Get_Context();
    if (context == nullptr)
        return;

    // Floor grid at y = 0 drawn after the scene, depth-tested so the Simons' feet stay in front.
    _gridEffect->SetWorld(Matrix::Identity);
    _gridEffect->SetView(*GAME->Get_Transform(D3DTS::View));
    _gridEffect->SetProjection(*GAME->Get_Transform(D3DTS::Proj));

    ID3D11GeometryShader* nullGeometryShader = nullptr;
    context->GSSetShader(nullGeometryShader, nullptr, 0);
    ID3D11ShaderResourceView* nullSRVs[1] = { nullptr };
    context->PSSetShaderResources(0, 1, nullSRVs);
    context->RSSetState(nullptr);
    context->IASetInputLayout(_gridInputLayout.Get());
    context->OMSetDepthStencilState(_gridDepthState.Get(), 0);
    context->OMSetBlendState(nullptr, nullptr, 0xffffffff);
    _gridEffect->Apply(context.Get());

    _gridBatch->Begin();
    constexpr int gridDivs = 40;
    constexpr float gridHalfExtent = 20.f;
    const float step = (gridHalfExtent * 2.f) / static_cast<float>(gridDivs);
    const XMVECTOR gridColor = XMVectorSet(0.58f, 0.58f, 0.62f, 1.f);
    const XMVECTOR xAxisColor = XMVectorSet(0.95f, 0.32f, 0.32f, 1.f);
    const XMVECTOR zAxisColor = XMVectorSet(0.28f, 0.72f, 1.f, 1.f);
    for (int i = 0; i <= gridDivs; ++i)
    {
        const float offset = -gridHalfExtent + step * static_cast<float>(i);
        const bool isAxis = fabsf(offset) < 0.0001f;
        _gridBatch->DrawLine(
            DirectX::VertexPositionColor(Vec3(-gridHalfExtent, 0.f, offset), isAxis ? zAxisColor : gridColor),
            DirectX::VertexPositionColor(Vec3(gridHalfExtent, 0.f, offset), isAxis ? zAxisColor : gridColor));
        _gridBatch->DrawLine(
            DirectX::VertexPositionColor(Vec3(offset, 0.f, -gridHalfExtent), isAxis ? xAxisColor : gridColor),
            DirectX::VertexPositionColor(Vec3(offset, 0.f, gridHalfExtent), isAxis ? xAxisColor : gridColor));
    }
    _gridBatch->End();
}

void HairCompare_View::Draw_ControlPanel()
{
    if (!ImGui::BeginChild("HairCompareControls", ImVec2(0.f, 0.f), false))
    {
        ImGui::EndChild();
        return;
    }

    if (!_buildError.empty())
        ImGui::TextColored(ImVec4(1.f, 0.45f, 0.4f, 1.f), "%s", _buildError.c_str());

    if (!_status.empty())
        ImGui::TextWrapped("Status: %s", _status.c_str());

    if (ImGui::Button("Rebuild Simons", ImVec2(-FLT_MIN, 0.f)))
    {
        _buildRetryCount = 0;
        Build_Simons();
    }

    if (_chainSlot.root == nullptr || _physxSlot.root == nullptr)
    {
        ImGui::EndChild();
        return;
    }

    ImGui::SeparatorText("Playback");
    const char* currentName = (_animationIndex >= 0 && _animationIndex < static_cast<int32>(_animationNames.size()))
        ? _animationNames[_animationIndex].c_str() : "(none)";
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::BeginCombo("##HairCompareClip", currentName))
    {
        for (int32 i = 0; i < static_cast<int32>(_animationNames.size()); ++i)
        {
            const bool isSelected = i == _animationIndex;
            if (ImGui::Selectable(_animationNames[i].c_str(), isSelected))
            {
                _animationIndex = i;
                Apply_Animation(static_cast<uint32>(i));
            }
            if (isSelected)
                ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }

    if (ImGui::Button(_isPaused ? "Play" : "Pause", ImVec2(90.f, 0.f)))
        _isPaused = !_isPaused;
    ImGui::SameLine();
    if (ImGui::Button("Restart", ImVec2(90.f, 0.f)) && _animationIndex >= 0)
        Apply_Animation(static_cast<uint32>(_animationIndex));
    ImGui::SameLine();
    if (ImGui::Button("Reset Hair", ImVec2(-FLT_MIN, 0.f)))
        Reset_HairPoses();
    ImGui::SliderFloat("Speed", &_playSpeed, 0.05f, 2.f, "%.2fx");
    const char* stepNames[] = { "Editor dt", "1/30", "1/60", "1/120" };
    ImGui::Combo("Fixed dt", &_fixedStepIndex, stepNames, 4);

    ImGui::SeparatorText("Measurement");
    if (_suiteIndex >= 0)
    {
        const SuiteRun& run = _suiteRuns[static_cast<size_t>(_suiteIndex)];
        const char* phaseName = _suitePhase == SuitePhase::Warmup ? "warmup" : (_suitePhase == SuitePhase::Play ? "play" : "hold");
        ImGui::Text("Run %d/%d  %s  (%s)", _suiteIndex + 1, static_cast<int32>(_suiteRuns.size()), run.name.c_str(), phaseName);
        if (ImGui::Button("Stop Suite", ImVec2(-FLT_MIN, 0.f)))
            Stop_Suite("stopped from panel");
    }
    else if (ImGui::Button("Run Suite (A/B/C + frame rate)", ImVec2(-FLT_MIN, 0.f)))
    {
        Start_Suite();
    }
    ImGui::SliderFloat("Spacing", &_halfSpacing, 0.4f, 4.f, "%.2f");

    ImGui::SeparatorText("Camera");
    ImGui::SliderFloat("Yaw", &_cameraYawDeg, -180.f, 180.f, "%.0f deg");
    ImGui::SliderFloat("Pitch", &_cameraPitchDeg, -30.f, 60.f, "%.0f deg");
    ImGui::SliderFloat("Distance", &_cameraDistance, 1.5f, 20.f, "%.1f");
    ImGui::SliderFloat("Target Y", &_cameraTargetY, 0.f, 2.5f, "%.2f");
    ImGui::TextDisabled("Preview: drag = orbit, wheel = zoom");
    ImGui::Checkbox("Sky", &_showSky);
    ImGui::SameLine();
    ImGui::Checkbox("Grid", &_showGrid);

    ImGui::SeparatorText("Chain (Verlet)");
    ChainModifier* verletModifier = _chainSlot.hair->Get_VerletComparisonModifier();
    void* verletTarget = verletModifier ? verletModifier->Get_RuntimeReflectionTarget() : nullptr;
    const ClassReflectionInfo* verletInfo = verletModifier ? verletModifier->Get_RuntimeReflectionInfo() : nullptr;
    if (verletTarget != nullptr && verletInfo != nullptr)
    {
        auto* verletDesc = static_cast<ChainModifier::ChainModifierDesc*>(verletTarget);
        ImGui::Checkbox("Q1 Prev Shift", &verletDesc->runtime.experimentShiftPrevByCorrection);
        ImGui::SameLine();
        ImGui::Checkbox("Q2 Relength", &verletDesc->runtime.experimentRelengthAfterBend);

        if (ImGui::TreeNode("Verlet Parameters"))
        {
            const Shared<ModelCom> hairModel = _chainSlot.hair->Get_Model();
            for (const PropertyInfo& property : verletInfo->properties)
            {
                if (Inspector::Draw_ReflectionProperty(verletInfo->className, verletTarget, property))
                    verletModifier->On_RuntimeReflectionChanged(hairModel.get(), property);
            }
            ImGui::TreePop();
        }
    }
    else
    {
        ImGui::TextDisabled("Verlet modifier not ready.");
    }

    ImGui::EndChild();
}

bool HairCompare_View::Project_ToPreview(const Vec3& worldPosition, const ImVec2& previewPos, const ImVec2& previewSize, ImVec2& outScreen) const
{
    if (_camera == nullptr)
        return false;

    const Matrix view = _camera->Get_ViewMatrix();
    const float aspect = previewSize.x / max(1.f, previewSize.y);
    const Matrix proj = XMMatrixPerspectiveFovLH(_camera->Get_FovY(), aspect, _camera->Get_Near(), _camera->Get_Far());
    const XMVECTOR clip = XMVector4Transform(XMVectorSet(worldPosition.x, worldPosition.y, worldPosition.z, 1.f), view * proj);
    const float w = XMVectorGetW(clip);
    if (w <= 0.001f)
        return false;

    const float ndcX = XMVectorGetX(clip) / w;
    const float ndcY = XMVectorGetY(clip) / w;
    outScreen = ImVec2(previewPos.x + (ndcX * 0.5f + 0.5f) * previewSize.x, previewPos.y + (0.5f - ndcY * 0.5f) * previewSize.y);
    return true;
}

void HairCompare_View::Draw_Preview()
{
    ImVec2 previewSize = ImGui::GetContentRegionAvail();
    previewSize.x = max(previewSize.x, 1.f);
    previewSize.y = max(previewSize.y, 1.f);
    _previewWidth = static_cast<uint32>(previewSize.x);
    _previewHeight = static_cast<uint32>(previewSize.y);

    const ImVec2 previewPos = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("HairComparePreviewCanvas", previewSize, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
    _isPreviewHovered = ImGui::IsItemHovered();

    if (ImGui::IsItemActive())
    {
        const ImVec2 delta = ImGui::GetIO().MouseDelta;
        _cameraYawDeg = std::clamp(_cameraYawDeg - delta.x * 0.3f, -180.f, 180.f);
        _cameraPitchDeg = std::clamp(_cameraPitchDeg + delta.y * 0.3f, -30.f, 60.f);
    }
    if (_isPreviewHovered && ImGui::GetIO().MouseWheel != 0.f)
        _cameraDistance = std::clamp(_cameraDistance - ImGui::GetIO().MouseWheel * 0.4f, 1.5f, 20.f);

    ImDrawList* drawList = ImGui::GetWindowDrawList();
    ID3D11ShaderResourceView* srv = _renderTarget ? _renderTarget->Get_SRV() : nullptr;
    if (srv != nullptr && _chainSlot.root != nullptr)
    {
        drawList->AddImage(static_cast<ImTextureID>(reinterpret_cast<intptr_t>(srv)), previewPos,
            ImVec2(previewPos.x + previewSize.x, previewPos.y + previewSize.y));
    }
    else
    {
        drawList->AddRectFilled(previewPos, ImVec2(previewPos.x + previewSize.x, previewPos.y + previewSize.y), IM_COL32(34, 38, 44, 255));
        drawList->AddText(ImVec2(previewPos.x + 12.f, previewPos.y + 12.f), IM_COL32(210, 216, 224, 255), "Hair compare preview is not ready.");
        return;
    }

    string chainLabel = "Chain (Verlet)";
    if (const auto* desc = Verlet_DescOf(_chainSlot.hair))
    {
        chainLabel += desc->runtime.experimentShiftPrevByCorrection ? "  Q1 on" : "  Q1 off";
        chainLabel += desc->runtime.experimentRelengthAfterBend ? "  Q2 on" : "  Q2 off";
    }

    // Labels follow each Simon on screen, so they stay correct when the camera orbits behind them.
    auto drawTag = [&](const Vec3& worldPosition, const char* text)
    {
        ImVec2 screen{};
        if (!Project_ToPreview(worldPosition, previewPos, previewSize, screen))
            return;
        const ImVec2 textSize = ImGui::CalcTextSize(text);
        const ImVec2 textPos(screen.x - textSize.x * 0.5f, max(previewPos.y + 8.f, screen.y - textSize.y));
        drawList->AddRectFilled(ImVec2(textPos.x - 8.f, textPos.y - 5.f), ImVec2(textPos.x + textSize.x + 8.f, textPos.y + textSize.y + 5.f), IM_COL32(0, 0, 0, 170), 4.f);
        drawList->AddText(textPos, IM_COL32(240, 240, 240, 255), text);
    };
    drawTag(Vec3(_halfSpacing, 2.35f, 0.f), chainLabel.c_str());
    drawTag(Vec3(-_halfSpacing, 2.35f, 0.f), "PhysX");
}

fs::path HairCompare_View::Get_OutputDirectory() const
{
    // Next to MainEditor.exe, so results can be read without looking at the screen.
    wchar_t modulePath[MAX_PATH]{};
    GetModuleFileNameW(nullptr, modulePath, MAX_PATH);
    return fs::path(modulePath).parent_path();
}

void HairCompare_View::Compute_ModelPositions(const ModelCom& model, const vector<Matrix>* locals, vector<Vec3>& outPositions)
{
    // Model-space joint positions from bone locals (combined = local * parentCombined), parent first.
    // The same routine runs on the solved locals and on the bind locals, so both sides share one frame.
    const uint32 numBones = static_cast<uint32>(model.Get_NumBones());
    vector<Matrix> combined(numBones, Matrix::Identity);
    vector<uint8> isDone(numBones, 0);
    uint32 doneCount = 0;
    for (uint32 pass = 0; pass < numBones && doneCount < numBones; ++pass)
    {
        for (uint32 i = 0; i < numBones; ++i)
        {
            if (isDone[i])
                continue;
            const int32 parent = model.Get_BoneParentIndex(i);
            if (parent >= 0 && (parent >= static_cast<int32>(numBones) || !isDone[static_cast<uint32>(parent)]))
                continue;
            const Matrix& local = (locals && locals->size() == numBones) ? (*locals)[i] : model.Get_BoneLocalMatrix(i);
            combined[i] = parent >= 0 ? local * combined[static_cast<uint32>(parent)] : local;
            isDone[i] = 1;
            ++doneCount;
        }
    }

    outPositions.resize(numBones);
    for (uint32 i = 0; i < numBones; ++i)
        outPositions[i] = combined[i].Translation();
}

bool HairCompare_View::Collect_StrandBones()
{
    // Tip and middle joint of each Simon_Strand_Hair_NN_k chain (same hair mesh on both Simons).
    _strandBones.clear();
    const Shared<ModelCom> model = _chainSlot.hair ? _chainSlot.hair->Get_Model() : nullptr;
    if (model == nullptr)
        return false;

    for (int32 strand = 1; strand <= 15; ++strand)
    {
        vector<int32> bones{};
        for (int32 k = 1; k <= 64; ++k)
        {
            char name[64]{};
            sprintf_s(name, "Simon_Strand_Hair_%02d_%d", strand, k);
            const int32 index = model->Get_BoneIndex(name);
            if (index < 0)
                break;
            bones.push_back(index);
        }
        if (bones.empty())
            continue;

        StrandBones strandBones{};
        strandBones.tip = bones.back();
        strandBones.tipParent = model->Get_BoneParentIndex(static_cast<uint32>(strandBones.tip));
        strandBones.mid = bones[(bones.size() - 1) / 2];
        strandBones.midParent = model->Get_BoneParentIndex(static_cast<uint32>(strandBones.mid));
        if (strandBones.tipParent < 0 || strandBones.midParent < 0)
            continue;
        _strandBones.push_back(strandBones);
    }
    return !_strandBones.empty();
}

void HairCompare_View::Start_Suite()
{
    if (_chainSlot.hair == nullptr || _physxSlot.hair == nullptr)
        return;

    auto* verletDesc = Verlet_DescOf(_chainSlot.hair);
    auto* physxDesc = Physx_DescOf(_physxSlot.hair);
    if (verletDesc == nullptr || physxDesc == nullptr)
    {
        Log_Status("suite: modifier desc missing");
        return;
    }
    if (!_suiteDefaultsCaptured)
    {
        // Preset values as built from ChainModifierPreset; every run starts from these.
        _defaultVerletDamping = verletDesc->motion.damping;
        _defaultVerletIterations = verletDesc->motion.solverIterations;
        _defaultVerletTargetFrameRate = verletDesc->runtime.targetFrameRate;
        _defaultPhysxDamping = physxDesc->releaseInertiaDamping;
        _defaultPhysxIterations = physxDesc->solverIterations;
        _suiteDefaultsCaptured = true;
    }
    if (!Collect_StrandBones())
    {
        Log_Status("suite: Simon_Strand_Hair bones not found");
        return;
    }

    _suiteRuns.clear();
    auto add = [&](const char* name, const char* experiment, float dt) -> SuiteRun&
    {
        SuiteRun run{};
        run.name = name;
        run.experiment = experiment;
        run.dt = dt;
        _suiteRuns.push_back(run);
        return _suiteRuns.back();
    };

    // A + B: preset Verlet vs PhysX, then the two Verlet fixes the AI suggested (Q1, Q2) one by one.
    add("AB0_base", "A/B", 1.f / 60.f);
    add("B1_Q1", "B", 1.f / 60.f).q1 = true;
    add("B2_Q2", "B", 1.f / 60.f).q2 = true;
    {
        SuiteRun& run = add("B3_Q1Q2", "B", 1.f / 60.f);
        run.q1 = true;
        run.q2 = true;
    }

    // C: damping x solver iterations. Verlet and PhysX change together (row i, column j) so one run covers both.
    // ChainModifier preset damping is 0.72; one step of 0.12 each side (tip scale 1.08 keeps 0.84 under 1).
    const float verletDampings[3] = { _defaultVerletDamping - 0.12f, _defaultVerletDamping, _defaultVerletDamping + 0.12f };
    const float physxDampings[3] = { _defaultPhysxDamping * 0.5f, _defaultPhysxDamping, (std::min)(_defaultPhysxDamping * 1.5f, 0.95f) };
    const int32 verletIterations[3] = { 1, static_cast<int32>(_defaultVerletIterations), 16 };
    const int32 physxIterations[3] = { 1, static_cast<int32>(_defaultPhysxIterations), 16 };
    for (int32 i = 0; i < 3; ++i)
    {
        for (int32 j = 0; j < 3; ++j)
        {
            char name[32]{};
            sprintf_s(name, "C_d%d_it%d", i, j);
            SuiteRun& run = add(name, "C", 1.f / 60.f);
            run.verletDamping = verletDampings[i];
            run.verletIterations = verletIterations[j];
            run.physxDamping = physxDampings[i];
            run.physxIterations = physxIterations[j];
        }
    }

    // Frame rate: preset values, only dt changes.
    add("F_30", "F", 1.f / 30.f);
    add("F_60", "F", 1.f / 60.f);
    add("F_120", "F", 1.f / 120.f);

    const fs::path outputDirectory = Get_OutputDirectory();
    _framesFile.close();
    _framesFile.open(outputDirectory / L"HairCompare_SuiteFrames.csv", std::ios::trunc);
    _framesFile << std::fixed << std::setprecision(5);
    _framesFile << "run,solver,phase,frame,runTime,phaseTime,tipAngleMeanDeg,tipAngleMaxDeg,tipJitterRmsDeg,tipAccelRmsRadS2,"
                   "tipSpeedMaxRadS,reversals,midAngleMeanDeg,midJitterRmsDeg,lenErrMeanPct,lenErrMaxPct,evalMs\n";

    std::ofstream summary(outputDirectory / L"HairCompare_Summary.csv", std::ios::trunc);
    summary << "run,experiment,dt,solver,q1,q2,damping,iterationsSet,iterationsPerFrame,playFrames,playSeconds,"
               "tipAngleMeanDeg,tipAnglePeakDeg,tipSpeedMeanRadS,tipJitterRmsDeg,tipAccelRmsRadS2,reversalsPerStrandSec,"
               "midJitterRmsDeg,lenErrMeanPct,lenErrMaxPct,evalMsMean,evalMsMax,settleSec,residualAngleDeg\n";

    _suiteIndex = 0;
    _suiteNeedsStart = true;
    Log_Status("suite: start, " + std::to_string(_suiteRuns.size()) + " runs, " + std::to_string(_strandBones.size()) + " strands");
}

void HairCompare_View::Apply_SuiteRunSettings(const SuiteRun& run)
{
    if (auto* verletDesc = Verlet_DescOf(_chainSlot.hair))
    {
        verletDesc->runtime.experimentShiftPrevByCorrection = run.q1;
        verletDesc->runtime.experimentRelengthAfterBend = run.q2;
        verletDesc->motion.damping = run.verletDamping >= 0.f ? run.verletDamping : _defaultVerletDamping;
        verletDesc->motion.solverIterations = run.verletIterations > 0 ? static_cast<uint32>(run.verletIterations) : _defaultVerletIterations;
    }
    if (auto* physxDesc = Physx_DescOf(_physxSlot.hair))
    {
        physxDesc->releaseInertiaDamping = run.physxDamping >= 0.f ? run.physxDamping : _defaultPhysxDamping;
        physxDesc->solverIterations = run.physxIterations > 0 ? static_cast<uint32>(run.physxIterations) : _defaultPhysxIterations;
    }
    // Rebuild recreates the PhysX bodies, so body damping and solver counts take the new values.
    if (_physxSlot.hair)
        _physxSlot.hair->RuntimeRebuild();
    if (_chainSlot.hair)
        _chainSlot.hair->Reset_VerletComparisonPose();
}

void HairCompare_View::Start_SuiteRun()
{
    _suiteNeedsStart = false;
    const SuiteRun& run = _suiteRuns[static_cast<size_t>(_suiteIndex)];
    Apply_SuiteRunSettings(run);

    // Simons already stand at +-spacing since the build, so no owner jump reaches resetDistance/teleportDistance.
    Place_Simons();
    if (_animationIndex >= 0)
        Apply_Animation(static_cast<uint32>(_animationIndex));

    _clipSeconds = 0.f;
    if (const Shared<ModelCom> bodyModel = _physxSlot.body ? _physxSlot.body->Get_Model() : nullptr)
    {
        if (_animationIndex >= 0 && _animationIndex < static_cast<int32>(bodyModel->Get_NumAnimations()))
        {
            if (const Animation* animation = bodyModel->Get_Animation(static_cast<uint32>(_animationIndex)))
                _clipSeconds = animation->Get_DurationSec();
        }
    }
    if (_clipSeconds <= 0.f)
        _clipSeconds = 3.f;

    const SimonSlot* slots[2] = { &_chainSlot, &_physxSlot };
    for (int32 k = 0; k < 2; ++k)
    {
        SolverTrack& track = _tracks[k];
        track.tip.assign(_strandBones.size(), DirectionTrack{});
        track.mid.assign(_strandBones.size(), DirectionTrack{});
        track.accum = SolverAccum{};
        track.bindPositions.clear();
        if (const Shared<ModelCom> hairModel = slots[k]->hair->Get_Model())
            Compute_ModelPositions(*hairModel, &slots[k]->hair->Get_HairBindLocals(), track.bindPositions);
    }

    _suitePhase = SuitePhase::Warmup;
    _phaseTime = 0.f;
    _runTime = 0.f;
    _animTime = 0.f;
    _suiteFrame = 0;

    std::ostringstream message;
    message << "suite: run " << (_suiteIndex + 1) << "/" << _suiteRuns.size() << " " << run.name
            << " dt=" << run.dt << " clip=" << _clipSeconds << "s q1=" << run.q1 << " q2=" << run.q2;
    if (const auto* verletDesc = Verlet_DescOf(_chainSlot.hair))
        message << " verlet(d=" << verletDesc->motion.damping << ",it=" << verletDesc->motion.solverIterations << ")";
    if (const auto* physxDesc = Physx_DescOf(_physxSlot.hair))
        message << " physx(d=" << physxDesc->releaseInertiaDamping << ",it=" << physxDesc->solverIterations << ")";
    Log_Status(message.str());
}

void HairCompare_View::Record_SuiteFrame(float simDt, float animDt)
{
    // Warmup frames also go through Record_Solver: they fill the direction history (not the totals),
    // so the first Play frame already has a valid 2nd difference.
    Record_Solver(0, _chainSlot, simDt);
    Record_Solver(1, _physxSlot, simDt);

    _phaseTime += simDt;
    _runTime += simDt;
    _animTime += animDt;
    ++_suiteFrame;

    switch (_suitePhase)
    {
    case SuitePhase::Warmup:
        if (_phaseTime >= kSuiteWarmupSeconds - 1.e-5f)
        {
            _suitePhase = SuitePhase::Play;
            _phaseTime = 0.f;
        }
        break;
    case SuitePhase::Play:
        if (_animTime >= kSuiteLoops * _clipSeconds - 2.e-4f)
        {
            _suitePhase = SuitePhase::Hold;
            _phaseTime = 0.f;
        }
        break;
    case SuitePhase::Hold:
        if (_phaseTime >= kSuiteHoldSeconds - 1.e-5f)
            Finish_SuiteRun();
        break;
    }
}

void HairCompare_View::Record_Solver(int32 solverIndex, const SimonSlot& slot, float simDt)
{
    SolverTrack& track = _tracks[solverIndex];
    SolverAccum& accum = track.accum;
    const Shared<ModelCom> model = slot.hair ? slot.hair->Get_Model() : nullptr;
    if (model == nullptr || track.bindPositions.empty())
        return;

    vector<Vec3> positions{};
    Compute_ModelPositions(*model, nullptr, positions);

    const float dt = (std::max)(simDt, 1.e-6f);
    const bool isPlay = _suitePhase == SuitePhase::Play;
    const bool isHold = _suitePhase == SuitePhase::Hold;

    auto directionOf = [](const vector<Vec3>& points, int32 child, int32 parent)
    {
        Vec3 direction = points[static_cast<size_t>(child)] - points[static_cast<size_t>(parent)];
        const float length = direction.Length();
        return length > 1.e-6f ? direction / length : Vec3::UnitY;
    };
    auto angleBetween = [](const Vec3& a, const Vec3& b)
    {
        return acosf(std::clamp(a.Dot(b), -1.f, 1.f)) * kRadToDeg;
    };
    // Per joint direction history in hair-model space (moves with the head, so head motion itself is not jitter).
    // jitter = |d(t) - 2 d(t-1) + d(t-2)|, speed = |d(t) - d(t-1)| / dt, reversal = velocity flips direction.
    auto step = [&](DirectionTrack& history, const Vec3& direction, float& outJitter, float& outSpeed, bool& outReversal)
    {
        bool hasJitter = false;
        outJitter = 0.f;
        outSpeed = 0.f;
        outReversal = false;
        if (history.samples >= 1)
        {
            const Vec3 velocity = direction - history.prev1;
            outSpeed = velocity.Length() / dt;
            if (history.samples >= 2)
            {
                const Vec3 secondDifference = direction - 2.f * history.prev1 + history.prev2;
                outJitter = secondDifference.Length();
                hasJitter = true;
                const float previousSpeed = history.prevVelocity.Length() / dt;
                outReversal = outSpeed > kReversalSpeed && previousSpeed > kReversalSpeed && velocity.Dot(history.prevVelocity) < 0.f;
            }
            history.prevVelocity = velocity;
        }
        history.prev2 = history.prev1;
        history.prev1 = direction;
        ++history.samples;
        return hasJitter;
    };

    double frameAngleSum = 0.0, frameAngleMax = 0.0, frameJitterSq = 0.0, frameAccelSq = 0.0, frameSpeedMax = 0.0;
    double frameMidAngleSum = 0.0, frameMidJitterSq = 0.0;
    uint32 frameJitterCount = 0, frameMidJitterCount = 0, frameReversals = 0, strandCount = 0;

    for (size_t s = 0; s < _strandBones.size(); ++s)
    {
        const StrandBones& bones = _strandBones[s];
        const Vec3 tipDirection = directionOf(positions, bones.tip, bones.tipParent);
        const float tipAngle = angleBetween(tipDirection, directionOf(track.bindPositions, bones.tip, bones.tipParent));
        float tipJitter = 0.f, tipSpeed = 0.f;
        bool tipReversal = false;
        const bool hasTipJitter = step(track.tip[s], tipDirection, tipJitter, tipSpeed, tipReversal);

        const Vec3 midDirection = directionOf(positions, bones.mid, bones.midParent);
        const float midAngle = angleBetween(midDirection, directionOf(track.bindPositions, bones.mid, bones.midParent));
        float midJitter = 0.f, midSpeed = 0.f;
        bool midReversal = false;
        const bool hasMidJitter = step(track.mid[s], midDirection, midJitter, midSpeed, midReversal);

        const double tipJitterDeg = tipJitter * kRadToDeg;
        const double tipAccel = tipJitter / (dt * dt);
        frameAngleSum += tipAngle;
        frameAngleMax = (std::max)(frameAngleMax, static_cast<double>(tipAngle));
        frameSpeedMax = (std::max)(frameSpeedMax, static_cast<double>(tipSpeed));
        frameMidAngleSum += midAngle;
        if (hasTipJitter)
        {
            frameJitterSq += tipJitterDeg * tipJitterDeg;
            frameAccelSq += tipAccel * tipAccel;
            ++frameJitterCount;
        }
        if (hasMidJitter)
        {
            const double midJitterDeg = midJitter * kRadToDeg;
            frameMidJitterSq += midJitterDeg * midJitterDeg;
            ++frameMidJitterCount;
        }
        if (tipReversal)
            ++frameReversals;
        ++strandCount;

        if (isPlay)
        {
            accum.tipAngleSum += tipAngle;
            accum.tipAnglePeak = (std::max)(accum.tipAnglePeak, static_cast<double>(tipAngle));
            ++accum.tipAngleCount;
            accum.tipSpeedSum += tipSpeed;
            if (hasTipJitter)
            {
                accum.tipJitterSq += tipJitterDeg * tipJitterDeg;
                accum.tipAccelSq += tipAccel * tipAccel;
                ++accum.tipJitterCount;
            }
            if (hasMidJitter)
            {
                const double midJitterDeg = midJitter * kRadToDeg;
                accum.midJitterSq += midJitterDeg * midJitterDeg;
                ++accum.midJitterCount;
            }
            if (tipReversal)
                ++accum.reversals;
        }
    }
    if (strandCount == 0)
        return;

    // Verlet only: segment length drift of the internal nodes (the mesh itself only receives rotations).
    double lenErrMean = -1.0, lenErrMax = -1.0;
    if (solverIndex == 0)
    {
        ChainModifier* verletModifier = slot.hair->Get_VerletComparisonModifier();
        if (verletModifier && verletModifier->Compute_RuntimeLengthError(lenErrMean, lenErrMax))
        {
            if (isPlay)
            {
                accum.lenErrSum += lenErrMean;
                accum.lenErrMax = (std::max)(accum.lenErrMax, lenErrMax);
                ++accum.lenErrCount;
            }
        }
    }

    const float evalMs = slot.hair->Get_LastHairEvaluateMs();
    if (isPlay)
    {
        accum.evalSum += evalMs;
        accum.evalMax = (std::max)(accum.evalMax, static_cast<double>(evalMs));
        ++accum.evalCount;
        ++accum.playFrames;
    }

    const double frameAngleMean = frameAngleSum / strandCount;
    if (isHold)
    {
        const float timeAfterStep = _phaseTime + simDt;
        if (frameSpeedMax > kSettleSpeed)
            accum.lastMovingHoldTime = timeAfterStep;
        if (timeAfterStep > kSuiteHoldSeconds - kResidualWindowSeconds)
        {
            accum.residualSum += frameAngleMean;
            ++accum.residualCount;
        }
    }

    if (!_framesFile || _suitePhase == SuitePhase::Warmup)
        return;

    const SuiteRun& run = _suiteRuns[static_cast<size_t>(_suiteIndex)];
    _framesFile << run.name << ',' << (solverIndex == 0 ? "verlet" : "physx") << ',' << (isPlay ? "play" : "hold") << ','
                << _suiteFrame << ',' << (_runTime + simDt) << ',' << (_phaseTime + simDt) << ','
                << frameAngleMean << ',' << frameAngleMax << ','
                << (frameJitterCount ? sqrt(frameJitterSq / frameJitterCount) : 0.0) << ','
                << (frameJitterCount ? sqrt(frameAccelSq / frameJitterCount) : 0.0) << ','
                << frameSpeedMax << ',' << frameReversals << ','
                << (frameMidAngleSum / strandCount) << ','
                << (frameMidJitterCount ? sqrt(frameMidJitterSq / frameMidJitterCount) : 0.0) << ',';
    if (lenErrMean >= 0.0)
        _framesFile << lenErrMean << ',' << lenErrMax;
    else
        _framesFile << ',';
    _framesFile << ',' << evalMs << '\n';
}

void HairCompare_View::Finish_SuiteRun()
{
    const SuiteRun& run = _suiteRuns[static_cast<size_t>(_suiteIndex)];
    std::ofstream summary(Get_OutputDirectory() / L"HairCompare_Summary.csv", std::ios::app);
    summary << std::fixed << std::setprecision(5);

    const auto* verletDesc = Verlet_DescOf(_chainSlot.hair);
    const auto* physxDesc = Physx_DescOf(_physxSlot.hair);
    for (int32 k = 0; k < 2; ++k)
    {
        const SolverAccum& accum = _tracks[k].accum;
        float damping = 0.f;
        uint32 iterationsSet = 0;
        uint32 iterationsPerFrame = 0;
        if (k == 0 && verletDesc)
        {
            // Same rule as ChainModifier::Evaluate_Modifier: max(solverIterations, ceil(dt * targetFrameRate)).
            damping = verletDesc->motion.damping;
            iterationsSet = verletDesc->motion.solverIterations;
            iterationsPerFrame = (std::max)(iterationsSet, 1u);
            if (verletDesc->runtime.targetFrameRate > 1.f)
                iterationsPerFrame = (std::max)(iterationsPerFrame, (std::max)(1u, static_cast<uint32>(std::ceil(run.dt * verletDesc->runtime.targetFrameRate - 1.e-4f))));
        }
        else if (k == 1 && physxDesc)
        {
            damping = physxDesc->releaseInertiaDamping;
            iterationsSet = physxDesc->solverIterations;
            iterationsPerFrame = iterationsSet;
        }

        const double playSeconds = accum.playFrames * static_cast<double>(run.dt);
        const double strandSeconds = playSeconds * static_cast<double>((std::max)(_strandBones.size(), size_t(1)));
        // Settled = tip slower than kSettleSpeed for the rest of Hold; -1 when it still moved in the last frames.
        const double settleSec = accum.lastMovingHoldTime >= kSuiteHoldSeconds - 1.5 * run.dt ? -1.0 : accum.lastMovingHoldTime;

        summary << run.name << ',' << run.experiment << ',' << run.dt << ',' << (k == 0 ? "verlet" : "physx") << ','
                << (k == 0 ? int32(run.q1) : 0) << ',' << (k == 0 ? int32(run.q2) : 0) << ','
                << damping << ',' << iterationsSet << ',' << iterationsPerFrame << ','
                << accum.playFrames << ',' << playSeconds << ','
                << (accum.tipAngleCount ? accum.tipAngleSum / accum.tipAngleCount : 0.0) << ','
                << accum.tipAnglePeak << ','
                << (accum.tipAngleCount ? accum.tipSpeedSum / accum.tipAngleCount : 0.0) << ','
                << (accum.tipJitterCount ? sqrt(accum.tipJitterSq / accum.tipJitterCount) : 0.0) << ','
                << (accum.tipJitterCount ? sqrt(accum.tipAccelSq / accum.tipJitterCount) : 0.0) << ','
                << (strandSeconds > 0.0 ? accum.reversals / strandSeconds : 0.0) << ','
                << (accum.midJitterCount ? sqrt(accum.midJitterSq / accum.midJitterCount) : 0.0) << ',';
        if (k == 0)
            summary << (accum.lenErrCount ? accum.lenErrSum / accum.lenErrCount : 0.0) << ',' << accum.lenErrMax << ',';
        else
            summary << ",,";
        summary << (accum.evalCount ? accum.evalSum / accum.evalCount : 0.0) << ',' << accum.evalMax << ','
                << settleSec << ',' << (accum.residualCount ? accum.residualSum / accum.residualCount : 0.0) << '\n';
    }

    Log_Status("suite: done " + run.name);
    ++_suiteIndex;
    if (_suiteIndex >= static_cast<int32>(_suiteRuns.size()))
        Stop_Suite("all runs finished");
    else
        _suiteNeedsStart = true;
}

void HairCompare_View::Stop_Suite(const string& reason)
{
    _framesFile.close();
    _suiteIndex = -1;
    _suiteNeedsStart = false;

    // Back to the preset values with Q1/Q2 off.
    SuiteRun defaults{};
    Apply_SuiteRunSettings(defaults);
    if (_animationIndex >= 0)
        Apply_Animation(static_cast<uint32>(_animationIndex));
    Log_Status("suite: stop (" + reason + ")");
}

NS_END
