# 03 Modifier 구조

[← README](../README.md) | [이전: 02 ScreenFx 화면 효과](02-screenfx.md) | [다음: 04 강체 기반 머리카락, 옷 물리](04-physx-hair-cloth.md)

기술: C++, 상속과 다형성, Verlet 적분, 본 마스킹, Quaternion 합성

조준이나 피격 반응은 지정한 본에만 다른 애니메이션을 섞어야 했고, 옷과 천은 애니메이션 없이 중력, 바람, 이동에 따라 움직여야 했습니다. Blender의 Modifier처럼 원본 애니메이션은 바꾸지 않고, 샘플링한 포즈 위에 보정을 순서대로 쌓았습니다.

```text
Step_SampleAnimationPose
  → ModelCom::Evaluate_AnimationModifiers
      for modifier in _modifiers (등록 순서):
          modifier->Evaluate_Modifier(model, dt)    로컬 행렬 보정
  → Step_RebuildCombinedBones
```

## 공통 인터페이스: `AnimationModifier`

- 파생 클래스는 `Evaluate_Modifier(ModelCom*, float)`를 구현합니다.
- 공통 설정: `modifierTag`(게임 코드가 찾는 이름), `strengthAlpha`(적용 강도), `blendMode`(`ModifyReplace` / `ModifyAddictive`), `evaluateOnLeaderPose`(리더 포즈 단계에서 평가할지 여부).
- `Set_Active`, `On_ActiveChanged`, `Bind_Model`과 에디터용 런타임 속성 반영, 포즈 초기화(`RuntimeResetPose`), 재구성(`RuntimeRebuild`) 훅을 둡니다.

## Offset: `OffsetAnimationModifier`

- 시작 본과 끝 본을 이름으로 받으면, 끝 본에서 부모를 따라 시작 본까지 올라가며 적용할 본을 모읍니다.
- `BlendAlpha`가 활성 상태에 따라 `blendInTime`, `blendOutTime` 동안 적용 강도를 올리거나 내립니다. 0이 되면 평가하지 않습니다.
- `UpdateWeightOffset`이 합성합니다. Additive는 클립의 기준 포즈와 목표 포즈의 차이를 현재 포즈에 더하고, 회전 차이는 Slerp로 강도만큼 보간합니다. Replace는 대상 본의 현재 포즈를 클립 포즈로 바꿉니다.
- `Play_Once`는 피격 반응처럼 한 번만 재생하는 경우에 쓰고, 시작 비율, 길이, 재생 속도를 받습니다.
- 자유 조준: [Player_FreeAim](../Client/Private/Player_FreeAim.cpp)의 `Bind_AnimationModifiers`가 태그로 `AimOffset`과 `Walk_F`, `Walk_B` 등 이동 방향별 Modifier를 찾습니다. 카메라 위아래 각도에 따른 조준 포즈는 상체에 Additive로, 이동 방향별 걷기는 하체에 Replace로 적용합니다.

## Chain: `ChainModifier`

`Evaluate_Modifier`의 처리 순서입니다.

1. 결합 행렬을 다시 계산하고, 체인을 처음 쓸 때 초기화합니다.
2. 첫 갱신이거나 `resetDistance` 이상 순간이동했으면 포즈를 초기화합니다.
3. `Capture_CurrentPose`로 애니메이션 포즈를 저장하고, 소유자의 이동량을 시뮬레이션 공간에 반영합니다.
4. `max(solverIterations, ceil(dt × targetFrameRate))`번 나눠 `Solve_Verlet`을 실행합니다.
5. `Write_BackToModel`로 결과를 로컬 행렬에 쓰고 결합 행렬을 다시 계산합니다.

`Solve_Verlet`은 노드마다 `next = current + (current − prev) × damping + force × Δt²`로 다음 위치를 구하고, 부모와의 거리를 원래 본 길이로 되돌린 뒤 캡슐 충돌(`Compute_WorldCapsule`)을 적용합니다. 충돌 캡슐은 `ModelPhysicsParser::LoadCapsulesFromJSON`으로 읽고, 04장의 PhysicsModifier도 같은 데이터를 씁니다.
