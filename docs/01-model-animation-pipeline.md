# 01 모델, 애니메이션 파이프라인

[← README](../README.md) | [다음: 02 ScreenFx 화면 효과](02-screenfx.md)

기술: C++, Assimp, UE5, ImGui, DirectX 11

스켈레톤이 서로 다른 캐릭터에 확보한 애니메이션을 맞춰 쓰기 위해, 리타겟은 UE5에서 하고 나머지 변환, 로드, 재생은 자체 코드로 만들었습니다.

```text
UE5 리타겟, 동작 편집 → FBX
  → ModelEditor / ModelConverter (Assimp)
      ├─ <model>.model                       메시, 재질, 본
      └─ Animations/<model>_<anim>.anim      클립, 본별 키프레임
  → Engine / ModelCom::Ready_Model, Ready_Animation
  → ModelCom::Play_Animation (ModelEditor 뷰어와 Client가 같은 코드로 재생)
```

## 변환: `ModelConverter::Convert_Model`

1. `AI_CONFIG_PP_CT_MAX_SMOOTHING_ANGLE`, `AI_CONFIG_PP_GSN_MAX_SMOOTHING_ANGLE`을 175도로 올려 법선 계산 때문에 정점이 갈라지지 않게 합니다.
2. `Triangulate | ConvertToLeftHanded`로 한 번 미리 읽어, 메시에 본이 있거나 애니메이션이 있으면 스켈레탈 모델로 판정합니다. 정적 모델은 옵션에 따라 `PreTransformVertices | GlobalScale`을 더합니다.
3. 미리 읽은 장면을 해제하고 실제 플래그(`ConvertToLeftHanded`, `Triangulate`, `CalcTangentSpace`, `GenSmoothNormals`, `LimitBoneWeights`, `JoinIdenticalVertices`, `ImproveCacheLocality`, `OptimizeMeshes`, `RemoveRedundantMaterials`, `FindInvalidData`)로 다시 읽습니다.
4. `BuildBoneHierarchy`가 노드 트리를 재귀로 돌며 본 목록을 만듭니다. 본이 아닌 중간 노드의 변환은 다음 본의 `localTransform`에 누적하고, 부모는 인덱스로 기록합니다. 본이 하나도 없으면 정적 모델로 바꿉니다.
5. `ReadMeshes`, `ReadMaterial`, `ReadAnimations`로 데이터를 나눈 뒤 `Export_ModelData`, `Export_AnimationData`로 내보냅니다.
6. `ReadAnimations`는 부모 인덱스가 가장 작은 본의 채널을 루트 채널로 보고, 클립 전체의 루트 이동량(마지막 위치 키 − 첫 위치 키)과 회전량(끝 회전 × 시작 회전의 켤레)을 미리 계산해 둡니다.

## 파일 형식

Engine은 FBX를 읽지 않고 두 파일을 아래 순서 그대로 읽습니다. 선언은 [Engine_Model_Struct.h](../Engine/Public/Engine_Model_Struct.h)에 있습니다.

| 파일 | 기록 순서 |
| --- | --- |
| `.model` | 헤더(`isSkeletal`, 텍스처 타입 수, 재질 수, 메시 수, 본 수) → 재질(이름, 색 4종, 광택 값, 텍스처 슬롯마다 경로, 타입, UV 크기, 오프셋, 회전, 블렌드 방식) → 메시(이름, 재질 인덱스, 정점, 인덱스 수, 정점 배열 `VTXMESH` 또는 `VTXANIMMESH`, 인덱스 배열, 스켈레탈이면 참조 본 목록과 오프셋 행렬) → 본(이름, 부모 인덱스, `localTransform`, `offsetMatrix`) |
| `.anim` | 클립 이름 → `duration`, `ticksPerSecond` → 채널 수 → 루트 총 이동량, 총 회전량 → 채널마다 본 인덱스, 키프레임 수, `KEYFRAME` 배열 |

문자열은 길이(`uint32`) 다음에 내용을 씁니다. `Export Reversed Animation` 옵션을 켜면 이름에 `_Reversed`가 붙은 역재생 클립을 만들고, 키 순서와 루트 이동, 회전 값을 뒤집어 저장합니다.

## 로드와 재생

- `ModelCom::Ready_Model`이 `.model`을 읽고, `Ready_Animation`이 모델 폴더 아래를 재귀로 찾아 `.anim`을 모두 등록합니다.
- `ModelCom::Play_Animation`은 한 프레임을 다섯 단계로 처리합니다.

```text
Begin_AnimationPipeline
  → Step_SampleAnimationPose       클립 샘플링, 블렌딩
  → Evaluate_AnimationModifiers    03, 04장의 보정
  → Step_RebuildCombinedBones      로컬 행렬로 결합 행렬 재계산
  → Step_FinalizeAnimationFrame
```

## Root Motion 분리

- `Set_LocalRootNode(index)`로 루트로 쓸 본을 정하면 `_rootNodeIndex`, `_isRootMotion`이 설정됩니다.
- `Channel::Update_TransformationMatrix`는 그 본일 때만 `Update_Velocity`로 이번 프레임의 이동량(위치 차이)과 회전량(현재 회전 × 이전 회전의 켤레)을 저장하고, 본 행렬은 크기와 회전만 남기고 이동을 0으로 만듭니다. 첫 갱신과 트랙이 처음으로 돌아갈 때는 이동량을 초기화합니다.
- 게임플레이 코드는 `ModelCom::Get_RootTransformVelocity`로 이 값을 받아 캐릭터를 옮깁니다. 원본 키프레임은 바꾸지 않습니다.

## 한계

리타겟은 UE5 안에서 손으로 했습니다. 캐릭터나 애니메이션을 추가할 때마다 UE5에서 맞추고 FBX로 내보내는 과정을 반복해야 했고, 이 단계는 ModelConverter 밖에 있습니다.
