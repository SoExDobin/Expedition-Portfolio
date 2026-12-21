#pragma once

#include "Client_Defines.h"
#include "Monster_Part.h"
#include "PhysicsModifier.h"
#include "ChainModifier.h"

NS_BEGIN(Client)

class Mon_Simon_Hair final : public Monster_Part
{
    GENERATED_GAMEOBJECT(Mon_Simon_Hair, ObjectType::PartObject)

public:
    enum class PhysicsPreset : uint8
    {
        Current,
        Dev
    };

    struct HEAD_DESC : Monster_Part::MONSTER_PART_DESC
    {
        const Matrix* socketMatrix = nullptr;
        ModelCom* collisionModel = nullptr;
        const Matrix* collisionOwnerWorldMatrix = nullptr;
        PhysicsPreset physicsPreset = PhysicsPreset::Current;
        float windScaleOverride = -1.f;
    };

public:
    Mon_Simon_Hair(const ComPtr<Device>& device, const ComPtr<Context>& context);
    Mon_Simon_Hair(const Mon_Simon_Hair& prototype);
    ~Mon_Simon_Hair() override = default;

public:
    HRESULT Initialize_Prototype() override;
    HRESULT Initialize(void* arg) override;
    void Priority_Update(float timeDelta) override;
    void Update(float timeDelta) override;
    void Late_Update(float timeDelta) override;
    void Post_PhysX_Update(float timeDelta) override;
    HRESULT Render() override;
    HRESULT Render_Shadow() override;
    Matrix Get_GizmoWorldMatrix() const override;
    bool Apply_GizmoWorldMatrix(const Matrix& gizmoWorldMatrix) override;
    void Set_RuntimeCollisionSource(ModelCom* collisionModel, const Matrix* collisionOwnerWorldMatrix);
    const Engine::ClassReflectionInfo* Get_RuntimeReflectionInfo() const;
    void* Get_RuntimeReflectionTarget();
    void On_RuntimeReflectionChanged();
    void On_RuntimeReflectionChanged(const Engine::PropertyInfo& property);
    void RuntimeResetPose();
    void RuntimeRebuild();
    void Set_PhysicsPreset(PhysicsPreset physicsPreset, float windScaleOverride = -1.f);
    void Build_RuntimeDebugCapsules(vector<PhysicsModifier::RuntimeDebugCapsule>& outCapsules) const;
    void Build_RuntimeDebugSpheres(vector<PhysicsModifier::RuntimeDebugSphere>& outSpheres) const;
    void Build_RuntimeDebugSegments(vector<PhysicsModifier::RuntimeDebugSegment>& outSegments) const;
    // Verlet comparison experiment (editor side-by-side preview).
    void Set_VerletComparisonActive(bool isActive);
    bool Is_VerletComparisonActive() const { return _hairVerletModifier && _hairVerletModifier->Is_Active(); }
    ChainModifier* Get_VerletComparisonModifier() const { return _hairVerletModifier.get(); }
    void Reset_VerletComparisonPose();
    // Measurement (editor Hair Compare suite): bind-pose locals = the rigid "no simulation" pose,
    // and the time the active hair solver took in the last Update.
    const vector<Matrix>& Get_HairBindLocals() const { return _hairBindLocals; }
    float Get_LastHairEvaluateMs() const { return _lastHairEvaluateMs; }

private:
    HRESULT Ready_PhysicsModifier();
    HRESULT Ready_VerletComparisonModifier();
    uint32 Decide_PassIndex(Shared<Material> mat) override;

private:
    const Matrix* _socketMatrix = nullptr;
    ModelCom* _collisionModel = nullptr;
    const Matrix* _collisionOwnerWorldMatrix = nullptr;
    Matrix _offsetMatrix = {};
    Shared<PhysicsModifier> _hairPhysicsModifier = {};
    // Verlet comparison experiment: inactive by default. When it is set Active in the editor
    // modifier panel, Update evaluates this ChainModifier (Verlet) instead of PhysicsModifier.
    Shared<ChainModifier> _hairVerletModifier = {};
    // Bind-pose locals, restored before each Verlet solve the same way PhysicsModifier restores bindLocal
    // (the 182db44d5a hair ran ChainModifier from Play_Animation; here Update calls it directly).
    vector<Matrix> _hairBindLocals = {};
    PhysicsPreset _physicsPreset = PhysicsPreset::Current;
    float _windScaleOverride = -1.f;
    bool _hairPhysicsReady = false;
    float _lastHairEvaluateMs = 0.f;

public:
    static Shared<Mon_Simon_Hair> Create(const ComPtr<Device>& device, const ComPtr<Context>& context);
    Shared<GameObject> Clone(void* arg) override;
    void Free() override;
};

NS_END
