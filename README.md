# Expedition-Portfolio

《Clair Obscur: Expedition 33》의 전투와 월드 탐험을 DirectX 11 자체 엔진으로 재현한 8인 팀 프로젝트의 담당 코드입니다. 모델, 애니메이션 파트를 맡아 리소스 변환 도구부터 의상 물리와 애니메이션 합성을 위한 Modifier까지 만들었고, 맵 데이터를 게임까지 잇는 통합 작업을 했습니다.

- 포트폴리오 페이지: https://soexdobin.xyz/projects/expedition-33/?ref=github
- 발표 영상: https://www.youtube.com/watch?v=iG57KTDhf0o&list=PLB_KDWv0W5Qo&index=5

전투와 월드 탐험 화면은 팀 전체의 결과물입니다. 담당한 캐릭터는 월드 캐릭터이며, 턴제 캐릭터와 전투 시스템은 다른 팀원이 구현했습니다.

원본 폴더 구조와 클래스의 헤더, 구현을 그대로 두었기 때문에 공동 작성 코드와 주변 코드도 들어 있습니다. 파일 전체를 개인이 작성했다는 뜻은 아니며, 구분과 근거는 [기여 범위](docs/CONTRIBUTIONS.md)에 적었습니다.

## 개요

| 항목 | 내용 |
| --- | --- |
| 개발 기간 | 2026.04 ~ 2026.07 |
| 제작 | 8인 팀, 학습 목적 모작 |
| 개발 환경 | C++20, DirectX 11 |
| 라이브러리 | Assimp, ImGui, PhysX, nlohmann/json |
| 담당 | 모델, 애니메이션 / 도구 개발 |
| 개발 도구 | Visual Studio, Git / GitHub, UE5(애니메이션 리타겟), ModelConverter, ModelEditor, MapEditor |

## 전체 흐름

UE5에서 리타겟한 FBX를 ModelConverter로 변환하면, ModelEditor와 Client가 같은 Engine 코드로 읽고 재생합니다. 맵은 MapEditor에서 저장한 JSON을 Client가 읽습니다.

- 모델: UE5 리타겟, 동작 편집 → FBX → ModelConverter가 `.model`, `.anim`으로 변환 → Engine의 ModelCom이 로드 → ModelEditor, Client에서 재생
- 애니메이션 프레임: 클립 샘플링, 블렌딩 → Modifier를 등록 순서대로 적용 → 결합 행렬 재계산
- 화면: 후처리 → ScreenFx → UI
- 맵: MapEditor에서 배치, 재질 편집 → JSON 저장 → MapAdapter가 해석 → MapLoader가 맵 오브젝트 생성

## 핵심 구현

### 01 모델, 애니메이션 파이프라인

UE5 리타겟 결과를 자체 포맷으로 변환해 Engine이 읽게 하고, 재생할 때 Root Motion의 이동량을 본 행렬에서 분리합니다.

- 결과: ModelEditor와 Client가 같은 ModelCom으로 재생하므로, 에디터에서 확인한 애니메이션이 게임에서도 같은 코드로 재생됩니다.
- 기술 설명: [FBX 변환, 파일 형식, 로드와 재생, Root Motion 분리, 한계](docs/01-model-animation-pipeline.md)

### 02 ScreenFx 화면 효과

화면 전용 효과를 차례로 합성하는 단계를 만들어 후처리 뒤, UI 앞에 실행합니다.

- 결과: 월드에서 턴제 전투로 넘어갈 때, 후처리가 끝난 화면 위에 화면 효과와 이펙트를 함께 연출하면서 UI는 가리지 않습니다.
- 기술 설명: [효과 단위와 관리, Render Target 두 장 번갈아 합성, 셰이더와 Client 적용](docs/02-screenfx.md)

### 03 Modifier 구조

원본 애니메이션은 바꾸지 않고, 샘플링한 포즈 위에 Offset, Chain, Physics 보정을 등록 순서대로 적용합니다.

- 결과: 플레이어의 이동 중 조준, 보스의 피격 반응, 의상과 머리카락의 흔들림을 모두 같은 구조로 적용했습니다.
- 기술 설명: [공통 인터페이스, Offset 합성, Chain의 Verlet 계산](docs/03-modifier.md)

## 트러블슈팅

### 04 강체 기반 머리카락, 옷 물리

동작이 크거나 머리카락이 긴 캐릭터의 머리카락이 Verlet 체인에서 튀고 떨리던 문제를 PhysX 강체와 조인트로 해결했습니다.

- 결과: 같은 공격 동작으로 두 방식을 비교해 보니, 가닥마다 1초에 40번 가까이 방향이 뒤집히던 머리카락 끝이 2번 아래로 줄었습니다.
- 기술 설명: [PhysX 구성, 프레임 처리, 측정 비교, 적용](docs/04-physx-hair-cloth.md)

## AI 활용

### 05 맵 통합과 AI 활용

맵 담당자와 셰이더 담당자가 따로 추가하던 MapEditor의 머티리얼 적용 방식을 Engine 기준으로 맞췄습니다. 두 사람의 코드와 저장 데이터는 Gemini로 조사하고, 구현은 Codex로 했습니다.

- 결과: 에디터에서 맞춘 재질이 게임에서도 그대로 나옵니다. 저장한 JSON 값과 Client에서의 모델 위치, 셰이더 설정이 에디터와 같은지 직접 확인했습니다.
- 기술 설명: [AI를 쓴 방식, 데이터 흐름, 분할 저장 형식, Client 로드](docs/05-map-integration-ai.md)

## 저장소 안내

| 경로 | 포함한 내용 |
| --- | --- |
| [ModelEditor](ModelEditor) | 변환기, 뷰어, 검수 패널과 이를 띄우는 툴 코드 |
| [Engine/Public](Engine/Public), [Engine/Private](Engine/Private) | 모델, 애니메이션 런타임, 상태 파서, Modifier, ScreenFx |
| [MainEditor](MainEditor) | 애니메이션, 상태 매핑, 모델 검사, ScreenFx 편집 화면. 공동 작성 파일의 주변 기능도 원본 그대로 포함 |
| [MapEditor](MapEditor) | 머티리얼 오버라이드 편집, SceneContext 입출력과 관련 적용 코드 |
| [Client](Client) | 월드 액션, 맵 로더, 어댑터, ScreenFx 적용 및 관련 셰이더 |
| [docs](docs) | 읽는 순서, 개인, 공동 기여 구분, 통합 과정과 문제 해결 근거 |

- 담당 코드와 주변 코드의 소스만 담았습니다. 모델, 텍스처, 음원 같은 리소스와 외부 라이브러리, 빌드 파일은 뺐기 때문에 저장소만으로는 빌드, 실행되지 않습니다.
- 파일별 개인, 공동 작업 구분: [담당 범위와 공동 작업](docs/CONTRIBUTIONS.md)
- 기능별로 먼저 읽을 파일: [코드 읽는 순서](docs/CODE_GUIDE.md)
- 제외한 항목, 기준 버전, 01~05에서 설명하지 않은 코드: [공개 범위와 기준 버전](docs/public-scope.md)
