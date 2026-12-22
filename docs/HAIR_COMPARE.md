# Simon 머리카락 ChainModifier와 PhysicsModifier 비교 실험

Simon 머리카락은 Verlet 방식의 ChainModifier로 처음 만들었고, 이후 PhysX 강체와 구면 조인트를 쓰는 PhysicsModifier로 바꿨습니다. 바꾼 이유는 ChainModifier 머리카락이 화면에서 못 쓸 정도로 떨렸기 때문입니다. 이 판단은 직접 보고 NVIDIA로 녹화한 영상에 근거합니다. 이 문서는 PhysicsModifier를 쓰기로 한 **뒤에**, 무엇이 달랐는지 같은 조건에서 다시 잰 사후 검증 기록입니다.

측정 코드는 AI가 작성했습니다. ChainModifier 안에서 보정 방식만 바꿔 떨림을 잡을 수 있었는지도 같은 조건으로 확인했습니다.

## 측정 방법

- [HairCompare_View](../MainEditor/Private/HairCompare_View.cpp): MainEditor 창에 전투 Simon 두 개를 나란히 놓고 Simon_Skill_2 클립을 고정 dt(1/60초)로 재생합니다. 왼쪽은 ChainModifier, 오른쪽은 PhysicsModifier입니다. 15가닥의 끝 본을 매 프레임 읽어 CSV로 저장합니다.
- [Mon_Simon_Hair](../Client/Private/Mon_Simon_Hair.cpp): 비교용 ChainModifier를 만들고, 바인드 로컬을 되돌린 뒤 `Evaluate_Modifier`를 직접 호출합니다. 원래 게임 코드는 `Play_Animation` 경로로 실행했으므로, 이 차이가 결과에 영향을 주는지는 확인하지 않았습니다.
- [ChainModifierPreset::BuildSimonHairDesc](../Client/Default/ChainModifierPreset.cpp): 당시 Simon 머리카락 설정(감쇠 0.72, 반복 4회, 포즈 복원 세기 0.12)을 그대로 복원했습니다.
- 지표
  - 반전: 끝 본이 이번 프레임에 움직인 방향과 직전 프레임에 움직인 방향이 90°보다 크게 어긋난 횟수(가닥당 초당)입니다.
  - 떨림: 끝 본 각속도가 프레임마다 얼마나 바뀌는지(°/프레임)입니다.

## 결과 (60fps, 클립 3회)

| | ChainModifier | PhysicsModifier |
| --- | --- | --- |
| 반전 (가닥당 초당) | 39.9 | 1.6 |
| 반전이 1개 이상인 프레임 | 100% | 24% |
| 떨림 (°/프레임) | 86.2 | 3.1 |
| 애니메이션 정지 후 | 2초 안에 멈추지 않음, 남은 각도 42.0° | 1.9초에 멈춤, 남은 각도 1.4° |
| 평가 시간 (Debug) | 3.7 ms | 12.3 ms |

[비교 영상 (MP4)](hair-compare/hair-compare.mp4): 왼쪽 ChainModifier, 오른쪽 PhysicsModifier에 같은 공격 동작을 재생했습니다. 왼쪽은 아래 Q1, Q2 옵션을 켠 상태이며, 끈 상태와 떨림 수치가 거의 같습니다.

ChainModifier는 모든 프레임에서 방향이 뒤집히는 가닥이 있었습니다. 애니메이션이 멈춘 뒤에도 떨림이 이어졌습니다. 대신 PhysicsModifier는 Debug 빌드에서 한 프레임에 약 3배의 시간이 걸렸습니다.

## ChainModifier 보정 방식 실험

Verlet은 속도를 따로 저장하지 않고 `position - prevPosition`으로 계산합니다. 그래서 `prevPosition`을 저장한 뒤 제약 보정으로 옮긴 거리는 다음 스텝에서 속도로 읽힙니다. [ChainModifier](../Engine/Private/ChainModifier.cpp)에 실험 옵션 두 개를 넣어, 이 보정 방식만 바꿔도 떨림이 줄어드는지 확인했습니다.

- Q1 `experimentShiftPrevByCorrection`: 포즈 복원, 길이, 꺾임 보정으로 옮긴 거리만큼 `prevPosition`도 함께 옮깁니다.
- Q2 `experimentRelengthAfterBend`: 꺾임 보정 뒤에 본 길이를 다시 맞춥니다.

| 조건 | 떨림 | 반전 | 길이 오차 최대 |
| --- | --- | --- | --- |
| 기본 | 86.2 | 39.9 | 2.8% |
| Q1 | 89.0 | 40.8 | 8.2% |
| Q2 | 85.6 | 39.1 | 0.00006% |
| Q1 + Q2 | 88.3 | 40.2 | 0.00006% |

두 옵션 모두 떨림과 반전을 줄이지 못했고, Q2는 길이 오차만 고쳤습니다. 감쇠 0.60, 반복 1회로 낮춘 조건에서도 반전은 40.4였습니다. ChainModifier 안에서 보정 방식을 바꾸는 것만으로는 떨림이 잡히지 않아, 값과 보정을 더 조정하는 대신 PhysicsModifier로 바꾼 당시 판단과 같은 결과였습니다.

## 측정 범위

- 계획한 16회 중 5회만 측정했습니다. 감쇠와 반복 조합 대부분, 그리고 30fps와 120fps 비교는 측정하지 않았습니다.

## 에디터 연결 코드

창 등록, 기본 도킹 배치, 프리뷰 중 레벨 그리기 생략, 프리팹 창 크기 맞춤처럼 공동 작성 파일에 넣은 연결 코드는 파일 전체 대신 [diff](hair-compare/editor-hooks.diff)로만 포함했습니다. 리소스와 원본 Git 이력은 포함하지 않았습니다.
