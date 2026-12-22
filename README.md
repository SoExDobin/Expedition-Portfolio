# Expedition 158 — 모델, 애니메이션 파트 기술 문서

DirectX 11 자체 엔진으로 《Clair Obscur: Expedition 33》의 전투와 월드 탐험을 학습 목적으로 재현한 8인 팀 프로젝트에서, 모델과 애니메이션 파트를 맡아 작성한 코드입니다.

- **[포트폴리오 페이지](https://soexdobin.xyz/projects/expedition-33/)**: 문제, 판단, 결과를 먼저 보는 요약본
- **[발표 영상 (YouTube)](https://www.youtube.com/watch?v=iG57KTDhf0o&list=PLB_KDWv0W5Qo&index=5)**
- [담당 범위와 공동 작업](docs/CONTRIBUTIONS.md) · [코드 읽는 순서](docs/CODE_GUIDE.md)

이 문서는 포트폴리오 페이지와 같은 장 순서로 구조, 데이터 흐름, 핵심 함수를 설명합니다. 페이지에서 궁금한 장이 있으면 이 문서의 같은 번호 장을 읽으면 됩니다.

원본 폴더 구조와 클래스의 헤더, 구현을 그대로 두었기 때문에 공동 작성 코드와 주변 코드도 들어 있습니다. 파일 전체를 개인이 작성했다는 뜻은 아니며, 구분과 근거는 [기여 범위](docs/CONTRIBUTIONS.md)에 적었습니다.

## 목차

| 장 | 내용 | 시작할 코드 |
| --- | --- | --- |
| [01 모델, 애니메이션 파이프라인](#01-모델-애니메이션-파이프라인) | FBX를 `.model`, `.anim`으로 변환하고 Engine에서 읽어 재생, Root Motion 분리 | [ModelConverter](ModelEditor/Private/ModelConverter.cpp), [ModelCom](Engine/Private/ModelCom.cpp), [Channel](Engine/Private/Channel.cpp) |
| [02 ScreenFx 화면 효과](#02-screenfx-화면-효과) | 후처리 뒤, UI 앞에서 화면 효과를 Render Target 두 장으로 번갈아 합성 | [ScreenFx_Manager](Engine/Private/ScreenFx_Manager.cpp), [Shader_ScreenFx](Client/Bin/ShaderFiles/Shader_ScreenFx.hlsl) |
| [03 Modifier 구조](#03-modifier-구조) | 샘플링한 포즈 위에 Offset, Chain, Physics 보정을 순서대로 적용 | [AnimationModifier](Engine/Public/AnimationModifier.h), [OffsetAnimationModifier](Engine/Private/OffsetAnimationModifier.cpp), [ChainModifier](Engine/Private/ChainModifier.cpp) |
| [04 강체 기반 머리카락, 옷 물리](#04-강체-기반-머리카락-옷-물리) | Verlet 체인의 떨림을 PhysX 강체와 Spherical Joint로 교체 | [PhysicsModifier](Engine/Private/PhysicsModifier.cpp) |
| [05 맵 통합과 AI 활용](#05-맵-통합과-ai-활용) | MapEditor의 배치, 재질, 충돌 데이터를 Client가 같은 Engine 기능으로 적용 | [SceneContext](MapEditor/Private/SceneContext.cpp), [PanelModelOverride](MapEditor/Private/PanelModelOverride.cpp), [MapAdapter](Client/Private/MapAdapter.cpp) |

---

## 01 모델, 애니메이션 파이프라인

스켈레톤이 서로 다른 캐릭터에 확보한 애니메이션을 맞춰 쓰기 위해, 리타겟은 UE5에서 하고 나머지 변환, 로드, 재생은 자체 코드로 만들었습니다.

```text
UE5 리타겟, 동작 편집 → FBX
  → ModelEditor / ModelConverter (Assimp)
      ├─ <model>.model                       메시, 재질, 본
      └─ Animations/<model>_<anim>.anim      클립, 본별 키프레임
  → Engine / ModelCom::Ready_Model, Ready_Animation
  → ModelCom::Play_Animation (ModelEditor 뷰어와 Client가 같은 코드로 재생)
```

### 변환: `ModelConverter::Convert_Model`

1. `AI_CONFIG_PP_CT_MAX_SMOOTHING_ANGLE`, `AI_CONFIG_PP_GSN_MAX_SMOOTHING_ANGLE`을 175도로 올려 법선 계산 때문에 정점이 갈라지지 않게 합니다.
2. `Triangulate | ConvertToLeftHanded`로 한 번 미리 읽어, 메시에 본이 있거나 애니메이션이 있으면 스켈레탈 모델로 판정합니다. 정적 모델은 옵션에 따라 `PreTransformVertices | GlobalScale`을 더합니다.
3. 미리 읽은 장면을 해제하고 실제 플래그(`ConvertToLeftHanded`, `Triangulate`, `CalcTangentSpace`, `GenSmoothNormals`, `LimitBoneWeights`, `JoinIdenticalVertices`, `ImproveCacheLocality`, `OptimizeMeshes`, `RemoveRedundantMaterials`, `FindInvalidData`)로 다시 읽습니다.
4. `BuildBoneHierarchy`가 노드 트리를 재귀로 돌며 본 목록을 만듭니다. 본이 아닌 중간 노드의 변환은 다음 본의 `localTransform`에 누적하고, 부모는 인덱스로 기록합니다. 본이 하나도 없으면 정적 모델로 바꿉니다.
5. `ReadMeshes`, `ReadMaterial`, `ReadAnimations`로 데이터를 나눈 뒤 `Export_ModelData`, `Export_AnimationData`로 내보냅니다.
6. `ReadAnimations`는 부모 인덱스가 가장 작은 본의 채널을 루트 채널로 보고, 클립 전체의 루트 이동량(마지막 위치 키 − 첫 위치 키)과 회전량(끝 회전 × 시작 회전의 켤레)을 미리 계산해 둡니다.

### 파일 형식

Engine은 FBX를 읽지 않고 두 파일을 아래 순서 그대로 읽습니다. 선언은 [Engine_Model_Struct.h](Engine/Public/Engine_Model_Struct.h)에 있습니다.

| 파일 | 기록 순서 |
| --- | --- |
| `.model` | 헤더(`isSkeletal`, 텍스처 타입 수, 재질 수, 메시 수, 본 수) → 재질(이름, 색 4종, 광택 값, 텍스처 슬롯마다 경로, 타입, UV 크기, 오프셋, 회전, 블렌드 방식) → 메시(이름, 재질 인덱스, 정점, 인덱스 수, 정점 배열 `VTXMESH` 또는 `VTXANIMMESH`, 인덱스 배열, 스켈레탈이면 참조 본 목록과 오프셋 행렬) → 본(이름, 부모 인덱스, `localTransform`, `offsetMatrix`) |
| `.anim` | 클립 이름 → `duration`, `ticksPerSecond` → 채널 수 → 루트 총 이동량, 총 회전량 → 채널마다 본 인덱스, 키프레임 수, `KEYFRAME` 배열 |

문자열은 길이(`uint32`) 다음에 내용을 씁니다. `Export Reversed Animation` 옵션을 켜면 이름에 `_Reversed`가 붙은 역재생 클립을 만들고, 키 순서와 루트 이동, 회전 값을 뒤집어 저장합니다.

### 로드와 재생

- `ModelCom::Ready_Model`이 `.model`을 읽고, `Ready_Animation`이 모델 폴더 아래를 재귀로 찾아 `.anim`을 모두 등록합니다.
- `ModelCom::Play_Animation`은 한 프레임을 다섯 단계로 처리합니다.

```text
Begin_AnimationPipeline
  → Step_SampleAnimationPose       클립 샘플링, 블렌딩
  → Evaluate_AnimationModifiers    03, 04장의 보정
  → Step_RebuildCombinedBones      로컬 행렬로 결합 행렬 재계산
  → Step_FinalizeAnimationFrame
```

### Root Motion 분리

- `Set_LocalRootNode(index)`로 루트로 쓸 본을 정하면 `_rootNodeIndex`, `_isRootMotion`이 설정됩니다.
- `Channel::Update_TransformationMatrix`는 그 본일 때만 `Update_Velocity`로 이번 프레임의 이동량(위치 차이)과 회전량(현재 회전 × 이전 회전의 켤레)을 저장하고, 본 행렬은 크기와 회전만 남기고 이동을 0으로 만듭니다. 첫 갱신과 트랙이 처음으로 돌아갈 때는 이동량을 초기화합니다.
- 게임플레이 코드는 `ModelCom::Get_RootTransformVelocity`로 이 값을 받아 캐릭터를 옮깁니다. 원본 키프레임은 바꾸지 않습니다.

### 한계

리타겟은 UE5 안에서 손으로 했습니다. 캐릭터나 애니메이션을 추가할 때마다 UE5에서 맞추고 FBX로 내보내는 과정을 반복해야 했고, 이 단계는 ModelConverter 밖에 있습니다.

---

## 02 ScreenFx 화면 효과

꽃잎이 화면 전체를 덮는 연출은 후처리가 끝난 화면 위에 그려야 했고, 그동안에도 UI는 가려지면 안 됐습니다. 그래서 화면 전용 효과를 차례로 합성하는 단계를 후처리 뒤, UI 앞에 두었습니다.

```text
… 후처리 → ScreenFx_Manager::Render_ScreenFx → UI
             └─ 현재 화면을 A에 복사 → 효과1(A→B) → 효과2(B→A) → … → 마지막 효과는 화면에 직접
```

### 효과 단위: `ScreenFx_Instance`

- 생성할 때 셰이더 패스, 태그, 지속 시간, 종료 조건 함수(`endPredicate`)를 받습니다.
- `Update_ScreenFx`가 경과 시간으로 `Evaluate_At`을 불러 상수 버퍼 값을 정하고, `Check_EndCondition`은 지속 시간이 지났거나 종료 조건을 만족하면 끝난 것으로 봅니다.
- Client의 효과는 이를 상속합니다: [CA](Client/Private/CA_ScreenFx.cpp)(색수차), [Distortion](Client/Private/Distortion_ScreenFx.cpp), [Flash](Client/Private/Flash_ScreenFx.cpp), [RadialBlur](Client/Private/RadialBlur_ScreenFx.cpp), [WorldDesaturate](Client/Private/WorldDesaturate_ScreenFx.cpp).

### 관리: `ScreenFx_Manager`

- `Play_ScreenEffect`, `Play_ScreenEffect_WithHandle`로 등록하고 `Stop`으로 멈춥니다. 에디터용 Preview API를 따로 둬 [ScreenFx_View](MainEditor/Private/ScreenFx_View.cpp)에서 값을 바꾸며 확인합니다.
- `Update`가 끝난 효과를 목록에서 지우고, 끝난 태그를 `_finishedEffectTags`에 남겨 게임 코드가 연출 종료를 알 수 있게 합니다.
- `Request_ScreenCapture`를 호출한 프레임에는 마지막 효과를 Render Target에 그려 캡처 타깃으로 복사합니다.

### Render Target 두 장 번갈아 합성: `Render_ScreenFx`

셰이더는 같은 Render Target을 읽으면서 쓸 수 없어서, 효과를 여러 개 겹칠 때 A, B 두 장을 번갈아 씁니다.

1. `Copy_CurrentRTV_To(ScreenFxColorA)`로 후처리가 끝난 화면을 A에 복사합니다.
2. 중간 효과는 읽는 쪽이 A면 B에 씁니다(`Begin_MRT` → `g_ScreenFxTexture`에 읽는 RT 바인딩 → 효과의 상수 버퍼, 리소스 바인딩 → 패스 실행 → `End_MRT`). 끝나면 읽는 쪽을 바꿉니다.
3. 마지막 효과는 새 Render Target을 열지 않고 화면에 바로 그립니다.

### 셰이더와 Client 적용

- [Shader_ScreenFx.hlsl](Client/Bin/ShaderFiles/Shader_ScreenFx.hlsl)의 패스: Vignette, RadialBlur, ChromaticAberration, Glow, Ghosting, Distortion, CircularWipeTransition, Flash, WorldDesaturate.
- [ClientScreenFxManager](Client/Private/ClientScreenFxManager.cpp)가 게임 상황에 맞게 값을 묶습니다. 전투 진입은 2초 동안 Distortion(bulge 0.575, pull 0.25, 역방향)을 걸고 전투가 시작되면 종료 조건으로 끝냅니다. 전투 필드 전환은 2초짜리 원형 마스크 전환(edgeSoftness 0.1, maxRadius 2)을 씁니다.
- 꽃잎 효과 RoseFlare는 이펙트 툴로 만들어 적용했습니다.

### 근거

Renderer의 호출 위치는 이 저장소에 없습니다. 렌더링 순서, Render Target 크기, 상태 확인을 고친 원본 커밋은 [ScreenFx 기록](docs/SCREENFX_NOTES.md)에 적었습니다.

---

## 03 Modifier 구조

조준이나 피격 반응은 지정한 본에만 다른 애니메이션을 섞어야 했고, 옷과 천은 애니메이션 없이 중력, 바람, 이동에 따라 움직여야 했습니다. Blender의 Modifier처럼 원본 애니메이션은 바꾸지 않고, 샘플링한 포즈 위에 보정을 순서대로 쌓았습니다.

```text
Step_SampleAnimationPose
  → ModelCom::Evaluate_AnimationModifiers
      for modifier in _modifiers (등록 순서):
          modifier->Evaluate_Modifier(model, dt)    로컬 행렬 보정
  → Step_RebuildCombinedBones
```

### 공통 인터페이스: `AnimationModifier`

- 파생 클래스는 `Evaluate_Modifier(ModelCom*, float)`를 구현합니다.
- 공통 설정: `modifierTag`(게임 코드가 찾는 이름), `strengthAlpha`(적용 강도), `blendMode`(`ModifyReplace` / `ModifyAddictive`), `evaluateOnLeaderPose`(리더 포즈 단계에서 평가할지 여부).
- `Set_Active`, `On_ActiveChanged`, `Bind_Model`과 에디터용 런타임 속성 반영, 포즈 초기화(`RuntimeResetPose`), 재구성(`RuntimeRebuild`) 훅을 둡니다.

### Offset: `OffsetAnimationModifier`

- 시작 본과 끝 본을 이름으로 받으면, 끝 본에서 부모를 따라 시작 본까지 올라가며 적용할 본을 모읍니다.
- `BlendAlpha`가 활성 상태에 따라 `blendInTime`, `blendOutTime` 동안 적용 강도를 올리거나 내립니다. 0이 되면 평가하지 않습니다.
- `UpdateWeightOffset`이 합성합니다. Additive는 클립의 기준 포즈와 목표 포즈의 차이를 현재 포즈에 더하고, 회전 차이는 Slerp로 강도만큼 보간합니다. Replace는 대상 본의 현재 포즈를 클립 포즈로 바꿉니다.
- `Play_Once`는 피격 반응처럼 한 번만 재생하는 경우에 쓰고, 시작 비율, 길이, 재생 속도를 받습니다.
- 자유 조준: [Player_FreeAim](Client/Private/Player_FreeAim.cpp)의 `Bind_AnimationModifiers`가 태그로 `AimOffset`과 `Walk_F`, `Walk_B` 등 이동 방향별 Modifier를 찾습니다. 카메라 위아래 각도에 따른 조준 포즈는 상체에 Additive로, 이동 방향별 걷기는 하체에 Replace로 적용합니다.

### Chain: `ChainModifier`

`Evaluate_Modifier`의 처리 순서입니다.

1. 결합 행렬을 다시 계산하고, 체인을 처음 쓸 때 초기화합니다.
2. 첫 갱신이거나 `resetDistance` 이상 순간이동했으면 포즈를 초기화합니다.
3. `Capture_CurrentPose`로 애니메이션 포즈를 저장하고, 소유자의 이동량을 시뮬레이션 공간에 반영합니다.
4. `max(solverIterations, ceil(dt × targetFrameRate))`번 나눠 `Solve_Verlet`을 실행합니다.
5. `Write_BackToModel`로 결과를 로컬 행렬에 쓰고 결합 행렬을 다시 계산합니다.

`Solve_Verlet`은 노드마다 `next = current + (current − prev) × damping + force × Δt²`로 다음 위치를 구하고, 부모와의 거리를 원래 본 길이로 되돌린 뒤 캡슐 충돌(`Compute_WorldCapsule`)을 적용합니다. 충돌 캡슐은 `ModelPhysicsParser::LoadCapsulesFromJSON`으로 읽고, 04장의 PhysicsModifier도 같은 데이터를 씁니다.

---

## 04 강체 기반 머리카락, 옷 물리

동작이 크거나 머리카락이 긴 캐릭터에서 Verlet 체인의 머리카락이 튀고 떨렸습니다. 꺾임 각도 제한과 Damping, Stiffness 조정으로는 잡히지 않아, 본 체인을 PhysX 강체와 조인트로 바꿨습니다.

### PhysX 구성: `Ensure_PhysXResources`

- Modifier마다 전용 `PxScene`을 만들고, 중력은 −9.81 × `gravityScale`입니다.
- 체인마다 중력이 꺼진 Kinematic 앵커를 두고, 노드마다 `PxRigidDynamic`을 만듭니다.
- 부모(첫 노드는 앵커)와 노드를 `PxSphericalJointCreate`로 잇고 `setLimitCone`으로 꺾임을 제한합니다.
- 선형, 각 감쇠는 `releaseInertiaDamping × dampingMul`이고, Solver 반복 횟수는 설정 값을 씁니다. 몸과의 충돌은 Kinematic 구, 캡슐로 막습니다.

### 프레임 처리: `PhysicsModifier::Evaluate_Modifier`

```text
Restore_PoseLocals → (정지 상태 판정, 순간이동이면 초기화)
→ Capture_CurrentPose → Ensure_PhysXResources → Validate_RootAlignment
→ Apply_AnchorFrameAdvection, Sync_KinematicActors       앵커, 시작 본을 애니메이션 위치로
→ 바람, Apply_OwnerInertiaForce, Apply_PoseSpringForces   외력과 원래 포즈로 돌아가는 힘
→ _scene->simulate(dt), fetchResults(true)
→ Apply_PoseRestoreAndDamping, Update_SolvedPositionsFromActors
→ Apply_LengthAndBendConstraints, Apply_LocalOffsetConstraints, Apply_PostSimulationConstraints
→ Write_BackToModel
```

PhysX가 푼 위치를 그대로 쓰지 않고, 길이와 굽힘 보정을 한 번 더 거친 뒤 로컬 행렬에 씁니다.

### 측정 비교

같은 공격 동작(60 fps, 클립 3회 반복)으로 두 방식을 비교했습니다. 측정 방법과 원자료는 [HAIR_COMPARE.md](https://github.com/SoExDobin/Expedition-Portfolio/blob/exp/simon-hair-compare/docs/HAIR_COMPARE.md)(`exp/simon-hair-compare` 브랜치)에 있습니다.

| 항목 | ChainModifier | PhysicsModifier |
| --- | --- | --- |
| 가닥당 초당 방향 반전 | 39.9회 | 1.6회 |
| 반전이 있는 프레임 | 100% | 24% |
| 떨림(°/frame) | 86.2 | 3.1 |
| 애니메이션이 멈춘 뒤 | 2초 안에 멈추지 않음, 42.0° 남음 | 1.9초에 멈춤, 1.4° 남음 |
| Debug 빌드 평가 시간 | 3.7 ms | 12.3 ms |

- 측정용 화면(HairCompare_View)과 측정 코드는 AI로 작성했습니다.
- Verlet 쪽 보정 실험 두 가지(Q1, Q2)는 떨림을 줄이지 못했습니다.
- PhysicsModifier는 Debug 빌드 기준 평가 시간이 약 3배입니다.

### 적용

보스 캐릭터의 코트에는 PhysicsModifier를, 팔 장식에는 ChainModifier를 모델에 등록했습니다. 분리된 머리카락 파츠는 머리 소켓을 포함한 월드 행렬을 먼저 갱신한 뒤 PhysicsModifier를 평가합니다.

---

## 05 맵 통합과 AI 활용

개발 중기에 MapEditor의 셰이더 기능은 맵 담당자와 셰이더 담당자가 필요할 때마다 따로 추가하고 있었습니다. 에디터에서 본 재질이 Client와 달라질 수 있어, 맵을 본격적으로 만들기 전에 저장 형식과 적용 경로를 맞췄습니다.

### AI를 쓴 방식

- Gemini로 두 사람의 코드와 MapEditor 저장 데이터를 조사해, 설정이 어디에 저장되고 Engine과 Client에서 어떻게 쓰이는지 정리했습니다.
- Col 데이터는 Gemini가 분석하지 못해, 충돌은 따로 읽었습니다.
- 구현은 Codex로 했고, 저장한 JSON과 Client에서의 위치, 셰이더 설정을 직접 대조해 확인했습니다.
- 자세한 경위는 [맵 통합 기록](docs/MAP_INTEGRATION.md)에 있습니다. 이 저장소를 정리하며 쓴 문서이고, 당시의 AI 대화 기록은 아닙니다.

### 데이터 흐름

| 데이터 | MapEditor에서 저장 | Client에서 적용 |
| --- | --- | --- |
| 배치 | `SceneContext::SaveToFile`이 위치, 회전, 크기, 가시성, 컬링, 그림자 설정을 Static과 Instanced로 나눠 JSON으로 저장 | `MapLoader`가 맵 오브젝트 생성 |
| 재질 | [PanelModelOverride](MapEditor/Private/PanelModelOverride.cpp)에서 모델별 재질, 텍스처를 바꾸고 `Live Apply`로 확인한 뒤 `<맵>/<모델>.material.json`으로 저장 | `MapAdapter`가 오버라이드를 모아 Engine 머티리얼 기능으로 `ModelCom`에 적용 |
| 충돌 | 충돌 여부는 배치 데이터에, 충돌 형상은 모델 쪽 파일로 따로 보관 | [MapCollisionAdapter](Client/Private/MapCollisionAdapter.cpp)가 정적 충돌 데이터 구성 |

### 분할 저장 형식

- 맵 폴더 아래 `StaticMesh`, `InstanceMesh`, `ETC`(조명) 등 종류별 폴더에 오브젝트 단위 JSON을 둡니다. 예전의 단일 JSON도 계속 읽습니다.
- Instanced 항목은 모델 경로 하나에 인스턴스 변환 목록, `HasCollision`, `CullDist`를 둡니다.
- 맵 전체 값(`MapName`, `ModelFolder`, 기본 조명)은 `MapData`에 둡니다.

### Client 로드

```text
MapAdapter::TryLoadSplitMapInstanceData
  → 종류별 폴더 JSON, 보조 JSON 읽기
  → 재질 폴더의 .material.json으로 모델 오버라이드 수집
  → MapCollisionAdapter::AppendSiblingModelCollisionSources
MapLoader::Begin_LoadSession → Preload_SessionData
  → Process_LoadSession (프레임당 처리할 메시 수 제한)
  → Prepare_StaticAutoInstancing, ApplySessionModelMaterials
  → MapCollisionAdapter::GetOrCreateStaticCollision
```

에디터의 [MEMaterialApplicator](MapEditor/Private/MEMaterialApplicator.cpp)와 Client의 `MapAdapter::ApplyMaterial`이 같은 Engine 머티리얼 기능을 쓰기 때문에, 양쪽 결과가 어긋날 여지가 줄었습니다.

---

## 그 밖의 코드

포트폴리오 페이지의 장으로 다루지 않았지만 흐름을 읽는 데 필요한 코드입니다.

- 애니메이션 상태 매핑: [AnimState_Parser](Engine/Private/AnimState_Parser.cpp), [Player_State](Client/Private/Player_State.cpp). 로프, 그래플링, FreeAim, Root Motion 연결은 호출 흐름을 읽는 보조 자료이며 핵심 구현 사례로 내세우지 않습니다.
- [Morph 변환, 런타임 연결](docs/EXPERIMENTS.md): 시도와 한계를 함께 정리했습니다. 최종 Facial 런타임 전체를 개인 구현으로 제시하지 않습니다.

## 폴더 구성

| 경로 | 포함한 내용 |
| --- | --- |
| [ModelEditor](ModelEditor) | 변환기, 뷰어, 검수 패널과 이를 띄우는 툴 코드 |
| [Engine/Public](Engine/Public), [Engine/Private](Engine/Private) | 모델, 애니메이션 런타임, 상태 파서, Modifier, ScreenFx |
| [MainEditor](MainEditor) | 애니메이션, 상태 매핑, 모델 검사, ScreenFx 편집 화면. 공동 작성 파일의 주변 기능도 원본 그대로 포함 |
| [MapEditor](MapEditor) | 머티리얼 오버라이드 편집, SceneContext 입출력과 관련 적용 코드 |
| [Client](Client) | 월드 액션, 맵 로더, 어댑터, ScreenFx 적용 및 관련 셰이더 |
| [docs](docs) | 읽는 순서, 개인, 공동 기여 구분, 통합 과정과 문제 해결 근거 |

## 공개 범위와 기준 버전

- 기준: 원본 기본 브랜치 `dev`의 2차 녹화 버전, `743f2a13ba350eadd2858541ff264eeeee095597` (2026-08-02).
- 전체 파일을 원본 경로에 두었습니다. 공동 작성 파일은 [기여 범위](docs/CONTRIBUTIONS.md)와 [manifest](source-manifest.json)에 표시했습니다. Git 작성 이력은 담당 범위를 확인하는 근거이며, 단독 창작이나 권리 보유를 증명하지는 않습니다.
- 모델, 텍스처, 음원, 애니메이션, 게임 데이터 등의 리소스, SDK와 외부 라이브러리 구현, 빌드 파일, 바이너리, 원본 Git 이력은 제외했습니다. 셰이더는 구현 소스만 포함했습니다.
- 코드에 남은 자산명, 경로 문자열에 해당하는 파일은 제공하지 않습니다. 영상은 팀 결과를 포함하므로 개인 담당 범위는 본문과 코드 설명을 함께 봐 주세요.
- **이 저장소만으로 빌드, 실행할 수 없습니다.** 목적은 담당 시스템과 툴, 런타임 연결을 읽는 것입니다. 이번 정리에서 게임을 새로 빌드하거나 실행 검증하지 않았습니다.

원작 자산, 팀 공통 코드, 타인의 기여를 포괄하는 오픈소스 라이선스는 부여하지 않습니다.
