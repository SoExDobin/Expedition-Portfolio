#pragma once

#include "Editor_Window.h"
#include "Editor_Camera_Free.h"
#include <fstream>

NS_BEGIN(Engine)
class GameObject;
class ModelCom;
class RenderTarget;
NS_END

NS_BEGIN(Client)
class Monster_Part;
class Mon_Simon_Hair;
class SkyBoxFlow;
class SkyCloudCard;
NS_END

NS_BEGIN(MainEditor)

// Experiment window: two battle Simons (MB_Simon prefab, same as in-game) side by side.
// Screen left = Simon whose hair runs ChainModifier (Verlet, 182db44d5a preset), screen right = the PhysX hair.
// Opens with the editor and does not need Play, the Prefab view or the Animation view.
class HairCompare_View final : public Editor_Window
{
public:
    HairCompare_View();
    virtual ~HairCompare_View() override;

public:
    virtual void Update(float timeDelta) override;
    virtual void Pre_Render() override;
    virtual void Render() override;

public:
    static Shared<HairCompare_View> Create();

    // True while the Hair Compare tab is on screen; MainEditorApp then skips the level draw
    // (Scene/Game views are hidden behind this tab anyway).
    static bool Is_ExclusivePreviewActive();

private:
    struct SimonSlot
    {
        Shared<GameObject>      root{};
        Client::Monster_Part*   body = nullptr;
        Client::Mon_Simon_Hair* hair = nullptr;
    };

    bool Build_Simons();
    void Log_Status(const string& message);
    bool Build_Slot(SimonSlot& slot, bool useVerlet);
    void Release_Simons();
    void Apply_Animation(uint32 animIndex);
    void Reset_HairPoses();
    void Place_Simons();
    void Update_Slot(const SimonSlot& slot, float simDt, float animDt);
    void Update_Camera();
    void Ensure_RenderTarget();
    void Ensure_Backdrop();
    void Update_Backdrop(float timeDelta);
    void Late_Update_Backdrop(float timeDelta);
    void Ensure_GridResources();
    void Draw_Grid() const;
    void Log_SlotPositions(const char* when);

    void Draw_ControlPanel();
    void Draw_Preview();
    bool Project_ToPreview(const Vec3& worldPosition, const ImVec2& previewPos, const ImVec2& previewSize, ImVec2& outScreen) const;

    // ---- Measurement suite (experiments A/B/C + frame-rate comparison) ----
    enum class SuitePhase : uint8 { Warmup, Play, Hold };

    struct SuiteRun
    {
        string name{};
        string experiment{};
        float  dt = 1.f / 60.f;
        bool   q1 = false;
        bool   q2 = false;
        float  verletDamping = -1.f;    // < 0: preset value
        int32  verletIterations = -1;   // <= 0: preset value
        float  physxDamping = -1.f;
        int32  physxIterations = -1;
    };

    struct StrandBones
    {
        int32 tip = -1;
        int32 tipParent = -1;
        int32 mid = -1;
        int32 midParent = -1;
    };

    struct DirectionTrack
    {
        Vec3  prev1{};
        Vec3  prev2{};
        Vec3  prevVelocity{};
        int32 samples = 0;
    };

    struct SolverAccum
    {
        double tipAngleSum = 0.0;
        double tipAnglePeak = 0.0;
        uint64 tipAngleCount = 0;
        double tipSpeedSum = 0.0;
        double tipJitterSq = 0.0;
        double tipAccelSq = 0.0;
        uint64 tipJitterCount = 0;
        double midJitterSq = 0.0;
        uint64 midJitterCount = 0;
        uint64 reversals = 0;
        uint32 playFrames = 0;
        double lenErrSum = 0.0;
        double lenErrMax = 0.0;
        uint32 lenErrCount = 0;
        double evalSum = 0.0;
        double evalMax = 0.0;
        uint32 evalCount = 0;
        double lastMovingHoldTime = 0.0;
        double residualSum = 0.0;
        uint32 residualCount = 0;
    };

    struct SolverTrack
    {
        vector<DirectionTrack> tip{};
        vector<DirectionTrack> mid{};
        vector<Vec3> bindPositions{};
        SolverAccum accum{};
    };

    fs::path Get_OutputDirectory() const;
    void Start_Suite();
    void Stop_Suite(const string& reason);
    void Start_SuiteRun();
    void Finish_SuiteRun();
    void Apply_SuiteRunSettings(const SuiteRun& run);
    bool Collect_StrandBones();
    void Record_SuiteFrame(float simDt, float animDt);
    void Record_Solver(int32 solverIndex, const SimonSlot& slot, float simDt);
    static void Compute_ModelPositions(const ModelCom& model, const vector<Matrix>* locals, vector<Vec3>& outPositions);

private:
    SimonSlot _chainSlot{};
    SimonSlot _physxSlot{};
    bool      _buildAttempted = false;
    string    _buildError{};
    int32     _buildRetryCount = 0;
    float     _buildRetryTimer = 0.f;
    string    _status{};
    string    _lastLoggedState{};

    vector<string> _animationNames{};
    int32          _animationIndex = -1;
    bool           _isPaused = false;
    float          _playSpeed = 1.f;
    float          _halfSpacing = 1.6f;

    Shared<RenderTarget>       _renderTarget{};
    Shared<Editor_Camera_Free> _camera{};
    uint32 _previewWidth = 960;
    uint32 _previewHeight = 540;
    float  _cameraYawDeg = 0.f;
    float  _cameraPitchDeg = 6.f;
    float  _cameraDistance = 7.5f;
    float  _cameraTargetY = 1.15f;
    bool   _isPreviewHovered = false;

    // Backdrop: same sky and floor grid as the Animation view preview.
    bool _showSky = true;
    bool _showGrid = true;
    bool _skyBegunPlay = false;
    Shared<Client::SkyBoxFlow> _skyBox{};
    vector<Shared<Client::SkyCloudCard>> _skyCloudCards{};
    Shared<DirectX::PrimitiveBatch<DirectX::VertexPositionColor>> _gridBatch{};
    Shared<DirectX::BasicEffect> _gridEffect{};
    ComPtr<ID3D11InputLayout> _gridInputLayout{};
    ComPtr<ID3D11DepthStencilState> _gridDepthState{};
    int32 _positionLogFrames = 0;

    vector<SuiteRun>    _suiteRuns{};
    int32               _suiteIndex = -1;
    bool                _suiteNeedsStart = false;
    bool                _autoSuiteChecked = false;
    SuitePhase          _suitePhase = SuitePhase::Warmup;
    float               _phaseTime = 0.f;
    float               _runTime = 0.f;
    float               _animTime = 0.f;
    float               _clipSeconds = 0.f;
    uint32              _suiteFrame = 0;
    vector<StrandBones> _strandBones{};
    SolverTrack         _tracks[2]{};
    std::ofstream       _framesFile{};
    bool   _suiteDefaultsCaptured = false;
    float  _defaultVerletDamping = 0.f;
    uint32 _defaultVerletIterations = 0;
    float  _defaultVerletTargetFrameRate = 0.f;
    float  _defaultPhysxDamping = 0.f;
    uint32 _defaultPhysxIterations = 0;
    int32  _fixedStepIndex = 0; // manual play: 0 = editor dt, 1 = 1/30, 2 = 1/60, 3 = 1/120

    bool _dockOnFirstRender = true;
    int32 _focusFrames = 0;
};

NS_END
