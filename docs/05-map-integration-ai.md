# 05 맵 통합과 AI 활용

[← README](../README.md) | [이전: 04 강체 기반 머리카락, 옷 물리](04-physx-hair-cloth.md)

기술: Gemini, Codex, C++, JSON, Material Override, Adapter, MapLoader

개발 중기에 MapEditor의 셰이더 기능은 맵 담당자와 셰이더 담당자가 필요할 때마다 따로 추가하고 있었습니다. 에디터에서 본 재질이 Client와 달라질 수 있어, 맵을 본격적으로 만들기 전에 저장 형식과 적용 경로를 맞췄습니다.

## AI를 쓴 방식

- Gemini로 두 사람의 코드와 MapEditor 저장 데이터를 조사해, 설정이 어디에 저장되고 Engine과 Client에서 어떻게 쓰이는지 정리했습니다.
- Col 데이터는 Gemini가 분석하지 못해, 충돌은 따로 읽었습니다.
- 구현은 Codex로 했고, 저장한 JSON과 Client에서의 위치, 셰이더 설정을 직접 대조해 확인했습니다.
- 자세한 경위는 [맵 통합 기록](MAP_INTEGRATION.md)에 있습니다. 이 저장소를 정리하며 쓴 문서이고, 당시의 AI 대화 기록은 아닙니다.

## 데이터 흐름

| 데이터 | MapEditor에서 저장 | Client에서 적용 |
| --- | --- | --- |
| 배치 | `SceneContext::SaveToFile`이 위치, 회전, 크기, 가시성, 컬링, 그림자 설정을 Static과 Instanced로 나눠 JSON으로 저장 | `MapLoader`가 맵 오브젝트 생성 |
| 재질 | [PanelModelOverride](../MapEditor/Private/PanelModelOverride.cpp)에서 모델별 재질, 텍스처를 바꾸고 `Live Apply`로 확인한 뒤 `<맵>/<모델>.material.json`으로 저장 | `MapAdapter`가 오버라이드를 모아 Engine 머티리얼 기능으로 `ModelCom`에 적용 |
| 충돌 | 충돌 여부는 배치 데이터에, 충돌 형상은 모델 쪽 파일로 따로 보관 | [MapCollisionAdapter](../Client/Private/MapCollisionAdapter.cpp)가 정적 충돌 데이터 구성 |

## 분할 저장 형식

- 맵 폴더 아래 `StaticMesh`, `InstanceMesh`, `ETC`(조명) 등 종류별 폴더에 오브젝트 단위 JSON을 둡니다. 예전의 단일 JSON도 계속 읽습니다.
- Instanced 항목은 모델 경로 하나에 인스턴스 변환 목록, `HasCollision`, `CullDist`를 둡니다.
- 맵 전체 값(`MapName`, `ModelFolder`, 기본 조명)은 `MapData`에 둡니다.

## Client 로드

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

에디터의 [MEMaterialApplicator](../MapEditor/Private/MEMaterialApplicator.cpp)와 Client의 `MapAdapter::ApplyMaterial`이 같은 Engine 머티리얼 기능을 쓰기 때문에, 양쪽 결과가 어긋날 여지가 줄었습니다.
