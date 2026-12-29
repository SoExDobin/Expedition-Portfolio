# 02 ScreenFx 화면 효과

[← README](../README.md) | [이전: 01 모델, 애니메이션 파이프라인](01-model-animation-pipeline.md) | [다음: 03 Modifier 구조](03-modifier.md)

기술: DirectX 11, Render Target / MRT, HLSL

꽃잎이 화면 전체를 덮는 연출은 후처리가 끝난 화면 위에 그려야 했고, 그동안에도 UI는 가려지면 안 됐습니다. 그래서 화면 전용 효과를 차례로 합성하는 단계를 후처리 뒤, UI 앞에 두었습니다.

```text
… 후처리 → ScreenFx_Manager::Render_ScreenFx → UI
             └─ 현재 화면을 A에 복사 → 효과1(A→B) → 효과2(B→A) → … → 마지막 효과는 화면에 직접
```

## 효과 단위: `ScreenFx_Instance`

- 생성할 때 셰이더 패스, 태그, 지속 시간, 종료 조건 함수(`endPredicate`)를 받습니다.
- `Update_ScreenFx`가 경과 시간으로 `Evaluate_At`을 불러 상수 버퍼 값을 정하고, `Check_EndCondition`은 지속 시간이 지났거나 종료 조건을 만족하면 끝난 것으로 봅니다.
- Client의 효과는 이를 상속합니다: [CA](../Client/Private/CA_ScreenFx.cpp)(색수차), [Distortion](../Client/Private/Distortion_ScreenFx.cpp), [Flash](../Client/Private/Flash_ScreenFx.cpp), [RadialBlur](../Client/Private/RadialBlur_ScreenFx.cpp), [WorldDesaturate](../Client/Private/WorldDesaturate_ScreenFx.cpp).

## 관리: `ScreenFx_Manager`

- `Play_ScreenEffect`, `Play_ScreenEffect_WithHandle`로 등록하고 `Stop`으로 멈춥니다. 에디터용 Preview API를 따로 둬 [ScreenFx_View](../MainEditor/Private/ScreenFx_View.cpp)에서 값을 바꾸며 확인합니다.
- `Update`가 끝난 효과를 목록에서 지우고, 끝난 태그를 `_finishedEffectTags`에 남겨 게임 코드가 연출 종료를 알 수 있게 합니다.
- `Request_ScreenCapture`를 호출한 프레임에는 마지막 효과를 Render Target에 그려 캡처 타깃으로 복사합니다.

## Render Target 두 장 번갈아 합성: `Render_ScreenFx`

셰이더는 같은 Render Target을 읽으면서 쓸 수 없어서, 효과를 여러 개 겹칠 때 A, B 두 장을 번갈아 씁니다.

1. `Copy_CurrentRTV_To(ScreenFxColorA)`로 후처리가 끝난 화면을 A에 복사합니다.
2. 중간 효과는 읽는 쪽이 A면 B에 씁니다(`Begin_MRT` → `g_ScreenFxTexture`에 읽는 RT 바인딩 → 효과의 상수 버퍼, 리소스 바인딩 → 패스 실행 → `End_MRT`). 끝나면 읽는 쪽을 바꿉니다.
3. 마지막 효과는 새 Render Target을 열지 않고 화면에 바로 그립니다.

## 셰이더와 Client 적용

- [Shader_ScreenFx.hlsl](../Client/Bin/ShaderFiles/Shader_ScreenFx.hlsl)의 패스: Vignette, RadialBlur, ChromaticAberration, Glow, Ghosting, Distortion, CircularWipeTransition, Flash, WorldDesaturate.
- [ClientScreenFxManager](../Client/Private/ClientScreenFxManager.cpp)가 게임 상황에 맞게 값을 묶습니다. 전투 진입은 2초 동안 Distortion(bulge 0.575, pull 0.25, 역방향)을 걸고 전투가 시작되면 종료 조건으로 끝냅니다. 전투 필드 전환은 2초짜리 원형 마스크 전환(edgeSoftness 0.1, maxRadius 2)을 씁니다.
- 꽃잎 효과 RoseFlare는 이펙트 툴로 만들어 적용했습니다.

## 근거

Renderer의 호출 위치는 이 저장소에 없습니다. 렌더링 순서, Render Target 크기, 상태 확인을 고친 원본 커밋은 [ScreenFx 기록](SCREENFX_NOTES.md)에 적었습니다.
