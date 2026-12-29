# 04 강체 기반 머리카락, 옷 물리

[← README](../README.md) | [이전: 03 Modifier 구조](03-modifier.md) | [다음: 05 맵 통합과 AI 활용](05-map-integration-ai.md)

기술: PhysX, PxRigidDynamic, Spherical Joint, Kinematic Anchor

동작이 크거나 머리카락이 긴 캐릭터에서 Verlet 체인의 머리카락이 튀고 떨렸습니다. 꺾임 각도 제한과 Damping, Stiffness 조정으로는 잡히지 않아, 본 체인을 PhysX 강체와 조인트로 바꿨습니다.

## PhysX 구성: `Ensure_PhysXResources`

- Modifier마다 전용 `PxScene`을 만들고, 중력은 −9.81 × `gravityScale`입니다.
- 체인마다 중력이 꺼진 Kinematic 앵커를 두고, 노드마다 `PxRigidDynamic`을 만듭니다.
- 부모(첫 노드는 앵커)와 노드를 `PxSphericalJointCreate`로 잇고 `setLimitCone`으로 꺾임을 제한합니다.
- 선형, 각 감쇠는 `releaseInertiaDamping × dampingMul`이고, Solver 반복 횟수는 설정 값을 씁니다. 몸과의 충돌은 Kinematic 구, 캡슐로 막습니다.

## 프레임 처리: `PhysicsModifier::Evaluate_Modifier`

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

## 측정 비교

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

## 적용

보스 캐릭터의 코트에는 PhysicsModifier를, 팔 장식에는 ChainModifier를 모델에 등록했습니다. 분리된 머리카락 파츠는 머리 소켓을 포함한 월드 행렬을 먼저 갱신한 뒤 PhysicsModifier를 평가합니다.
